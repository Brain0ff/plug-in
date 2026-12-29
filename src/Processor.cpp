#include "Processor.h"
#include "Editor.h"

using namespace juce;
using mazok::Source;

static AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    const auto add = [&l] (const char* id, const char* name, float lo, float hi, float def)
    {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, 0.01f), def,
                                                      AudioParameterFloatAttributes().withAutomatable (false)));
    };
    const auto choice = [&l] (const char* id, const char* name, StringArray items, int def)
    {
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def,
                                                       AudioParameterChoiceAttributes().withAutomatable (false)));
    };
    add ("revLength", "Reverse length", 0.2f, 4.0f, 1.5f);
    add ("revBright", "Reverse brightness", 0.0f, 1.0f, 0.6f);
    add ("revLevel", "Reverse level", 0.0f, 1.5f, 0.7f);
    add ("distDrive", "Distortion drive", 0.0f, 1.0f, 0.5f);
    add ("distTone", "Distortion tone", 0.0f, 1.0f, 0.7f);
    add ("distLevel", "Distortion level", 0.0f, 1.5f, 0.8f);
    add ("formShift", "Formant shift", -12.0f, 12.0f, -5.0f);
    add ("formLevel", "Formant level", 0.0f, 1.5f, 1.0f);
    choice ("stutRate", "Stutter rate", { "1/4", "1/8", "1/16", "1/32", "1/64" }, 2);
    add ("stutFade", "Stutter fade", 0.0f, 1.0f, 0.0f);
    add ("stutLevel", "Stutter level", 0.0f, 1.5f, 1.0f);
    choice ("delTime", "Delay time", { "1/2", "1/4", "1/8.", "1/8", "1/16" }, 2);
    add ("delFeedback", "Delay feedback", 0.0f, 0.9f, 0.45f);
    add ("delLevel", "Delay level", 0.0f, 1.5f, 0.6f);
    return l;
}

MazokProcessor::MazokProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", AudioChannelSet::stereo(), true)),
      Thread ("Mazok render"),
      params (*this, nullptr, "params", makeLayout())
{
    for (auto* p : getParameters())
        if (auto* q = dynamic_cast<AudioProcessorParameterWithID*> (p))
            params.addParameterListener (q->paramID, this);
    startThread (Thread::Priority::normal);
    startTimerHz (15);
}

MazokProcessor::~MazokProcessor()
{
    stopTimer();
    for (auto* p : getParameters())
        if (auto* q = dynamic_cast<AudioProcessorParameterWithID*> (p))
            params.removeParameterListener (q->paramID, this);
    stopThread (5000);
}

mazok::Params MazokProcessor::currentParams() const
{
    const auto v = [this] (const char* id) { return params.getRawParameterValue (id)->load(); };
    mazok::Params p;
    p.revLength = v ("revLength"); p.revBright = v ("revBright"); p.revLevel = v ("revLevel");
    p.distDrive = v ("distDrive"); p.distTone = v ("distTone"); p.distLevel = v ("distLevel");
    p.formShift = v ("formShift"); p.formLevel = v ("formLevel");
    constexpr float stut[] { 1.0f, 0.5f, 0.25f, 0.125f, 0.0625f }, del[] { 2.0f, 1.0f, 0.75f, 0.5f, 0.25f };
    p.stutBeats = stut[jlimit (0, 4, (int) v ("stutRate"))];
    p.stutFade = v ("stutFade"); p.stutLevel = v ("stutLevel");
    p.delBeats = del[jlimit (0, 4, (int) v ("delTime"))];
    p.delFeedback = v ("delFeedback"); p.delLevel = v ("delLevel");
    return p;
}

bool MazokProcessor::isBusesLayoutSupported (const BusesLayout& b) const
{
    const auto out = b.getMainOutputChannelSet();
    return (out == AudioChannelSet::stereo() || out == AudioChannelSet::mono()) && b.getMainInputChannelSet() == out;
}

void MazokProcessor::prepareToPlay (double sr, int)
{
    if (std::abs (hostRate.exchange (sr) - sr) > 0.1) markDirty();
    readPos = -1;
}

//==============================================================================
void MazokProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), chans = buffer.getNumChannels();
    const double sr = getSampleRate();
    if (n == 0 || chans == 0 || sr <= 0) return;

    bool playing = false;
    double ppq = 0.0, bpm = 120.0, bar = 4.0;
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
        {
            playing = pos->getIsPlaying();
            bpm = jmax (10.0, pos->getBpm().orFallback (120.0));
            ppq = pos->getPpqPosition().orFallback (pos->getTimeInSamples().orFallback (0) * bpm / (60.0 * sr));
            if (const auto ts = pos->getTimeSignature())
                if (ts->numerator > 0 && ts->denominator > 0) bar = 4.0 * ts->numerator / ts->denominator;
        }

    hostBpm = bpm;
    hostBar = bar;

    // --- recording ---
    int state = recState.load();
    if (state == armed && playing)
    {
        capRate = sr; capBpm = bpm; capPpq = ppq; capBar = bar;
        captureLength = 0;
        // compare: the user may have cancelled from the window meanwhile
        if (recState.compare_exchange_strong (state, recording)) state = recording;
    }
    else if (state == recording && (! playing || ppq < lastPpq - 0.01))
    {
        recState = captured;
        state = captured;
    }
    lastPpq = ppq;

    if (state == recording)
    {
        const int at = captureLength.load(), room = jmin (n, capture.getNumSamples() - at);
        for (int ch = 0; ch < 2; ++ch)
            if (room > 0) capture.copyFrom (ch, at, buffer, jmin (ch, chans - 1), 0, room);
        captureLength = at + jmax (0, room);
        if (room < n) recState = captured;
    }
    if (state == armed || state == recording || state == captured) { playheadSeconds = -1.0; return; }

    // --- playback ---
    const SpinLock::ScopedTryLockType lock (playLock);
    if (! lock.isLocked() || playable == nullptr || std::abs (playable->r.sampleRate - sr) > 0.1)
    {
        playheadSeconds = -1.0;
        return;
    }
    const auto& p = *playable;
    const auto& from = dryOnly.load() ? p.dry : p.r.mix;
    const int total = from.getNumSamples();

    if (playing)
    {
        previewing = false;
        const auto want = (int64) std::llround ((ppq - p.r.startPpq) * 60.0 / p.r.bpm * sr);
        if (want + n <= 0 || want >= total) { readPos = -1; playheadSeconds = -1.0; return; }
        // Follow our own counter so small host rounding never clicks; resync on real jumps.
        if (readPos < 0 || std::abs (want - (int64) readPos) > 128) readPos = (int) want;
    }
    else if (previewing.load())
    {
        if (previewRestart.exchange (false)) readPos = previewStart.load();
        if (readPos < 0 || readPos >= total) { previewing = false; readPos = -1; playheadSeconds = -1.0; return; }
    }
    else { readPos = -1; playheadSeconds = -1.0; return; }

    for (int ch = 0; ch < chans; ++ch)
    {
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < n; ++i)
            if (const int t = readPos + i; t >= 0 && t < total)
                d[i] = chans == 1 ? 0.5f * (from.getSample (0, t) + from.getSample (1, t))
                                  : from.getSample (jmin (ch, 1), t);
    }
    playheadSeconds = readPos / sr;
    readPos += n;
    if (readPos == -1) readPos = 0;
}

void MazokProcessor::startPreview (double seconds)
{
    previewStart = (int) (jmax (0.0, seconds) * hostRate.load());
    previewRestart = true;
    previewing = true;
}

//==============================================================================
void MazokProcessor::arm()
{
    if (recState != idle) return;
    capture.setSize (2, (int) (mazok::maxSeconds * hostRate.load()));
    captureLength = 0;
    previewing = false;
    recState = armed;
}

void MazokProcessor::stopRecording()
{
    int s = armed;
    if (recState.compare_exchange_strong (s, idle)) return;
    s = recording;
    recState.compare_exchange_strong (s, captured);
}

double MazokProcessor::getRecordedSeconds() const { return captureLength.load() / hostRate.load(); }

void MazokProcessor::timerCallback()
{
    if (recState == captured) finishRecording();
}

void MazokProcessor::finishRecording()
{
    const int n = captureLength.load();
    if (n > (int) (0.1 * capRate) && capture.getMagnitude (0, n) > 1.0e-5f)
    {
        auto s = std::make_shared<Source>();
        s->audio.setSize (2, n);
        for (int ch = 0; ch < 2; ++ch) s->audio.copyFrom (ch, 0, capture, ch, 0, n);
        s->sampleRate = capRate; s->bpm = capBpm; s->startPpq = capPpq; s->barQuarters = capBar;
        setSource (s);
    }
    recState = idle;
}

static MemoryBlock toFlac (const Source& s)
{
    MemoryBlock block;
    std::unique_ptr<OutputStream> stream = std::make_unique<MemoryOutputStream> (block, false);
    FlacAudioFormat flac;
    if (auto w = flac.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (s.sampleRate)
                                                   .withNumChannels (2).withBitsPerSample (24)))
        w->writeFromAudioSampleBuffer (s.audio, 0, s.audio.getNumSamples());
    return block;
}

void MazokProcessor::setSource (std::shared_ptr<const Source> s)
{
    MemoryBlock flac;
    if (s != nullptr) flac = toFlac (*s);
    {
        const ScopedLock sl (dataLock);
        source = s;
        sourceFlac = std::move (flac);
        const auto points = s != nullptr ? (size_t) std::ceil (s->seconds() * mazok::envRate) + 1 : (size_t) 0;
        for (auto& e : envelopes) e.assign (points, 0.0f);
    }
    history.clear();
    ++sourceVersion;
    markDirty();
}

std::shared_ptr<const Source> MazokProcessor::getSource() const { const ScopedLock sl (dataLock); return source; }
mazok::Envelopes MazokProcessor::getEnvelopes() const           { const ScopedLock sl (dataLock); return envelopes; }

static std::shared_ptr<Source> readSource (AudioFormatReader& r)
{
    if (r.sampleRate <= 0 || r.lengthInSamples <= 0 || r.numChannels == 0) return {};
    auto s = std::make_shared<Source>();
    s->sampleRate = r.sampleRate;
    const int n = (int) jmin (r.lengthInSamples, (int64) (mazok::maxSeconds * r.sampleRate));
    s->audio.setSize (2, n);
    r.read (&s->audio, 0, n, 0, true, true);
    if (r.numChannels == 1) s->audio.copyFrom (1, 0, s->audio, 0, 0, n);
    return s;
}

bool MazokProcessor::loadFile (const File& f)
{
    AudioFormatManager m;
    m.registerBasicFormats();
    const std::unique_ptr<AudioFormatReader> r (m.createReaderFor (f));
    if (r == nullptr) return false;
    auto s = readSource (*r);
    if (s == nullptr) return false;
    s->bpm = hostBpm.load();
    s->barQuarters = hostBar.load();
    setSource (s);
    return true;
}

//==============================================================================
void MazokProcessor::beginEdit()
{
    history.push_back (getEnvelopes());
    if (history.size() > 50) history.erase (history.begin());
}

void MazokProcessor::undo()
{
    if (history.empty()) return;
    { const ScopedLock sl (dataLock); envelopes = history.back(); }
    history.pop_back();
    markDirty();
}

void MazokProcessor::paint (int fx, double a, double b, float va, float vb)
{
    if (b < a) { std::swap (a, b); std::swap (va, vb); }
    {
        const ScopedLock sl (dataLock);
        auto& e = envelopes[(size_t) fx];
        if (e.empty()) return;
        const int i0 = jlimit (0, (int) e.size() - 1, roundToInt (a * mazok::envRate));
        const int i1 = jlimit (0, (int) e.size() - 1, roundToInt (b * mazok::envRate));
        for (int i = i0; i <= i1; ++i)
            e[(size_t) i] = jlimit (0.0f, 1.0f, i1 > i0 ? jmap ((float) i, (float) i0, (float) i1, va, vb) : vb);
    }
    markDirty();
}

void MazokProcessor::clearFx (int fx)
{
    beginEdit();
    { const ScopedLock sl (dataLock); auto& e = envelopes[(size_t) fx]; std::fill (e.begin(), e.end(), 0.0f); }
    markDirty();
}

//==============================================================================
void MazokProcessor::run()
{
    while (! threadShouldExit())
    {
        if (! dirty.load()) { wait (-1); continue; }
        busy = true;
        dirty = false;

        const double rate = hostRate.load();
        const auto src = getSource();
        const auto env = getEnvelopes();
        const auto prm = currentParams();
        std::shared_ptr<const Playable> next;

        if (src != nullptr)
        {
            Source local;
            const Source* use = src.get();
            if (std::abs (src->sampleRate - rate) > 0.1)
            {
                local = *src;
                const double ratio = src->sampleRate / rate;
                const int n = (int) (src->audio.getNumSamples() / ratio);
                // zero padding keeps the interpolator inside its input
                AudioBuffer<float> in (2, src->audio.getNumSamples() + 512);
                in.clear();
                local.audio.setSize (2, n);
                for (int ch = 0; ch < 2; ++ch)
                {
                    in.copyFrom (ch, 0, src->audio, ch, 0, src->audio.getNumSamples());
                    WindowedSincInterpolator interp;
                    const int latency = (int) (interp.getBaseLatency() / ratio);
                    std::vector<float> out ((size_t) (n + latency));
                    interp.process (ratio, in.getReadPointer (ch), out.data(), (int) out.size());
                    FloatVectorOperations::copy (local.audio.getWritePointer (ch), out.data() + latency, n);
                }
                local.sampleRate = rate;
                use = &local;
            }
            auto made = std::make_shared<Playable>();
            if (mazok::render (*use, env, prm, made->r, [this] { return threadShouldExit() || dirty.load(); }))
            {
                made->dry.setSize (2, made->r.mix.getNumSamples());
                made->dry.clear();
                for (int ch = 0; ch < 2; ++ch) made->dry.copyFrom (ch, 0, use->audio, ch, 0, use->audio.getNumSamples());
                next = made;
            }
            else { busy = false; continue; }
        }
        {
            const SpinLock::ScopedLockType lock (playLock);
            std::swap (playable, next);
        }
        busy = false;       // the old render is freed here, never on the audio thread
    }
}

//==============================================================================
File MazokProcessor::exportFolder()
{
    return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Mazok");
}

File MazokProcessor::exportStem (int which) const
{
    std::shared_ptr<const Playable> p;
    { const SpinLock::ScopedLockType lock (playLock); p = playable; }
    const auto src = getSource();
    if (p == nullptr || src == nullptr) return {};

    const auto& audio = which < 0 ? p->r.mix : p->r.layers[(size_t) which];
    const double sr = p->r.sampleRate;
    int len = audio.getNumSamples();
    while (len > 0 && audio.getMagnitude (jmax (0, len - 256), jmin (256, len)) < 3.0e-5f) len -= jmin (256, len);
    if (len == 0) return {};

    // The file always starts on a bar line, so it only has to be dropped on that bar.
    const double bar = std::floor (src->startPpq / src->barQuarters + 1.0e-3);     // hosts report bar 2.99999 for bar 3
    const int offset = roundToInt ((src->startPpq - bar * src->barQuarters) * 60.0 / src->bpm * sr);
    const int pad = jmax (0, offset), skip = jlimit (0, len - 1, -offset);

    static const char* names[] { "Reverse", "Distortion", "Formant", "Stutter", "Delay" };
    const auto dir = exportFolder();
    if (! dir.createDirectory()) return {};
    const auto file = dir.getNonexistentChildFile (String ("Mazok_") + (which < 0 ? "Mix" : names[which])
                                                       + "_bar" + String ((int) bar + 1), ".wav", false);
    std::unique_ptr<OutputStream> stream = file.createOutputStream();
    if (stream == nullptr) return {};
    WavAudioFormat wav;
    auto w = wav.createWriterFor (stream, AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
    if (w == nullptr) return {};
    if (pad > 0) { AudioBuffer<float> z (2, pad); z.clear(); w->writeFromAudioSampleBuffer (z, 0, pad); }
    return w->writeFromAudioSampleBuffer (audio, skip, len - skip) ? file : File();
}

//==============================================================================
void MazokProcessor::getStateInformation (MemoryBlock& dest)
{
    ValueTree root ("mazok");
    root.appendChild (params.copyState(), nullptr);
    {
        const ScopedLock sl (dataLock);
        if (source != nullptr)
        {
            ValueTree s ("source");
            s.setProperty ("bpm", source->bpm, nullptr);
            s.setProperty ("ppq", source->startPpq, nullptr);
            s.setProperty ("bar", source->barQuarters, nullptr);
            s.setProperty ("flac", sourceFlac, nullptr);
            for (int fx = 0; fx < mazok::numFx; ++fx)
                s.setProperty ("env" + String (fx), MemoryBlock (envelopes[(size_t) fx].data(), envelopes[(size_t) fx].size() * sizeof (float)), nullptr);
            root.appendChild (s, nullptr);
        }
    }
    MemoryOutputStream out (dest, false);
    GZIPCompressorOutputStream gz (out, 3);
    root.writeToStream (gz);
}

void MazokProcessor::setStateInformation (const void* data, int size)
{
    const auto root = ValueTree::readFromGZIPData (data, (size_t) size);
    if (! root.hasType ("mazok")) return;
    if (const auto p = root.getChildWithName (params.state.getType()); p.isValid()) params.replaceState (p.createCopy());

    std::shared_ptr<Source> s;
    const auto t = root.getChildWithName ("source");
    if (const auto* flac = t["flac"].getBinaryData())
    {
        FlacAudioFormat f;
        const std::unique_ptr<AudioFormatReader> r (f.createReaderFor (new MemoryInputStream (*flac, false), true));
        if (r != nullptr) s = readSource (*r);
        if (s != nullptr)
        {
            s->bpm = jlimit (10.0, 999.0, (double) t["bpm"]);
            s->startPpq = t["ppq"];
            s->barQuarters = jmax (0.25, (double) t["bar"]);
        }
    }
    setSource (s);
    if (s != nullptr)
    {
        const ScopedLock sl (dataLock);
        for (int fx = 0; fx < mazok::numFx; ++fx)
            if (const auto* b = t["env" + String (fx)].getBinaryData())
            {
                auto& e = envelopes[(size_t) fx];
                std::memcpy (e.data(), b->getData(), jmin (b->getSize(), e.size() * sizeof (float)));
                for (auto& v : e) v = std::isfinite (v) ? jlimit (0.0f, 1.0f, v) : 0.0f;
            }
    }
    markDirty();
}

AudioProcessorEditor* MazokProcessor::createEditor()   { return new MazokEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter()      { return new MazokProcessor(); }
