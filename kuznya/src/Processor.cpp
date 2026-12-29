#include "Processor.h"
#include "Editor.h"
#include "Presets.h"
using namespace juce;
using namespace kuznya;

static String T (const char* s) { return String::fromUTF8 (s); }

static AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    for (int m = 0; m < numModules; ++m)
        l.add (std::make_unique<AudioParameterBool> (ParameterID { String ("on_") + modules[(size_t) m].id, 1 }, String (modules[(size_t) m].host) + " On", false));
    for (int i = 0; i < numParams; ++i)
    {
        const auto& p = params[(size_t) i];
        const auto name = String (modules[(size_t) p.module].host) + " " + p.host;
        if (isChoice (i))
        {
            l.add (std::make_unique<AudioParameterChoice> (ParameterID { p.id, 1 }, name, StringArray::fromTokens (T (p.choices), "|", ""), (int) p.def));
            continue;
        }
        NormalisableRange<float> r (p.lo, p.hi);
        if (p.centre > 0) r.setSkewForCentre (p.centre);
        const auto unit = T (p.unit);
        const bool percent = unit == "%";
        const bool fine = p.hi - p.lo <= 40.0f;
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { p.id, 1 }, name, r, p.def, AudioParameterFloatAttributes()
            .withStringFromValueFunction ([=] (float v, int) { return (percent ? String (roundToInt (v * 100)) : fine ? String (v, 1) : String (roundToInt (v))) + (unit.isEmpty() ? "" : " " + unit); })
            .withValueFromStringFunction ([=] (const String& s) { const float v = s.replaceCharacter (',', '.').getFloatValue(); return percent ? v / 100 : v; })));
    }
    return l;
}

KuznyaProcessor::Order KuznyaProcessor::defaultOrder() { Order o; for (int i = 0; i < numModules; ++i) o[(size_t) i] = i; return o; }

KuznyaProcessor::KuznyaProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true).withOutput ("Output", AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "kuznya", makeLayout())
{
    for (int i = 0; i < numParams; ++i) values[(size_t) i] = state.getRawParameterValue (params[(size_t) i].id);
    for (int m = 0; m < numModules; ++m) switches[(size_t) m] = state.getRawParameterValue (String ("on_") + modules[(size_t) m].id);
    setOrder (defaultOrder());
}

bool KuznyaProcessor::isBusesLayoutSupported (const BusesLayout& b) const
{
    const auto o = b.getMainOutputChannelSet();
    return (o == AudioChannelSet::stereo() || o == AudioChannelSet::mono()) && b.getMainInputChannelSet() == o;
}

void KuznyaProcessor::prepareToPlay (double sr, int block)
{
    board.prepare (sr);
    work.setSize (2, jmax (block, 64));
}

void KuznyaProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), chans = jmin (2, buffer.getNumChannels());
    if (n == 0 || chans == 0) return;

    Clock ck;
    ck.ppq = freePpq;
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
        {
            ck.bpm = jlimit (20.0, 999.0, pos->getBpm().orFallback (120.0));
            if (pos->getIsPlaying()) ck.ppq = pos->getPpqPosition().orFallback (freePpq);
        }
    freePpq = ck.ppq + n * ck.bpm / (60.0 * getSampleRate());

    float target[numParams]; bool on[numModules];
    for (size_t i = 0; i < numParams; ++i) target[i] = values[i]->load (std::memory_order_relaxed);
    for (size_t m = 0; m < numModules; ++m) on[m] = switches[m]->load (std::memory_order_relaxed) > 0.5f;
    const auto order = getOrder();
    inPeak = jmax (inPeak.load(), buffer.getMagnitude (0, n));

    for (int at = 0; at < n;)       // hosts may send more than they announced
    {
        const int len = jmin (n - at, work.getNumSamples());
        for (int c = 0; c < 2; ++c)
        {
            work.copyFrom (c, 0, buffer, jmin (c, chans - 1), at, len);
            auto* d = work.getWritePointer (c);
            for (int i = 0; i < len; ++i) if (! std::isfinite (d[i])) d[i] = 0;
        }
        board.process (work.getArrayOfWritePointers(), len, target, on, order, ck);
        if (chans == 1) { buffer.copyFrom (0, at, work.getReadPointer (0), len, 0.5f); buffer.addFrom (0, at, work, 1, 0, len, 0.5f); }
        else for (int c = 0; c < 2; ++c) buffer.copyFrom (c, at, work, c, 0, len);
        at += len;
        ck.ppq += len * ck.bpm / (60.0 * getSampleRate());
    }
    outPeak = jmax (outPeak.load(), buffer.getMagnitude (0, n));
}

//==============================================================================
KuznyaProcessor::Order KuznyaProcessor::getOrder() const
{
    const auto p = packedOrder.load();
    Order o; for (int i = 0; i < numModules; ++i) o[(size_t) i] = (int) ((p >> (4 * i)) & 15);
    return o;
}
void KuznyaProcessor::setOrder (const Order& o)
{
    uint64 p = 0; for (int i = 0; i < numModules; ++i) p |= (uint64) o[(size_t) i] << (4 * i);
    packedOrder = p;
}
void KuznyaProcessor::moveModule (int m, int slot)
{
    auto o = getOrder();
    std::vector<int> v (o.begin(), o.end());
    v.erase (std::find (v.begin(), v.end(), m));
    v.insert (v.begin() + jlimit (0, (int) v.size(), slot), m);
    std::copy (v.begin(), v.end(), o.begin());
    setOrder (o);
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void KuznyaProcessor::loadPreset (int index)
{
    const auto& p = presets()[(size_t) jlimit (0, (int) presets().size() - 1, index)];
    const auto set = [this] (const String& id, float v) { auto* q = state.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
    std::array<float, numParams> v;
    for (size_t i = 0; i < numParams; ++i) v[i] = params[i].def;
    for (auto [id, x] : p.set) v[(size_t) id] = x;
    for (size_t i = 0; i < numParams; ++i) set (params[i].id, v[i]);
    Order o; size_t k = 0;                                  // the preset's own order first, the rest after it
    for (int m : p.on) o[k++] = m;
    for (int m = 0; m < numModules; ++m) if (std::find (p.on.begin(), p.on.end(), m) == p.on.end()) o[k++] = m;
    bool sorted = std::is_sorted (p.on.begin(), p.on.end());
    setOrder (sorted ? defaultOrder() : o);
    for (int m = 0; m < numModules; ++m) set (String ("on_") + modules[(size_t) m].id, std::find (p.on.begin(), p.on.end(), m) != p.on.end() ? 1.0f : 0.0f);
    preset = index;
}

void KuznyaProcessor::getStateInformation (MemoryBlock& dest)
{
    auto t = state.copyState();
    StringArray o; for (int m : getOrder()) o.add (modules[(size_t) m].id);
    t.setProperty ("order", o.joinIntoString (","), nullptr);
    t.setProperty ("preset", preset.load(), nullptr);
    MemoryOutputStream out (dest, false);
    t.writeToStream (out);
}

void KuznyaProcessor::setStateInformation (const void* data, int size)
{
    const auto t = ValueTree::readFromData (data, (size_t) size);
    if (! t.hasType (state.state.getType())) return;
    state.replaceState (t);
    preset = jlimit (0, (int) presets().size() - 1, (int) t["preset"]);
    Order o; size_t k = 0;
    const auto add = [&] (int m) { if (std::find (o.begin(), o.begin() + (long) k, m) == o.begin() + (long) k && k < o.size()) o[k++] = m; };
    for (const auto& id : StringArray::fromTokens (t["order"].toString(), ",", ""))
        for (int m = 0; m < numModules; ++m) if (id == modules[(size_t) m].id) add (m);
    for (int m = 0; m < numModules; ++m) add (m);           // anything missing goes last
    setOrder (o);
}

AudioProcessorEditor* KuznyaProcessor::createEditor()   { return new KuznyaEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter()       { return new KuznyaProcessor(); }
