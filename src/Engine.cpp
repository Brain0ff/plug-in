#include "Engine.h"
#include <complex>

namespace mazok
{
using Buffer = juce::AudioBuffer<float>;
using Cpx = std::complex<float>;
struct Range { int a, b; };

float envAt (const Envelope& e, double seconds)
{
    const double p = seconds * envRate;
    const int i = (int) std::floor (p);
    const auto at = [&] (int k) { return k >= 0 && k < (int) e.size() ? e[(size_t) k] : 0.0f; };
    const auto f = (float) (p - i);
    return at (i) * (1.0f - f) + at (i + 1) * f;
}

// Painted stretches, in samples.
static std::vector<Range> regions (const Envelope& e, double sr, int length)
{
    std::vector<Range> out;
    const int n = (int) e.size();
    for (int i = 0; i < n;)
    {
        if (e[(size_t) i] <= 0.001f) { ++i; continue; }
        int j = i;
        while (j < n && e[(size_t) j] > 0.001f) ++j;
        const int a = juce::jlimit (0, length, (int) ((i - 1) * sr / envRate));
        const int b = juce::jlimit (0, length, (int) (j * sr / envRate) + 1);
        if (b > a) out.push_back ({ a, b });
        i = j;
    }
    return out;
}

static int fftOrderFor (int n) { int o = 1; while ((1 << o) < n) ++o; return o; }

//==============================================================================
// Reverse reverb: every painted stretch is convolved with a noise tail that
// grows instead of decaying, so the swell lands exactly on the painted word.
static bool renderReverse (const Buffer& in, const Envelope& env, const Params& p, double sr,
                           Buffer& out, const std::function<bool()>& stop)
{
    const int irLen = juce::jmax (64, (int) (p.revLength * sr));
    Buffer ir (2, irLen);
    juce::Random rng (20261229);

    for (int ch = 0; ch < 2; ++ch)
    {
        auto* d = ir.getWritePointer (ch);
        float lp = 0.0f, hp = 0.0f, hpIn = 0.0f;
        double energy = 0.0;
        for (int i = 0; i < irLen; ++i)
        {
            const float t = (float) i / (float) irLen;                 // 0 = the word, 1 = far before it
            const float cutoff = juce::jmap (t, 2500.0f + 14000.0f * p.revBright, 700.0f + 5000.0f * p.revBright);
            const float c = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * cutoff / (float) sr);
            lp += c * (rng.nextFloat() * 2.0f - 1.0f - lp);
            const float h = 0.975f * (hp + lp - hpIn);
            hpIn = lp; hp = h;
            const float decay = std::pow (10.0f, -2.5f * t) * (1.0f - t);
            const float v = h * decay * juce::jmin (1.0f, (float) i / (0.004f * (float) sr));
            d[irLen - 1 - i] = v;                                      // reversed in time
            energy += (double) v * v;
        }
        ir.applyGain (ch, 0, irLen, (float) (1.0 / std::sqrt (juce::jmax (1.0e-12, energy))));
    }

    const int order = juce::jmax (12, fftOrderFor (irLen * 2));
    const int size = 1 << order, hop = size - irLen + 1;
    juce::dsp::FFT fft (order);

    std::array<std::vector<float>, 2> irSpec;
    for (int ch = 0; ch < 2; ++ch)
    {
        irSpec[(size_t) ch].assign ((size_t) size * 2, 0.0f);
        std::copy_n (ir.getReadPointer (ch), irLen, irSpec[(size_t) ch].begin());
        fft.performRealOnlyForwardTransform (irSpec[(size_t) ch].data());
    }

    std::vector<float> work ((size_t) size * 2);
    for (auto r : regions (env, sr, in.getNumSamples()))
        for (int pos = r.a; pos < r.b; pos += hop)
            for (int ch = 0; ch < 2; ++ch)
            {
                if (stop()) return false;
                std::fill (work.begin(), work.end(), 0.0f);
                const int n = juce::jmin (hop, r.b - pos);
                const auto* s = in.getReadPointer (ch);
                for (int i = 0; i < n; ++i)
                    work[(size_t) i] = s[pos + i] * envAt (env, (pos + i) / sr);
                fft.performRealOnlyForwardTransform (work.data());
                auto* a = reinterpret_cast<Cpx*> (work.data());
                auto* b = reinterpret_cast<const Cpx*> (irSpec[(size_t) ch].data());
                for (int k = 0; k < size; ++k) a[k] *= b[k];
                fft.performRealOnlyInverseTransform (work.data());
                auto* o = out.getWritePointer (ch);
                const int offset = pos - (irLen - 1);
                for (int i = 0; i < size; ++i)
                    if (const int t = offset + i; t >= 0 && t < out.getNumSamples())
                        o[t] += work[(size_t) i] * p.revLevel;
            }

    // Fade in if the swell was cut by the start of the recording.
    const int fade = juce::jmin (out.getNumSamples(), (int) (0.005 * sr));
    out.applyGainRamp (0, fade, 0.0f, 1.0f);
    return true;
}

//==============================================================================
// Formants: the spectral envelope is moved, the harmonics (pitch) stay in place.
static bool applyFormant (Buffer& io, const Envelope& env, const Params& p, double sr,
                          const std::function<bool()>& stop)
{
    if (std::abs (p.formShift) < 0.01f && std::abs (p.formLevel - 1.0f) < 0.001f) return true;
    const int order = sr > 60000.0 ? 12 : 11;
    const int size = 1 << order, hop = size / 4, half = size / 2;
    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);

    const int lifter = (int) (sr * 0.0015);
    std::vector<float> spec ((size_t) size * 2), cep ((size_t) size * 2), logEnv ((size_t) half + 1);

    for (auto r : regions (env, sr, io.getNumSamples()))
        for (int ch = 0; ch < 2; ++ch)
        {
            const int len = r.b - r.a;
            std::vector<float> wet ((size_t) (len + size * 2), 0.0f);
            const auto* s = io.getReadPointer (ch);

            for (int f = -size + hop; f < len; f += hop)
            {
                if (stop()) return false;
                std::fill (spec.begin(), spec.end(), 0.0f);
                double inEnergy = 0.0;
                for (int i = 0; i < size; ++i)
                    if (const int t = r.a + f + i; t >= 0 && t < io.getNumSamples())
                    {
                        spec[(size_t) i] = s[t] * window[(size_t) i];
                        inEnergy += std::abs (spec[(size_t) i]);
                    }
                if (inEnergy < 1.0e-5) continue;

                fft.performRealOnlyForwardTransform (spec.data());
                auto* x = reinterpret_cast<Cpx*> (spec.data());

                std::fill (cep.begin(), cep.end(), 0.0f);
                auto* c = reinterpret_cast<Cpx*> (cep.data());
                for (int k = 0; k < size; ++k)
                    c[k] = std::log (std::abs (x[k <= half ? k : size - k]) + 1.0e-6f);
                fft.performRealOnlyInverseTransform (cep.data());
                for (int i = 0; i < size; ++i)
                {
                    const int q = juce::jmin (i, size - i);
                    cep[(size_t) i] *= q >= lifter ? 0.0f
                                     : 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) q / (float) lifter);
                }
                std::fill (cep.begin() + size, cep.end(), 0.0f);
                fft.performRealOnlyForwardTransform (cep.data());
                for (int k = 0; k <= half; ++k) logEnv[(size_t) k] = c[k].real();

                const float amount = envAt (env, (r.a + f + half) / sr);
                const float ratio = std::pow (2.0f, p.formShift * amount / 12.0f);
                double e0 = 0.0, e1 = 0.0;
                for (int k = 0; k <= half; ++k)
                {
                    const float from = juce::jmin ((float) half, (float) k / ratio);
                    const int i0 = (int) from, i1 = juce::jmin (half, i0 + 1);
                    const float target = logEnv[(size_t) i0] + (from - (float) i0) * (logEnv[(size_t) i1] - logEnv[(size_t) i0]);
                    const float g = std::exp (juce::jlimit (-4.0f, 3.0f, target - logEnv[(size_t) k]));
                    e0 += std::norm (x[k]);
                    x[k] *= g;
                    e1 += std::norm (x[k]);
                }
                const float match = (float) std::sqrt (e0 / juce::jmax (1.0e-12, e1));
                for (int k = 0; k <= half; ++k) x[k] *= match;
                for (int k = 1; k < half; ++k) x[size - k] = std::conj (x[k]);
                fft.performRealOnlyInverseTransform (spec.data());
                for (int i = 0; i < size; ++i)
                    if (const int t = f + i; t >= 0 && t < len)
                        wet[(size_t) t] += spec[(size_t) i] * window[(size_t) i] / 1.5f;
            }

            auto* d = io.getWritePointer (ch);
            for (int i = 0; i < len; ++i)
            {
                const float m = juce::jmin (1.0f, envAt (env, (r.a + i) / sr) * 10.0f);
                d[r.a + i] += (wet[(size_t) i] * p.formLevel - d[r.a + i]) * m;
            }
        }
    return true;
}

//==============================================================================
static bool applyDistortion (Buffer& io, const Envelope& env, const Params& p, double sr,
                             const std::function<bool()>& stop)
{
    const float drive = std::pow (10.0f, (6.0f + 36.0f * p.distDrive) / 20.0f);
    const float cutoff = 900.0f * std::pow (18.0f, p.distTone);
    const float comp = 0.75f / std::pow (drive, 0.25f);

    for (auto r : regions (env, sr, io.getNumSamples()))
    {
        if (stop()) return false;
        const int pad = (int) (0.02 * sr), len = r.b - r.a;
        juce::dsp::Oversampling<float> os (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        const int block = len + pad * 2;
        os.initProcessing ((size_t) block);
        const int latency = juce::roundToInt (os.getLatencyInSamples());
        Buffer wet (2, block);
        wet.clear();
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
                if (const int t = r.a - pad + i; t >= 0 && t < io.getNumSamples())
                    wet.setSample (ch, i, io.getSample (ch, t));

        juce::dsp::AudioBlock<float> b (wet);
        auto up = os.processSamplesUp (b);
        const float bias = 0.15f, dc = std::tanh (bias);
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto* d = up.getChannelPointer (ch);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
                d[i] = std::tanh (d[i] * drive + bias) - dc;
        }
        os.processSamplesDown (b);

        const float c = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * cutoff / (float) sr);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* w = wet.getWritePointer (ch);
            float a1 = 0.0f, a2 = 0.0f, hp = 0.0f;
            for (int i = 0; i < block; ++i)
            {
                a1 += c * (w[i] - a1);
                a2 += c * (a1 - a2);
                hp += 0.005f * (a2 - hp);
                w[i] = a2 - hp;
            }
            auto* d = io.getWritePointer (ch);
            for (int i = 0; i < len; ++i)
            {
                const float m = envAt (env, (r.a + i) / sr);
                const float v = w[juce::jmin (block - 1, pad + i + latency)] * comp * p.distLevel;
                d[r.a + i] += (v - d[r.a + i]) * m;
            }
        }
    }
    return true;
}

//==============================================================================
static bool applyStutter (Buffer& io, const Envelope& env, const Params& p, double sr, double bpm,
                          const std::function<bool()>& stop)
{
    const int slice = juce::jmax (32, juce::roundToInt (p.stutBeats * 60.0 / bpm * sr));
    const int edge = juce::jmin (slice / 4, (int) (0.003 * sr));

    for (auto r : regions (env, sr, io.getNumSamples()))
    {
        if (stop()) return false;
        for (int ch = 0; ch < 2; ++ch)
        {
            std::vector<float> grain ((size_t) slice, 0.0f);
            auto* d = io.getWritePointer (ch);
            for (int i = 0; i < slice && r.a + i < io.getNumSamples(); ++i)
                grain[(size_t) i] = d[r.a + i];
            for (int i = 0; i < r.b - r.a; ++i)
            {
                const int k = i / slice, q = i % slice;
                float g = std::pow (1.0f - 0.6f * p.stutFade, (float) k) * p.stutLevel;
                if (k > 0 && q < edge)  g *= (float) q / (float) edge;
                if (slice - q < edge)   g *= (float) (slice - q) / (float) edge;
                const float m = envAt (env, (r.a + i) / sr);
                d[r.a + i] += (grain[(size_t) q] * g - d[r.a + i]) * m;
            }
        }
    }
    return true;
}

//==============================================================================
static bool renderDelay (const Buffer& in, const Envelope& env, const Params& p, double sr, double bpm,
                         Buffer& out, const std::function<bool()>& stop)
{
    if (regions (env, sr, in.getNumSamples()).empty()) return true;
    const int d = juce::jmax (32, juce::roundToInt (p.delBeats * 60.0 / bpm * sr));
    std::vector<float> l ((size_t) d, 0.0f), r ((size_t) d, 0.0f);
    float fl = 0.0f, fr = 0.0f;
    const float c = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 4500.0f / (float) sr);
    int w = 0;
    const int total = out.getNumSamples(), fadeFrom = total - (int) (0.5 * sr);

    for (int i = 0; i < total; ++i)
    {
        if ((i & 0xffff) == 0 && stop()) return false;
        float x = 0.0f;
        if (i < in.getNumSamples())
            x = 0.5f * (in.getSample (0, i) + in.getSample (1, i)) * envAt (env, i / sr);
        const float ol = l[(size_t) w], orr = r[(size_t) w];
        fl += c * (ol - fl);
        fr += c * (orr - fr);
        l[(size_t) w] = x + fr * p.delFeedback;     // ping-pong
        r[(size_t) w] = fl * p.delFeedback;
        const float g = p.delLevel * (i > fadeFrom ? (float) (total - i) / (float) (total - fadeFrom) : 1.0f);
        out.setSample (0, i, (ol + 0.25f * orr) * g);
        out.setSample (1, i, (orr + 0.25f * ol) * g);
        if (++w == d) w = 0;
    }
    return true;
}

//==============================================================================
bool render (const Source& src, const Envelopes& env, const Params& p, Rendered& out,
             const std::function<bool()>& stop)
{
    const double sr = src.sampleRate;
    const int n = src.audio.getNumSamples(), total = n + (int) (tailSeconds * sr);
    out.sampleRate = sr; out.bpm = src.bpm; out.startPpq = src.startPpq; out.sourceLength = n;

    out.main.setSize (2, total);
    out.main.clear();
    for (int ch = 0; ch < 2; ++ch)
        out.main.copyFrom (ch, 0, src.audio, juce::jmin (ch, src.audio.getNumChannels() - 1), 0, n);

    // Inserts only see the recording itself, never the tail.
    Buffer vocal (out.main.getArrayOfWritePointers(), 2, n);
    if (! applyFormant (vocal, env[fxFormant], p, sr, stop)) return false;
    if (! applyDistortion (vocal, env[fxDistortion], p, sr, stop)) return false;
    if (! applyStutter (vocal, env[fxStutter], p, sr, src.bpm, stop)) return false;

    for (int fx = 0; fx < numFx; ++fx)
    {
        auto& layer = out.layers[(size_t) fx];
        layer.setSize (2, total);
        layer.clear();
        if (isSend (fx)) continue;
        for (auto r : regions (env[(size_t) fx], sr, n))
            for (int i = r.a; i < r.b; ++i)
            {
                const float m = juce::jmin (1.0f, envAt (env[(size_t) fx], i / sr) * 10.0f);
                for (int ch = 0; ch < 2; ++ch)
                    layer.setSample (ch, i, vocal.getSample (ch, i) * m);
            }
    }
    if (! renderReverse (vocal, env[fxReverse], p, sr, out.layers[fxReverse], stop)) return false;
    if (! renderDelay (vocal, env[fxDelay], p, sr, src.bpm, out.layers[fxDelay], stop)) return false;

    out.mix.makeCopyOf (out.main);
    for (int fx : { (int) fxReverse, (int) fxDelay })
        for (int ch = 0; ch < 2; ++ch)
            out.mix.addFrom (ch, 0, out.layers[(size_t) fx], ch, 0, total);
    return ! stop();
}
}
