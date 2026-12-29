#include "Processor.h"
#include "Editor.h"
#include <iostream>
using namespace juce;
using namespace mazok;

static int failures = 0;
static void check (bool ok, const String& what) { std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl; if (! ok) ++failures; }

// Crude sung vowel: 160 Hz harmonics through three formants, four words.
static Source voice (double sr, double seconds)
{
    Source s; s.sampleRate = sr; s.audio.setSize (2, (int) (sr * seconds)); s.audio.clear();
    for (int i = 0; i < s.audio.getNumSamples(); ++i)
    {
        const double t = i / sr, w = std::fmod (t, 2.0) - 1.0;
        if (w < 0 || w > 0.7) continue;
        double v = 0;
        for (int h = 1; h * 160.0 < 7000; ++h)
        {
            const double f = h * 160.0;
            const auto pk = [f] (double c, double bw) { return 1.0 / (1.0 + std::pow ((f - c) / bw, 2)); };
            v += (pk (700, 90) + 0.6 * pk (1200, 110) + 0.3 * pk (2600, 160)) * std::sin (MathConstants<double>::twoPi * f * t + h * h);
        }
        const float a = (float) (v * 0.12 * jmin (1.0, w / 0.02, (0.7 - w) / 0.05));
        s.audio.setSample (0, i, a); s.audio.setSample (1, i, a);
    }
    return s;
}
static Envelopes blank (const Source& s) { Envelopes e; for (auto& x : e) x.assign ((size_t) (s.seconds() * envRate) + 1, 0.0f); return e; }
static void fill (Envelope& e, double a, double b, float v) { for (int i = (int) (a * envRate); i < (int) (b * envRate); ++i) e[(size_t) i] = v; }
static float rms (const AudioBuffer<float>& b, double sr, double a, double z) { return b.getRMSLevel (0, (int) (a * sr), (int) ((z - a) * sr)); }

static std::vector<double> spectrum (const AudioBuffer<float>& b, double sr, double at)
{
    dsp::FFT fft (13); std::vector<float> d (16384);
    for (int i = 0; i < 8192; ++i) d[(size_t) i] = b.getSample (0, (int) (at * sr) + i) * (0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / 8192.0f));
    fft.performFrequencyOnlyForwardTransform (d.data());
    return { d.begin(), d.begin() + 4096 };
}
static double centroid (const std::vector<double>& s) { double a = 0, b = 0; for (size_t i = 0; i < s.size(); ++i) { a += (double) i * s[i] * s[i]; b += s[i] * s[i]; } return a / b; }

struct Head : AudioPlayHead
{
    int64 pos = 0; double sr = 48000, bpm = 140; bool playing = false;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setIsPlaying (playing); p.setBpm (bpm); p.setTimeInSamples (pos);
        p.setPpqPosition ((double) pos / sr * bpm / 60.0); p.setTimeSignature (TimeSignature { 4, 4 }); return p;
    }
};

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const double sr = 48000;
    const auto s = voice (sr, 8.0);
    Params p; Rendered r;
    auto env = blank (s);
    render (s, env, p, r);
    double diff = 0; for (int i = 0; i < s.audio.getNumSamples(); ++i) diff = jmax (diff, (double) std::abs (r.mix.getSample (0, i) - s.audio.getSample (0, i)));
    check (diff == 0, "nothing painted = untouched vocal");

    fill (env[fxReverse], 3.0, 3.7, 1.0f);              // second word
    render (s, env, p, r);
    const float early = rms (r.mix, sr, 1.75, 2.0), late = rms (r.mix, sr, 2.75, 2.99);
    check (late > early * 3 && late > 0.005f, "reverse reverb swells into the word: " + String (early, 5) + " -> " + String (late, 5));
    check (rms (r.mix, sr, 4.0, 4.9) < 1.0e-4f, "reverse reverb leaves nothing after the word");
    check (rms (r.mix, sr, 0.0, 0.9) < 1.0e-4f, "reverse reverb does not start too early");

    env = blank (s); fill (env[fxFormant], 1.0, 1.7, 1.0f);
    for (float shift : { -5.0f, 5.0f })
    {
        p.formShift = shift; render (s, env, p, r);
        const auto a = spectrum (s.audio, sr, 1.3), b = spectrum (r.mix, sr, 1.3);
        const double ratio = centroid (b) / centroid (a), want = std::pow (2.0, shift / 12.0);
        check (std::abs (ratio / want - 1) < 0.2, "formant " + String (shift) + " st: spectrum moved x" + String (ratio, 2) + ", wanted x" + String (want, 2));
        double on = 0, off = 0; const double f0 = 160.0 / (sr / 8192);
        for (int k = 1; k < 2000; ++k) { const double h = k / f0, d = std::abs (h - std::round (h)); (d < 0.1 ? on : d > 0.3 ? off : diff) += b[(size_t) k] * b[(size_t) k]; }
        check (on > off * 300, "formant keeps the pitch");
        check (std::abs (Decibels::gainToDecibels (rms (r.mix, sr, 1.2, 1.5) / rms (s.audio, sr, 1.2, 1.5))) < 3, "formant keeps the level");
    }

    env = blank (s); fill (env[fxDistortion], 1.0, 1.7, 1.0f); render (s, env, p, r);
    const auto thdA = spectrum (s.audio, sr, 1.3), thdB = spectrum (r.mix, sr, 1.3);
    double hiA = 0, hiB = 0; for (size_t k = 1300; k < 2500; ++k) { hiA += thdA[k]; hiB += thdB[k]; }
    check (hiB > hiA * 5, "distortion adds harmonics x" + String (hiB / hiA, 1));
    check (std::abs (r.mix.getSample (0, (int) (3.3 * sr)) - s.audio.getSample (0, (int) (3.3 * sr))) == 0, "unpainted word stays clean");

    env = blank (s); fill (env[fxStutter], 1.0, 1.7, 1.0f); render (s, env, p, r);
    double same = 0; for (int i = 1000; i < 5000; ++i) same = jmax (same, (double) std::abs (r.mix.getSample (0, 48000 + i) - r.mix.getSample (0, 48000 + 6000 + i)));
    check (same < 0.02, "stutter repeats the slice on 1/16");

    env = blank (s); fill (env[fxDelay], 1.0, 1.7, 1.0f); render (s, env, p, r);
    check (rms (r.mix, sr, 1.75, 2.0) > 0.01f, "delay rings after the word");

    env = blank (s); for (auto& e : env) fill (e, 0.0, 7.99, 1.0f);
    p = {}; p.delFeedback = 0.9f; p.distDrive = 1; p.revLength = 4;
    bool finite = true;
    for (double rate : { 44100.0, 96000.0 })
    {
        auto v = voice (rate, 8.0); render (v, env, p, r);
        for (int i = 0; i < r.mix.getNumSamples(); ++i) finite &= std::isfinite (r.mix.getSample (0, i)) && std::abs (r.mix.getSample (0, i)) < 8;
    }
    check (finite, "everything at maximum stays finite at 44.1 and 96 kHz");

    {
        const auto longer = voice (sr, 180.0); auto e = blank (longer); for (auto& x : e) fill (x, 0.0, 179.0, 0.8f);
        const auto t0 = Time::getMillisecondCounterHiRes(); render (longer, e, Params(), r);
        std::cout << "      3 min, all painted: " << (Time::getMillisecondCounterHiRes() - t0) / 1000 << " s" << std::endl;
    }

    // --- the plug-in as a host sees it ---
    const auto pump = [] (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    Head head; MazokProcessor proc; proc.setPlayHead (&head); proc.setPlayConfigDetails (2, 2, sr, 512); proc.prepareToPlay (sr, 512);
    AudioBuffer<float> block (2, 512), heard (2, 8 * 48000); MidiBuffer midi;
    const int64 barStart = 2 * (int64) (4 * 60.0 / 140 * sr);   // near bar 3
    const auto runHost = [&] (bool collect, bool feed)
    {
        head.playing = true; head.pos = barStart;
        for (int i = 0; i + 512 <= s.audio.getNumSamples(); i += 512)
        {
            block.clear(); if (feed) for (int ch = 0; ch < 2; ++ch) block.copyFrom (ch, 0, s.audio, ch, i, 512);
            proc.processBlock (block, midi);
            if (collect) for (int ch = 0; ch < 2; ++ch) heard.copyFrom (ch, i, block, ch, 0, 512);
            head.pos += 512;
        }
        head.playing = false; block.clear(); proc.processBlock (block, midi);
    };
    const auto settle = [&] { do pump (100); while (proc.isRendering()); };
    proc.arm(); runHost (false, true); settle();
    const auto src = proc.getSource();
    check (src != nullptr && src->audio.getNumSamples() == s.audio.getNumSamples() / 512 * 512 && src->bpm == 140, "records from the host");
    runHost (true, false);
    double off = 0; for (int i = 0; i < 380000; ++i) off = jmax (off, (double) std::abs (heard.getSample (0, i) - s.audio.getSample (0, i)));
    check (off < 1.0e-6, "plays back sample-aligned with the project");

    proc.beginEdit(); proc.paint (fxReverse, 3.0, 3.7, 0.9f, 0.9f); proc.beginEdit(); proc.paint (fxStutter, 5.2, 5.7, 0.7f, 0.7f); settle();
    MemoryBlock state; proc.getStateInformation (state);
    MazokProcessor copy; copy.setPlayConfigDetails (2, 2, sr, 512); copy.prepareToPlay (sr, 512); copy.setStateInformation (state.getData(), (int) state.getSize());
    check (copy.getSource() != nullptr && copy.getEnvelopes() == proc.getEnvelopes(), "project save/load keeps audio and paint (" + String (state.getSize() / 1024) + " KB)");
    copy.setStateInformation ("junk", 4);
    proc.undo(); check (proc.getEnvelopes()[fxStutter][1100] == 0.0f && proc.getEnvelopes()[fxReverse][620] > 0.8f, "undo");
    settle();
    const auto f = proc.exportStem (fxReverse);
    WavAudioFormat wav; std::unique_ptr<AudioFormatReader> rd (wav.createReaderFor (f.createInputStream().release(), true));
    check (rd != nullptr && f.getFileName().startsWith ("Mazok_Reverse_bar3"), "exports " + f.getFileName());
    check (proc.exportStem (fxDelay) == File(), "empty layer is not exported");
    proc.prepareToPlay (44100, 512); settle();
    f.deleteFile();

    if (argc > 1)
    {
        proc.prepareToPlay (sr, 512);
        proc.beginEdit(); proc.paint (fxReverse, 3.0, 3.7, 0.55f, 0.95f); proc.paint (fxDistortion, 1.0, 1.35, 0.3f, 0.8f); proc.paint (fxDistortion, 1.35, 1.7, 0.8f, 0.4f);
        proc.paint (fxFormant, 5.0, 5.4, 0.7f, 0.7f); proc.paint (fxStutter, 5.4, 5.7, 0.9f, 0.9f); proc.paint (fxDelay, 7.3, 7.7, 0.5f, 0.9f); settle();
        std::unique_ptr<AudioProcessorEditor> ed (proc.createEditor());
        pump (300);
        const auto shot = [&] (const String& name) { File o = File::getCurrentWorkingDirectory().getChildFile (String (argv[1]) + name); o.deleteFile(); FileOutputStream os (o); PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.5f), os); };
        shot ("_main.png");
        dynamic_cast<MazokEditor*> (ed.get())->selectFx (fxStutter); ed->setSize (820, 460); shot ("_small.png");
        ed.reset(); proc.setSource (nullptr); ed.reset (proc.createEditor()); pump (200); shot ("_empty.png");
    }
    std::cout << (failures ? "FAILED: " + String (failures) : String ("ALL PASSED")) << std::endl;
    return failures;
}
