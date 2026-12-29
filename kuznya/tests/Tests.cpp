#include "Processor.h"
#include "Editor.h"
#include "Presets.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstring>
#include <iostream>
using namespace juce;
using namespace kuznya;

static int failures = 0;
static void check (bool ok, const String& what) { std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl; if (! ok) ++failures; }
using Buf = AudioBuffer<float>;
constexpr double sr0 = 48000;

struct Head : AudioPlayHead
{
    int64 pos = 0; double sr = sr0, bpm = 120;
    Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setIsPlaying (true); p.setBpm (bpm); p.setTimeInSamples (pos); p.setPpqPosition ((double) pos / sr * bpm / 60); return p; }
};
struct Rig
{
    KuznyaProcessor p; Head h; double sr;
    explicit Rig (double r = sr0, int ch = 2, double bpm = 120) : sr (r) { h.sr = r; h.bpm = bpm; p.setPlayHead (&h); p.setPlayConfigDetails (ch, ch, r, 512); p.prepareToPlay (r, 512); }
    void set (const String& id, float v) { auto* q = p.state.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
    void on (int m, bool v = true) { set (String ("on_") + modules[(size_t) m].id, v ? 1.0f : 0.0f); }
    void run (Buf& b, int block = 512)
    {
        MidiBuffer midi;
        for (int i = 0; i < b.getNumSamples(); i += block)
        {
            const int n = jmin (block, b.getNumSamples() - i); float* c[2]; for (int k = 0; k < b.getNumChannels(); ++k) c[k] = b.getWritePointer (k, i);
            Buf v (c, b.getNumChannels(), n); p.processBlock (v, midi); h.pos += n;
        }
    }
};
static Buf tone (double hz, double secs, float a = 0.3f, double sr = sr0, int ch = 2)
{ Buf b (ch, (int) (secs * sr)); for (int c = 0; c < ch; ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, a * (float) std::sin (MathConstants<double>::twoPi * hz * i / sr)); return b; }
static Buf noise (double secs, float a, double sr = sr0) { Random r (7); Buf b (2, (int) (secs * sr)); for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, a * (r.nextFloat() * 2 - 1)); return b; }
static float rms (const Buf& b, double a, double z, double sr = sr0) { return b.getRMSLevel (0, (int) (a * sr), (int) ((z - a) * sr)); }
static bool sane (const Buf& b) { for (int c = 0; c < b.getNumChannels(); ++c) for (int i = 0; i < b.getNumSamples(); ++i) if (! (std::abs (b.getSample (c, i)) <= 0.9701f)) return false; return true; }
static std::vector<double> spec (const Buf& b, double at)
{ dsp::FFT f (14); std::vector<float> d (32768); for (int i = 0; i < 16384; ++i) { const float w = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / 16384); d[(size_t) i] = b.getSample (0, (int) (at * sr0) + i) * w * w; } f.performFrequencyOnlyForwardTransform (d.data()); return { d.begin(), d.begin() + 8192 }; }

//==============================================================================
// Demo material, all synthesised here.
static double hz (int midi) { return 440 * std::pow (2.0, (midi - 69) / 12.0); }
static void bassLine (Buf& b, double t0, double bpm, int bars, bool acid)
{
    const int riff[16] { 28, 28, 40, 28, 28, 31, 28, 40, 28, 28, 33, 28, 35, 34, 31, 26 };
    const int ac[16] { 33, 33, 45, 33, 36, 33, 48, 33, 33, 45, 33, 31, 33, 36, 43, 45 };
    const double st = 60 / bpm / 4; double ph = 0, ph2 = 0;
    for (int s = 0; s < bars * 16; ++s)
    {
        const double f = hz ((acid ? ac : riff)[s % 16]), len = st * (acid && s % 3 == 0 ? 0.95 : 0.7);
        const float vel = acid && s % 4 == 2 ? 0.45f : acid ? 0.25f : 0.35f;
        for (int i = 0; i < (int) (st * sr0); ++i)
        {
            const double t = i / sr0; ph = std::fmod (ph + f / sr0, 1.0); ph2 = std::fmod (ph2 + f * 1.006 / sr0, 1.0);
            const auto saw = [&] (double p, double q) { const double d = q / sr0; double v = 2 * p - 1; if (p < d) { const double x = p / d; v -= x + x - x * x - 1; } else if (p > 1 - d) { const double x = (p - 1) / d; v -= x * x + x + x + 1; } return v; };
            const float e = (float) jmin (1.0, t / 0.002, jmax (0.0, (len - t) / 0.01));
            const float v = (float) (acid ? saw (ph, f) : 0.5 * (saw (ph, f) + saw (ph2, f * 1.006))) * e * vel;
            const int k = (int) ((t0 + s * st) * sr0) + i; if (k < b.getNumSamples()) for (int c = 0; c < 2; ++c) b.addSample (c, k, v);
        }
    }
}
static void pluck (Buf& b, double t0, double secs, double f, float a, bool mute, int seed)
{
    const double per = sr0 / f - 0.5; const int n = (int) per; const float fr = (float) (per - n); std::vector<float> d ((size_t) n + 2); Random r (seed);
    float lp = 0; for (auto& v : d) { lp += 0.5f * (r.nextFloat() * 2 - 1 - lp); v = lp; }
    const float damp = mute ? 0.965f : 0.9985f; size_t w = 0; float last = 0, ap = 0, apx = 0;
    for (int i = 0; i < (int) (secs * sr0); ++i)
    {
        const float x = d[w], y = damp * 0.5f * (x + last); last = x;
        const float g = (1 - fr) / (1 + fr), z = g * y + apx - g * ap; apx = y; ap = z;
        d[w] = z; w = (w + 1) % (size_t) n;
        const float e = (float) jmin (1.0, i / 40.0, ((secs * sr0) - i) / 200.0);
        const int k = (int) (t0 * sr0) + i; if (k < b.getNumSamples()) for (int c = 0; c < 2; ++c) b.addSample (c, k, x * a * e);
    }
}
static void guitar (Buf& b, double t0, double bpm, int bars, int side)
{
    const double st = 60 / bpm / 4; const char* pat = "x.xxx.x.X...X...";
    const int root[4] { 40, 40, 43, 38 };
    for (int s = 0; s < bars * 16; ++s)
    {
        const char c = pat[s % 16]; if (c == '.') continue;
        const bool open = c == 'X'; const int n = open ? root[(s / 16) % 4] + (s % 16 == 12 ? 3 : 0) : 40;
        int k = 0; for (int add : { 0, 7, 12 }) pluck (b, t0 + s * st + side * 0.004, open ? st * 3.8 : st * 0.9, hz (n + add) * (1 + side * 0.0008), 0.33f, ! open, s * 10 + k++ + side * 999);
    }
    dsp::IIR::Coefficients<float>::Ptr lp = dsp::IIR::Coefficients<float>::makeLowPass (sr0, 2800, 0.9f);
    for (int c = 0; c < 2; ++c) { dsp::IIR::Filter<float> f (lp); auto* d = b.getWritePointer (c); for (int i = 0; i < b.getNumSamples(); ++i) d[i] = 1.6f * f.processSample (d[i]); }
}
static void snare (Buf& b, double t) { Random r ((int) (t * 1000)); for (int i = 0; i < (int) (0.18 * sr0); ++i) { const double s = i / sr0; const float v = (float) (0.35 * std::exp (-s * 28) * (r.nextFloat() * 2 - 1) + 0.4 * std::exp (-s * 22) * std::sin (MathConstants<double>::twoPi * 190 * s)); const int k = (int) (t * sr0) + i; if (k < b.getNumSamples()) for (int c = 0; c < 2; ++c) b.addSample (c, k, v); } }
static void kick (Buf& b, double t) { for (int i = 0; i < (int) (0.25 * sr0); ++i) { const double s = i / sr0; const float v = (float) (0.55 * std::exp (-s * 14) * std::sin (MathConstants<double>::twoPi * (48 * s + 5.5 * (1 - std::exp (-s * 35))))); const int k = (int) (t * sr0) + i; if (k < b.getNumSamples()) for (int c = 0; c < 2; ++c) b.addSample (c, k, v); } }
static void lead (Buf& b, double t0, double bpm, int bars)
{
    const int mel[8] { 76, 79, 83, 81, 79, 78, 74, 76 }; const double st = 60 / bpm * bars * 4 / 8.0;
    for (int s = 0; s < 8; ++s) for (int i = 0; i < (int) (st * sr0); ++i)
    { const double t = i / sr0, f = hz (mel[s]) * (1 + 0.004 * std::sin (t * 33) * jmin (1.0, t * 2)); double v = 0; for (int h = 1; h * f < 9000 && h < 18; ++h) v += std::sin (MathConstants<double>::twoPi * f * h * t) / h; const float e = (float) jmin (1.0, t / 0.01, (st * 0.85 - t) / 0.05); if (e <= 0) break; const int k = (int) ((t0 + s * st) * sr0) + i; if (k < b.getNumSamples()) for (int c = 0; c < 2; ++c) b.addSample (c, k, (float) v * e * 0.14f); }
}
static int byName (const char* n) { for (size_t i = 0; i < presets().size(); ++i) if (std::strcmp (presets()[i].name, n) == 0) return (int) i; std::cout << "no preset " << n << std::endl; std::exit (99); }
static void through (const char* preset, Buf& b, double bpm) { Rig r (sr0, 2, bpm); r.p.loadPreset (byName (preset)); r.run (b); }

static void demo (const File& out)
{
    const double bpm = 112, bar = 240 / bpm; Buf all (2, (int) (bar * 28 * sr0)); all.clear(); double t = 0;
    const auto add = [&] (const Buf& b, double at, float gain, float pan = 0) { for (int c = 0; c < 2; ++c) all.addFrom (c, (int) (at * sr0), b, c, 0, jmin (b.getNumSamples(), all.getNumSamples() - (int) (at * sr0)), gain * (c == 0 ? jmin (1.0f, 1 - pan) : jmin (1.0f, 1 + pan))); };
    const auto even = [&] (double from, double bars, float want) { const int a = (int) (from * sr0), n = (int) (bars * bar * sr0); const float g = want / jmax (all.getRMSLevel (0, a, n), all.getRMSLevel (1, a, n)); all.applyGain (a, n, g); };
    const auto blank = [&] (double bars) { Buf b (2, (int) (bars * bar * sr0)); b.clear(); return b; };
    { auto d = blank (2); bassLine (d, 0, bpm, 2, false); add (d, t, 0.8f); even (t, 2, 0.1f); t += 2 * bar; }
    for (auto* n : { "Дарксинт бас", "Кіберпанк бас" }) { auto d = blank (2); bassLine (d, 0, bpm, 2, false); through (n, d, bpm); add (d, t, 0.6f); even (t, 2, 0.1f); t += 2 * bar; }
    { auto d = blank (2); bassLine (d, 0, bpm, 2, true); add (d, t, 0.8f); even (t, 2, 0.1f); t += 2 * bar; }
    { auto d = blank (4); bassLine (d, 0, bpm, 4, true); through ("Acid 303", d, bpm); add (d, t, 0.6f); even (t, 4, 0.1f); t += 4 * bar; }
    { auto d = blank (2); guitar (d, 0, bpm, 2, 0); add (d, t, 0.8f); even (t, 2, 0.1f); t += 2 * bar; }
    for (auto* n : { "Метал ритм", "Шведська бензопила" }) { for (int s : { 0, 1 }) { auto d = blank (2); guitar (d, 0, bpm, 2, s); through (n, d, bpm); add (d, t, 0.5f, s ? 0.8f : -0.8f); } even (t, 2, 0.1f); t += 2 * bar; }
    {   // everything together
        const int n = 8; auto bs = blank (n + 2), dr = blank (n + 2), kk = blank (n + 2), ld = blank (n + 2);
        bassLine (bs, 0, bpm, n, false); through ("Дарксинт бас", bs, bpm); add (bs, t, 0.36f);
        for (int s : { 0, 1 }) { auto g = blank (n + 2); guitar (g, 0, bpm, n, s); through ("Метал ритм", g, bpm); add (g, t, 0.27f, s ? 0.9f : -0.9f); }
        for (int i = 0; i < n * 4; ++i) { kick (kk, i * bar / 4); if (i % 2) snare (dr, i * bar / 4); }
        through ("Снер із 80-х", dr, bpm); add (dr, t, 0.75f); add (kk, t, 0.9f);
        lead (ld, 4 * bar, bpm, 4); through ("Синтвейв лід", ld, bpm); add (ld, t, 0.5f); t += (n + 2) * bar;
    }
    const int len = jmin (all.getNumSamples(), (int) (t * sr0));
    all.applyGain (0.89f / all.getMagnitude (0, len)); all.applyGainRamp (len - (int) (1.5 * sr0), (int) (1.5 * sr0), 1, 0);
    out.deleteFile(); std::unique_ptr<OutputStream> os = out.createOutputStream(); WavAudioFormat w;
    if (auto wr = w.createWriterFor (os, AudioFormatWriterOptions().withSampleRate (sr0).withNumChannels (2).withBitsPerSample (16))) wr->writeFromAudioSampleBuffer (all, 0, len);
    std::cout << "demo " << len / sr0 << " s, bar = " << bar << " s" << std::endl;
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    { Rig r; auto a = noise (1, 0.5f), b = a; r.run (b); double d = 0; for (int i = 0; i < a.getNumSamples(); ++i) d = jmax (d, (double) std::abs (a.getSample (0, i) - b.getSample (0, i))); check (d == 0, "everything off = untouched signal"); }

    for (int m = 0; m < numModules; ++m)
    {
        bool ok = true, quiet = true;
        for (double sr : { 44100.0, 96000.0 }) for (float edge : { 0.0f, 1.0f })
        {
            const int types = m == mReverb || m == mDrive ? 5 : m == mPedal ? 4 : m == mAmp || m == mMod ? 3 : 1;
            for (int t = 0; t < types; ++t)
            {
                Rig r (sr); r.on (m); for (int i = 0; i < numParams; ++i) if (params[(size_t) i].module == m && ! isChoice (i)) r.p.state.getParameter (params[(size_t) i].id)->setValueNotifyingHost (edge);
                for (auto [mm, id] : { std::pair { (int) mReverb, "reType" }, { (int) mDrive, "drType" }, { (int) mPedal, "peType" }, { (int) mAmp, "amType" }, { (int) mMod, "moType" } }) if (mm == m) r.set (id, (float) t);
                auto b = noise (1.5, 1.0f, sr); r.run (b); ok &= sane (b);
                if (edge < 0.5f) { Buf z (2, (int) (3 * sr)); z.clear(); r.run (z); quiet &= rms (z, 2.5, 3, sr) < 1.0e-3f; }
            }
        }
        check (ok, String (modules[(size_t) m].host) + ": loud noise at both extremes stays bounded, 44.1 and 96 kHz");
        check (quiet, String (modules[(size_t) m].host) + ": goes silent afterwards");
    }
    { Rig r; r.on (mGate); auto a = noise (1, 0.001f); r.run (a); auto b = tone (200, 1); r.run (b); check (rms (a, .5, 1) < 1e-5f && rms (b, .5, 1) > 0.2f, "gate closes on noise, opens on signal"); }
    { Rig r; r.on (mAcid); r.set ("acCut", 500); r.set ("acEnv", 0); r.set ("acRes", 0); r.set ("acDrive", 0); auto lo = tone (100, 1, .1f), hi = tone (4000, 1, .1f); r.run (lo); r.run (hi); check (rms (lo, .5, 1) > rms (hi, .5, 1) * 100, "acid filter cuts highs");
      r.set ("acRes", 1); auto n = noise (2, 0.02f); r.run (n); auto s = spec (n, 1); const int k = (int) (std::max_element (s.begin(), s.end()) - s.begin()); check (std::abs (k * sr0 / 16384 / 500 - 1) < 0.12, "acid resonance sings at the cutoff: " + String (k * sr0 / 16384, 0) + " Hz"); }
    for (int t : { 0, 1, 2, 3 }) { Rig r; r.on (mPedal); r.set ("peType", (float) t); r.set ("peGain", 1); r.set ("peTone", 1); auto b = tone (3100, 1, .3f); r.run (b); auto s = spec (b, .5); double h = 0, al = 0; for (size_t k = 100; k < 7000; ++k) { const double f = (double) k * sr0 / 16384, d = std::abs (f - std::round (f / 3100) * 3100); if (d < 40) h = jmax (h, s[k]); else if (d > 200) al = jmax (al, s[k]); } const double db = 20 * std::log10 (al / h); check (db < -34, "pedal " + String (t) + ": aliasing " + String (db, 0) + " dB"); }
    { Rig r; r.on (mDrive); r.set ("drGain", 1); r.set ("drType", 1); r.set ("drLow", 200); auto b = tone (40, 1, .3f); r.run (b); auto s = spec (b, .5); check (s[14] > 5 * *std::max_element (s.begin() + 30, s.end()), "clean lows keep the sub bass"); }
    { Rig r; r.on (mDelay); r.set ("deMode", 0); r.set ("deTime", 2); r.set ("deWow", 0); r.set ("deMix", 1); Buf b (2, 96000); b.clear(); b.setSample (0, 100, .9f); r.run (b); int k = 1000; for (int i = 1000; i < 40000; ++i) if (std::abs (b.getSample (0, i)) > std::abs (b.getSample (0, k))) k = i; check (std::abs (k - 24100) < 12, "quarter-note delay at 120 BPM: " + String ((k - 100) / 48.0, 1) + " ms"); }
    for (float want : { 1.0f, 4.0f }) { Rig r; r.on (mReverb); r.set ("reDecay", want); r.set ("reMix", 1); r.set ("reHigh", 18000); auto b = noise (0.3, .5f); r.run (b); Buf z (2, (int) (want * 1.2 * sr0)); z.clear(); r.run (z); const double a = want * .15, c = want * .65; const double t60 = 60 * (c - a) / (20 * std::log10 (rms (z, a, a + .1) / rms (z, c, c + .1))); check (std::abs (t60 / want - 1) < 0.3, "reverb decay " + String (want) + " s measured " + String (t60, 2) + " s");
        double lr = 0, ll = 0, rr = 0; for (int i = 4800; i < 40000; ++i) { const double x = z.getSample (0, i), y = z.getSample (1, i); lr += x * y; ll += x * x; rr += y * y; } check (std::abs (lr / std::sqrt (ll * rr)) < 0.3 && std::abs (10 * std::log10 (ll / rr)) < 2, "reverb is wide and balanced"); }
    { Rig r; r.on (mPump); r.set ("puAmt", 1); auto b = tone (1000, 2); r.run (b); check (rms (b, 1.0, 1.03) < rms (b, 1.45, 1.49) * 0.3f, "pump ducks on the beat"); }
    { Rig a, b; for (auto* r : { &a, &b }) { r->p.loadPreset (byName ("Метал ритм")); } auto x = tone (110, 1), y = x; a.run (x, 512); b.run (y, 64); check (std::abs (Decibels::gainToDecibels (rms (x, .3, 1) / rms (y, .3, 1))) < 0.2, "same sound at any buffer size"); }
    { Rig r (sr0, 1); r.p.loadPreset (byName ("Космічний зал")); auto x = tone (300, 1, .3f, sr0, 1); r.run (x, 1024); check (sane (x) && rms (x, .5, 1) > .05f, "mono and oversized buffers work"); }
    { Rig r; r.p.loadPreset (byName ("Метал ритм")); auto x = tone (110, .5); r.run (x); r.p.moveModule (mReverb, 0); r.on (mReverb); r.on (mAmp, false); auto y = tone (110, .5); r.run (y); MemoryBlock s; r.p.getStateInformation (s); KuznyaProcessor c; c.setStateInformation (s.getData(), (int) s.getSize()); check (sane (y) && c.getOrder() == r.p.getOrder() && c.getOrder()[0] == mReverb && c.state.getRawParameterValue ("peGain")->load() < 0.13f, "reordering while playing, project save/load"); c.setStateInformation ("junk", 4); }
    for (size_t i = 0; i < presets().size(); ++i)
    {
        Buf b (2, (int) (4 * sr0)); b.clear(); if (i == 5 || i == 6 || i == 7 || i == 8) guitar (b, 0, 120, 2, 0); else bassLine (b, 0, 120, 2, false);
        const float dry = rms (b, 0, 4); Rig r; r.p.loadPreset ((int) i); r.run (b); const float d = Decibels::gainToDecibels (rms (b, 0, 4) / dry);
        check (sane (b) && std::abs (d) < 12, "preset " + String::fromUTF8 (presets()[i].name) + ": " + String (d, 1) + " dB, peak " + String (b.getMagnitude (0, b.getNumSamples()), 2));
    }
    { Rig r; for (int m = 0; m < numModules; ++m) r.on (m); auto b = noise (10, .3f); const auto t = Time::getMillisecondCounterHiRes(); r.run (b, 256); std::cout << "      everything on: " << (Time::getMillisecondCounterHiRes() - t) / 100 << " % of one core" << std::endl; }

    if (argc > 1)
    {
        demo (File::getCurrentWorkingDirectory().getChildFile (String (argv[1]) + "_demo.wav"));
        Rig r; r.p.loadPreset (byName ("Соло гітара 80-х")); std::unique_ptr<AudioProcessorEditor> ed (r.p.createEditor());
        const auto shot = [&] (const String& n) { MessageManager::getInstance()->runDispatchLoopUntil (120); File o = File::getCurrentWorkingDirectory().getChildFile (String (argv[1]) + n); o.deleteFile(); FileOutputStream os (o); PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.5f), os); };
        auto* k = dynamic_cast<KuznyaEditor*> (ed.get()); k->select (mReverb); shot ("_reverb.png"); k->select (mPedal); shot ("_pedal.png"); ed->setSize (860, 430); k->select (mAcid); shot ("_acid.png");
    }
    std::cout << (failures ? "FAILED: " + String (failures) : String ("ALL PASSED")) << std::endl;
    return failures;
}
