#include "Dsp.h"
#include <cmath>

namespace kuznya
{
constexpr float pi = juce::MathConstants<float>::pi, twoPi = juce::MathConstants<float>::twoPi;
static float dB (float v)                       { return std::pow (10.0f, v * 0.05f); }
static float pole (double hz, double sr)        { return 1.0f - std::exp (-twoPi * (float) (juce::jmin (hz, sr * 0.49) / sr)); }
static float hard (float x)                     { return juce::jlimit (-1.0f, 1.0f, x); }

struct LP { float z = 0; float operator() (float x, float c) { return z += c * (x - z); } };
struct HP { float z = 0; float operator() (float x, float c) { z += c * (x - z); return x - z; } };

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
    float operator() (float x, int c)
    {
        const float y = b0 * x + z1[c];
        z1[c] = b1 * x - a1 * y + z2[c];
        z2[c] = b2 * x - a2 * y;
        return y;
    }
    void set (double B0, double B1, double B2, double A0, double A1, double A2)
    {
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0); a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }
    static double w (double f, double sr) { return juce::MathConstants<double>::twoPi * juce::jmin (f, sr * 0.45) / sr; }
    void peak (double f, double q, double gain, double sr)
    {
        const double A = std::pow (10.0, gain / 40), o = w (f, sr), al = std::sin (o) / (2 * q), c = std::cos (o);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void lowpass (double f, double q, double sr)
    {
        const double o = w (f, sr), al = std::sin (o) / (2 * q), c = std::cos (o);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highpass (double f, double q, double sr)
    {
        const double o = w (f, sr), al = std::sin (o) / (2 * q), c = std::cos (o);
        set ((1 + c) / 2, -1 - c, (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void shelf (bool high, double f, double gain, double sr)
    {
        const double A = std::pow (10.0, gain / 40), o = w (f, sr), c = std::cos (o), k = 2 * std::sqrt (A) * std::sin (o) / 2 * std::sqrt (2.0), s = high ? -1 : 1;
        set (A * ((A + 1) - s * (A - 1) * c + k), s * 2 * A * ((A - 1) - s * (A + 1) * c), A * ((A + 1) - s * (A - 1) * c - k),
             (A + 1) + s * (A - 1) * c + k, -s * 2 * ((A - 1) + s * (A + 1) * c), (A + 1) + s * (A - 1) * c - k);
    }
};

// Runs a per-sample function at 4x or 8x the sample rate, so clipping does not alias.
struct Over
{
    explicit Over (int stages) : os (2, (size_t) stages, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false) {}
    juce::dsp::Oversampling<float> os;
    void prepare() { os.initProcessing (chunk); os.reset(); }
    template <typename F> void run (float* const* io, int n, F&& f)
    {
        juce::dsp::AudioBlock<float> b (io, 2, (size_t) n);
        auto up = os.processSamplesUp (b);
        for (int c = 0; c < 2; ++c)
        {
            auto* d = up.getChannelPointer ((size_t) c);
            for (size_t i = 0; i < up.getNumSamples(); ++i) d[i] = f (d[i], c);
        }
        os.processSamplesDown (b);
    }
};

struct DelayLine
{
    std::vector<float> d; int mask = 0, w = 0;
    void size (int n) { d.assign ((size_t) juce::nextPowerOfTwo (n + 8), 0.0f); mask = (int) d.size() - 1; w = 0; }
    void clear() { std::fill (d.begin(), d.end(), 0.0f); }
    void push (float x) { w = (w + 1) & mask; d[(size_t) w] = x; }
    float at (int back) const { return d[(size_t) ((w - back) & mask)]; }
    float read (float back) const           // cubic
    {
        back = juce::jlimit (1.0f, (float) mask - 4.0f, back);
        const int i = (int) back; const float f = back - (float) i;
        const float a = at (i - 1), b = at (i), c = at (i + 1), e = at (i + 2);
        return b + 0.5f * f * (c - a + f * (2 * a - 5 * b + 4 * c - e + f * (3 * (b - c) + e - a)));
    }
};

//==============================================================================
struct Gate : Unit
{
    double sr = 48000; float env = 0, g = 0; int hold = 0;
    void prepare (double r) override { sr = r; reset(); }
    void reset() override { env = 0; g = 0; hold = 0; }
    void process (float* const* io, int n, const float* p, const Clock&) override
    {
        const float open = dB (p[gaThr]), shut = open * 0.6f, fall = pole (25, sr), att = pole (500, sr), rel = 1.0f - std::exp (-1.0f / (p[gaRel] * 0.001f * (float) sr));
        for (int i = 0; i < n; ++i)
        {
            const float x = juce::jmax (std::abs (io[0][i]), std::abs (io[1][i]));
            env = x > env ? x : env + fall * (x - env);
            if (env > open) hold = (int) (0.02 * sr);
            else if (env < shut && hold > 0) --hold;
            const float t = hold > 0 ? 1.0f : 0.0f;
            g += (t > g ? att : rel) * (t - g);
            io[0][i] *= g; io[1][i] *= g;
        }
    }
};

//==============================================================================
struct Acid : Unit
{
    double sr = 48000, os = 192000; Over over { 2 }; float s[2][4] {}, env = 0, env2 = 0, mod = 0;
    float freq[2] {};
    void prepare (double r) override { sr = r; os = r * 4; over.prepare(); reset(); }
    void reset() override { over.os.reset(); for (auto& c : s) for (auto& v : c) v = 0; env = env2 = mod = 0; freq[0] = freq[1] = 0; }
    static float randomStep (juce::int64 k) { auto h = (juce::uint64) k * 0x9E3779B97F4A7C15ull; h ^= h >> 31; h *= 0xBF58476D1CE4E5B9ull; h ^= h >> 29; return (float) (h & 0xffff) / 32767.5f - 1.0f; }
    void process (float* const* io, int n, const float* p, const Clock& ck) override
    {
        const float dec = 1.0f - std::exp (-1.0f / (p[acDec] * 0.001f * (float) sr));
        for (int i = 0; i < n; ++i)
        {
            const float x = juce::jmax (std::abs (io[0][i]), std::abs (io[1][i]));
            env = x > env ? env + 0.05f * (x - env) : env + dec * (x - env);
        }
        constexpr double beats[] { 4, 2, 1, 0.5, 0.25, 0.125 };
        const double ph = ck.ppq / beats[(int) p[acRate]], fr = ph - std::floor (ph);
        const int shape = (int) p[acShape];
        const float lfo = shape == 0 ? std::sin (twoPi * (float) fr) : shape == 1 ? 1.0f - 2.0f * (float) fr : randomStep ((juce::int64) std::floor (ph));
        mod += juce::jmin (1.0f, (float) n / (0.003f * (float) sr)) * (lfo - mod);

        const float octaves = p[acEnv] * juce::jmin (1.0f, env * 2.0f) * 5.0f + mod * p[acLfo] * 3.0f;
        const float target = juce::jlimit (25.0f, (float) juce::jmin (18000.0, sr * 0.45), p[acCut] * std::pow (2.0f, octaves));
        const float k = p[acRes] * 4.3f, pre = 1.0f + p[acDrive] * p[acDrive] * 15.0f, makeup = (1.0f + k * 0.35f) / std::sqrt (pre);
        const float slide = 1.0f / (float) (n * 4);
        if (freq[0] == 0) freq[0] = freq[1] = target;
        const float step = (target - freq[0]) * slide;
        over.run (io, n, [&] (float x, int c)
        {
            freq[c] += step;
            const float g = pi * freq[c] / (float) os, G = g / (1 + g), G2 = G * G;     // g is small at 4x
            auto* z = s[c];
            const float S = (G2 * G * z[0] + G2 * z[1] + G * z[2] + z[3]) * (1 - G);
            const float in = x * pre;
            float u = (in - k * S) / (1 + k * G2 * G2);
            u = std::tanh (u);
            for (int j = 0; j < 4; ++j) { const float v = (u - z[j]) * G, y = v + z[j]; z[j] = y + v; u = y; }
            return u * makeup;
        });
        freq[0] = freq[1] = target;
    }
};

//==============================================================================
struct Pedal : Unit
{
    double os = 384000; Over over { 3 }; HP hpA[2], dc[2]; LP lpA[2], lpB[2], lpC[2]; Biquad eq1, eq2, eq3; float held[3] { -1, -1, -1 };
    void prepare (double r) override { os = r * 8; over.prepare(); held[0] = -1; reset(); }
    void reset() override { over.os.reset(); for (int c = 0; c < 2; ++c) { hpA[c] = dc[c] = {}; lpA[c] = lpB[c] = lpC[c] = {}; } eq1.reset(); eq2.reset(); eq3.reset(); }
    void process (float* const* io, int n, const float* p, const Clock&) override
    {
        const float a = p[peGain], t = p[peTone], lvl = dB (p[peLevel]), dcC = pole (15, os);
        switch ((int) p[peType])
        {
            case 0:     // mid-hump overdrive: lows stay clean, mids clip softly
            {
                const float g = dB (12 + 32 * a), h = pole (720, os), l = pole (700.0 * std::pow (9.0, t), os), l2 = pole (6500, os), m = lvl * 0.6f;
                over.run (io, n, [&] (float x, int c) { const float y = std::tanh (g * hpA[c] (x, h) + 0.1f) - 0.0997f; return lpB[c] (lpA[c] (0.7f * x + y, l), l2) * m * 1.3f; });
                break;
            }
            case 1:     // hard clipper, more gain = darker input, single tone filter
            {
                const float g = dB (18 + 46 * a), h = pole (60 + 250 * a, os), li = pole (9000 - 5500 * a, os), l = pole (600.0 * std::pow (20.0, t), os), m = lvl * 0.55f;
                over.run (io, n, [&] (float x, int c) { const float v = lpA[c] (hpA[c] (x, h), li) * g; return dc[c] (lpB[c] (hard (v * 0.5f + 0.5f * std::tanh (v)), l), dcC) * m; });
                break;
            }
            case 2:     // starved fuzz: lopsided, sputters on quiet tails, scooped tone
            {
                const float g = dB (24 + 42 * a), h = pole (40, os), lo = pole (450, os), hi = pole (1100, os), top = pole (7000, os), m = lvl * 0.7f, dead = 0.25f * a;
                over.run (io, n, [&] (float x, int c)
                {
                    float v = hpA[c] (x, h) * g;
                    v = v > dead ? v - dead : v < -dead * 0.3f ? v + dead * 0.3f : 0.0f;
                    v = v > 0 ? std::tanh (v * 1.4f) : 0.65f * std::tanh (v * 3.0f);
                    v = dc[c] (v, dcC);
                    const float low = lpA[c] (v, lo), high = v - lpB[c] (v, hi);
                    return lpC[c] (low * (1.3f - t) * 1.2f + high * (0.3f + t) * 1.2f, top) * m;
                });
                break;
            }
            default:    // chainsaw: flat-out clipping into huge low and high-mid boosts
            {
                if (held[0] != t || held[1] != (float) os) { held[0] = t; held[1] = (float) os; eq1.peak (105, 0.7, 15, os); eq2.peak (980, 1.4, 3 + 9 * t, os); eq3.peak (1400, 1.4, 3 + 9 * t, os); }
                const float g = dB (26 + 40 * a), h = pole (70, os), l = pole (5200, os), li = pole (4500, os), m = lvl * 0.16f;
                over.run (io, n, [&] (float x, int c)
                {
                    float v = std::tanh (lpC[c] (hpA[c] (x, h), li) * g * 0.3f);
                    v = hard (v * 3.0f);
                    v = eq3 (eq2 (eq1 (v, c), c), c);
                    return lpB[c] (lpA[c] (v, l), l) * m;
                });
            }
        }
    }
};

//==============================================================================
struct Drive : Unit
{
    double sr = 48000, os = 384000; Over over { 3 }; Biquad lowA, lowB, highA, highB; float split = -1; LP tone[2], tone2[2]; HP dc[2]; float held[2] {}, count[2] {};
    void prepare (double r) override { sr = r; os = r * 8; over.prepare(); split = -1; reset(); }
    void reset() override { over.os.reset(); for (auto* b : { &lowA, &lowB, &highA, &highB }) b->reset(); for (int c = 0; c < 2; ++c) { tone[c] = tone2[c] = {}; dc[c] = {}; held[c] = count[c] = 0; } }
    static Biquad copyCoefs (Biquad from, const Biquad& to) { for (int c = 0; c < 2; ++c) { from.z1[c] = to.z1[c]; from.z2[c] = to.z2[c]; } return from; }
    void process (float* const* io, int n, const float* p, const Clock&) override
    {
        const int type = (int) p[drType];
        const float a = p[drGain], g = dB (42 * a), l = pole (700.0 * std::pow (28.0, p[drTone]), os),
                    dcC = pole (12, os), mix = p[drMix], lvl = dB (p[drLevel]), fit = 1.0f / std::pow (g, 0.35f);
        const float bits = std::pow (2.0f, 12.0f - 9.5f * a), hold = 8.0f * (1.0f + 30.0f * a * a);

        // Fourth-order crossover: the lows go around the distortion untouched.
        const bool cross = p[drLow] > 20.5f;
        float bass[2][chunk] {};
        if (cross)
        {
            if (split != p[drLow])
            {
                split = p[drLow];
                lowA.lowpass (split, 0.7071, sr); lowB = copyCoefs (lowA, lowB); highA.highpass (split, 0.7071, sr); highB = copyCoefs (highA, highB);
            }
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) { bass[c][i] = lowB (lowA (io[c][i], c), c); io[c][i] = highB (highA (io[c][i], c), c); }
        }
        over.run (io, n, [&] (float in, int c)
        {
            float y = 0;
            switch (type)
            {
                case 0:  y = (std::tanh (in * g + 0.25f) - 0.2449f) * fit * 1.1f; break;
                case 1:  y = hard (in * g) * fit; break;
                case 2:  y = std::sin (in * (1.0f + 14.0f * a * a) * 1.5f) * 0.7f; break;
                case 3:
                    if ((count[c] += 1.0f) >= hold) { count[c] -= hold; held[c] = std::round (in * bits) / bits; }
                    y = held[c]; break;
                default:
                {
                    const float r = std::tanh (in * g), f = std::abs (r) * 1.6f - 0.5f;     // rectified, then folded
                    y = 0.55f * std::sin (3.0f * a * f * pi) * std::abs (r) + 0.5f * hard (r * 2.0f); y *= 0.6f;
                }
            }
            y = tone2[c] (tone[c] (dc[c] (y, dcC), l), l);
            return (y * mix + in * (1.0f - mix)) * lvl;
        });
        if (cross) for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) io[c][i] += bass[c][i] * lvl;
    }
};

//==============================================================================
struct Amp : Unit
{
    double sr = 48000, os = 192000; Over over { 2 }; HP h1[2], h2[2], dc[2]; LP l1[2], l2[2]; Biquad bass, mid, treb, cab[6];
    float held[4] { 99, 99, 99, -1 };
    void prepare (double r) override { sr = r; os = r * 4; over.prepare(); held[0] = 99; held[3] = -1; reset(); }
    void reset() override { over.os.reset(); for (int c = 0; c < 2; ++c) { h1[c] = h2[c] = dc[c] = {}; l1[c] = l2[c] = {}; } for (auto* b : { &bass, &mid, &treb }) b->reset(); for (auto& b : cab) b.reset(); }
    void process (float* const* io, int n, const float* p, const Clock&) override
    {
        if (held[0] != p[amBass] || held[1] != p[amMid] || held[2] != p[amTreb])
        {
            held[0] = p[amBass]; held[1] = p[amMid]; held[2] = p[amTreb];
            bass.shelf (false, 130, held[0], os); mid.peak (650, 0.7, held[1], os); treb.shelf (true, 2600, held[2], os);
        }
        const int type = (int) p[amType];
        const float a = p[amGain];
        const float g1 = dB (type == 0 ? 0 + 14 * a : type == 1 ? 8 + 26 * a : 16 + 30 * a), g2 = type == 2 ? 6.0f : type == 1 ? 2.5f : 1.0f;
        const float tight = pole (type == 2 ? 90 : 50, os), inter = pole (type == 2 ? 70 : 35, os), top = pole (type == 2 ? 4200 : 8000, os), top2 = pole (type == 2 ? 3200 : 7000, os), dcC = pole (15, os);
        const float lvl = dB (p[amLevel]) * (type == 0 ? 0.8f : 0.24f);
        over.run (io, n, [&] (float x, int c)
        {
            float v = std::tanh (h1[c] (x, tight) * g1 + 0.2f) - 0.1974f;
            v = l1[c] (h2[c] (v, inter), top) * g2;
            if (type > 0) { v = v > 0 ? std::tanh (v) : 0.8f * std::tanh (v * 1.25f); v = l2[c] (v, top2); }
            if (type == 2) v = std::tanh (v * 2.5f);
            v = treb (mid (bass (v, c), c), c);
            return dc[c] (1.4f * std::tanh (v * 0.72f), dcC) * lvl;
        });

        const int k = (int) p[amCab];
        if ((float) k != held[3])
        {
            held[3] = (float) k;
            struct C { double hp, thump, tg, box, bg, bite, eg, lp; };
            constexpr C sets[] { { 90, 140, 4, 420, -3, 2600, 3.5, 5300 }, { 70, 115, 6, 450, -3, 2500, 3, 4600 }, { 60, 105, 7, 500, -3, 1800, 2, 3400 } };
            if (k > 0)
            {
                const auto& s = sets[k - 1];
                cab[0].highpass (s.hp, 0.8, sr); cab[1].peak (s.thump, 1.1, s.tg, sr); cab[2].peak (s.box, 0.9, s.bg, sr);
                cab[3].peak (s.bite, 1.3, s.eg, sr); cab[4].lowpass (s.lp, 0.9, sr); cab[5].lowpass (s.lp * 1.25, 0.6, sr);
            }
        }
        if (k > 0)
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) { float v = io[c][i]; for (auto& b : cab) v = b (v, c); io[c][i] = v; }
    }
};

//==============================================================================
struct Mod : Unit
{
    double sr = 48000; DelayLine d[2]; double ph = 0; float fb[2] {}, ap[2][6] {}; HP low[2];
    void prepare (double r) override { sr = r; for (auto& x : d) x.size ((int) (0.04 * r)); reset(); }
    void reset() override { for (int c = 0; c < 2; ++c) { d[c].clear(); fb[c] = 0; low[c] = {}; for (auto& v : ap[c]) v = 0; } ph = 0; }
    void process (float* const* io, int n, const float* p, const Clock&) override
    {
        const int type = (int) p[moType]; const float depth = p[moDepth], feed = p[moFeed], mix = p[moMix], ms = (float) sr * 0.001f, hc = pole (120, sr);
        for (int i = 0; i < n; ++i)
        {
            ph += p[moRate] / sr; if (ph >= 1) ph -= 1;
            for (int c = 0; c < 2; ++c)
            {
                const float x = io[c][i], q = (float) ph + (type == 0 ? 0.5f : 0.25f) * (float) c, lfo = std::sin (twoPi * q);
                float wet;
                if (type == 0)
                {   // two voices per side; lows stay in the middle
                    d[c].push (x);
                    const float l2 = std::sin (twoPi * (q * 1.0f + 0.33f));
                    wet = low[c] (0.7f * (d[c].read ((7.0f + 3.5f * depth * lfo) * ms) + d[c].read ((11.0f + 4.0f * depth * l2) * ms)), hc);
                    io[c][i] = x * (1.0f - 0.4f * mix) + wet * mix;
                    continue;
                }
                if (type == 1)
                {
                    wet = d[c].read ((0.6f + 4.5f * depth * (0.5f + 0.5f * lfo)) * ms);
                    d[c].push (std::tanh (x + wet * feed));
                }
                else
                {
                    const float f = 300.0f * std::pow (2.0f, 1.0f + 3.2f * depth * lfo * 0.5f + 0.5f), t = std::tan (pi * juce::jmin (0.4f, f / (float) sr)), a = (t - 1) / (t + 1);
                    float v = x + fb[c] * feed * 0.9f;
                    for (auto& z : ap[c]) { const float y = a * v + z; z = v - a * y; v = y; }
                    fb[c] = std::tanh (v); wet = v;
                }
                io[c][i] = x * (1.0f - 0.5f * mix) + wet * 0.5f * mix;
            }
        }
    }
};

//==============================================================================
struct Delay : Unit
{
    double sr = 48000, ph = 0; DelayLine d[2]; float len = 0; LP tone[2]; HP low[2];
    void prepare (double r) override { sr = r; for (auto& x : d) x.size ((int) (4.2 * r)); reset(); }
    void reset() override { for (int c = 0; c < 2; ++c) { d[c].clear(); tone[c] = {}; low[c] = {}; } len = 0; ph = 0; }
    void process (float* const* io, int n, const float* p, const Clock& ck) override
    {
        constexpr double beats[] { 2, 1.5, 1, 0.75, 0.5, 1.0 / 3, 0.25 };
        const float want = (float) juce::jmin (4.0 * sr, beats[(int) p[deTime]] * 60.0 / ck.bpm * sr);
        if (len == 0) len = want;
        const float glide = pole (1.5, sr), tc = pole (p[deTone], sr), hc = pole (110, sr), feed = p[deFeed] * 0.98f, mix = p[deMix];
        const bool ping = p[deMode] > 0.5f;
        for (int i = 0; i < n; ++i)
        {
            len += glide * (want - len);
            if (std::abs (want - len) < 0.01f) len = want;
            ph += 0.7 / sr; if (ph >= 1) ph -= 1;
            const float wow = p[deWow] * 0.0012f * (float) sr * (1.0f + std::sin (twoPi * (float) ph));
            const float l = low[0] (tone[0] (d[0].read (len + wow), tc), hc), r = low[1] (tone[1] (d[1].read (len + wow), tc), hc);
            const float x = io[0][i], y = io[1][i];
            if (ping) { d[0].push (std::tanh (0.5f * (x + y) + r * feed)); d[1].push (std::tanh (l * juce::jmax (0.5f, feed))); }
            else      { d[0].push (std::tanh (x + l * feed));              d[1].push (std::tanh (y + r * feed)); }
            io[0][i] = x + l * mix * 1.4f; io[1][i] = y + r * mix * 1.4f;
        }
    }
};

//==============================================================================
// 16 modulated delay lines with a lossless mixing matrix, fed through diffusers.
struct Reverb : Unit
{
    static constexpr int N = 16;
    double sr = 48000; DelayLine line[N], pre[2], diff[2][4], pitch[2]; LP damp[N], cut[2]; HP low[2], low2[2];
    float ph[N] {}, size = 0, env = 0, gate = 0, grain = 0; int hold = 0, lastType = -1;
    void prepare (double r) override
    {
        sr = r;
        for (auto& l : line) l.size ((int) (0.42 * r));
        for (int c = 0; c < 2; ++c) { pre[c].size ((int) (0.21 * r)); pitch[c].size ((int) (0.12 * r)); for (auto& x : diff[c]) x.size ((int) (0.03 * r)); }
        reset();
    }
    void reset() override
    {
        for (int i = 0; i < N; ++i) { line[i].clear(); damp[i] = {}; ph[i] = (float) i / N; }
        for (int c = 0; c < 2; ++c) { pre[c].clear(); pitch[c].clear(); for (auto& x : diff[c]) x.clear(); cut[c] = {}; low[c] = low2[c] = {}; }
        size = 0; env = gate = grain = 0; hold = 0;
    }
    float octave (int c, float x, float win)
    {
        pitch[c].push (x);
        float out = 0;
        for (int k = 0; k < 2; ++k) { float f = grain + 0.5f * (float) k; f -= std::floor (f); out += pitch[c].read (2.0f + (1.0f - f) * win) * (0.5f - 0.5f * std::cos (twoPi * f)); }
        return out;
    }
    void process (float* const* io, int n, const float* p, const Clock&) override
    {
        static constexpr float ms[N] { 31.3f, 34.7f, 37.9f, 41.9f, 45.1f, 48.7f, 52.9f, 57.1f, 61.7f, 66.1f, 70.9f, 76.3f, 81.7f, 87.1f, 92.9f, 99.1f };
        static constexpr float dms[2][4] { { 4.77f, 7.13f, 11.3f, 17.9f }, { 5.09f, 6.79f, 12.1f, 16.7f } };
        const int type = (int) p[reType]; const bool gated = type == 4;
        const float scale = (type == 0 ? 0.35f : type == 1 ? 1.0f : type == 4 ? 0.55f : 1.75f) * p[reSize];
        const float want = scale * (float) sr * 0.001f;
        if (size == 0 || type != lastType) size = want;
        lastType = type;
        const float decay = gated ? 3.0f : p[reDecay];
        float g[N];
        for (int i = 0; i < N; ++i) g[i] = std::pow (10.0f, -3.0f * ms[i] * scale * 0.001f / decay);
        const float dc = pole (p[reHigh] * 1.5, sr), cc = pole (p[reHigh], sr), lc = pole (p[reLow], sr);
        const float move = p[reMove] * (type >= 2 && ! gated ? 14.0f : 7.0f) * (float) (sr / 48000.0), mix = p[reMix], preLen = juce::jmax (1.0f, p[rePre] * 0.001f * (float) sr);
        // steadier loudness between short and long tails
        const float gain = 0.85f / std::sqrt (juce::jmax (0.25f, decay / (scale + 0.25f)));
        const float glide = pole (2, sr), win = 0.08f * (float) sr;
        for (int i = 0; i < n; ++i)
        {
            size += glide * (want - size);
            const float xl = io[0][i], xr = io[1][i];
            pre[0].push (xl); pre[1].push (xr);
            float in[2] { pre[0].read (preLen), pre[1].read (preLen) };
            if (type == 3)
            {
                grain += 1.0f / win; if (grain >= 1) grain -= 1;
                for (int c = 0; c < 2; ++c) in[c] = 0.65f * in[c] + 0.75f * octave (c, in[c], win);
            }
            if (gated)
            {
                const float a = juce::jmax (std::abs (in[0]), std::abs (in[1]));
                env = a > env ? a : env * (1.0f - 60.0f / (float) sr);
                if (a > 0.03f && a >= env * 0.7f) hold = (int) (juce::jlimit (0.08f, 0.6f, p[reDecay] * 0.12f) * (float) sr);
                else if (hold > 0) --hold;
                const float t = hold > 0 ? 1.0f : 0.0f;
                gate += (t > gate ? 0.02f : 0.0015f * 48000.0f / (float) sr) * (t - gate);
            }
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < 4; ++k)
                {
                    const float z = diff[c][k].read (dms[c][k] * (float) sr * 0.001f), v = in[c] - 0.62f * z;
                    diff[c][k].push (v); in[c] = z + 0.62f * v;
                }
            float v[N], out[2] {};
            for (int k = 0; k < N; ++k)
            {
                ph[k] += (0.21f + 0.043f * (float) k) / (float) sr; if (ph[k] >= 1) ph[k] -= 1;
                const float t = ph[k] < 0.5f ? 4 * ph[k] - 1 : 3 - 4 * ph[k], s = t * (1.5f - 0.5f * t * t);      // smooth and cheap
                v[k] = damp[k] (line[k].read (ms[k] * size + move * (1 + s)), dc) * g[k];
                out[k & 1] += (k & 2) ? -v[k] : v[k];
            }
            for (int h = 1; h < N; h <<= 1)
                for (int a = 0; a < N; a += h << 1)
                    for (int b = a; b < a + h; ++b) { const float q = v[b], w = v[b + h]; v[b] = q + w; v[b + h] = q - w; }
            for (int k = 0; k < N; ++k) line[k].push (v[k] * 0.25f + in[k & 1] * ((k & 4) ? -0.5f : 0.5f));
            for (int c = 0; c < 2; ++c)
            {
                float w = low2[c] (low[c] (cut[c] (out[c], cc), lc), lc) * gain;
                if (gated) w *= gate * 1.6f;
                io[c][i] = (c == 0 ? xl : xr) * (1.0f - 0.6f * mix * mix * mix) + w * mix;
            }
        }
    }
};

//==============================================================================
struct Pump : Unit
{
    double sr = 48000; float g = 1;
    void prepare (double r) override { sr = r; g = 1; }
    void reset() override { g = 1; }
    void process (float* const* io, int n, const float* p, const Clock& ck) override
    {
        constexpr double beats[] { 2, 1, 0.5, 0.25 };
        const double b = beats[(int) p[puRate]], inc = ck.bpm / (60.0 * sr);
        const float c = pole (120, sr);
        for (int i = 0; i < n; ++i)
        {
            double f = (ck.ppq + i * inc) / b; f -= std::floor (f);
            const float x = juce::jmin (1.0f, (float) f / p[puLen]);
            g += c * (1.0f - p[puAmt] * std::pow (1.0f - x, p[puCurve]) - g);
            io[0][i] *= g; io[1][i] *= g;
        }
    }
};

std::unique_ptr<Unit> makeUnit (int m)
{
    switch (m)
    {
        case mGate:   return std::make_unique<Gate>();
        case mAcid:   return std::make_unique<Acid>();
        case mPedal:  return std::make_unique<Pedal>();
        case mDrive:  return std::make_unique<Drive>();
        case mAmp:    return std::make_unique<Amp>();
        case mMod:    return std::make_unique<Mod>();
        case mDelay:  return std::make_unique<Delay>();
        case mReverb: return std::make_unique<Reverb>();
        default:      return std::make_unique<Pump>();
    }
}

//==============================================================================
Board::Board() { for (int i = 0; i < numModules; ++i) { units[(size_t) i] = makeUnit (i); current[(size_t) i] = i; } }

void Board::prepare (double sr)
{
    rate = sr;
    for (auto& u : units) u->prepare (sr);
    smooth = 1.0f - std::exp (-(float) chunk / (0.015f * (float) sr));
    blendStep = 1.0f / (0.012f * (float) sr);
    release = 1.0f - std::exp (-1.0f / (0.08f * (float) sr));
    reset();
}

void Board::reset()
{
    for (auto& u : units) u->reset();
    running.fill (false); blend.fill (0.0f);
    fresh = true; duck = limiter = 1.0f;
}

void Board::process (float* const* io, int total, const float* targets, const bool* on, const std::array<int, numModules>& order, Clock ck)
{
    if (fresh)
    {
        std::copy_n (targets, numParams, value.begin());
        current = order;
        for (size_t m = 0; m < numModules; ++m) { running[m] = on[m]; blend[m] = on[m] ? 1.0f : 0.0f; }
        fresh = false;
    }
    for (int at = 0; at < total; at += chunk)
    {
        const int n = juce::jmin (chunk, total - at);
        float* ch[2] { io[0] + at, io[1] + at };
        for (int i = 0; i < numParams; ++i)
        {
            auto& v = value[(size_t) i];
            v = isChoice (i) ? std::round (targets[i]) : std::abs (targets[i] - v) < 1.0e-5f * (1.0f + std::abs (v)) ? targets[i] : v + smooth * (targets[i] - v);
        }
        const float in = dB (value[inGain]);
        if (in != 1.0f) for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) ch[c][i] *= in;

        // A new order is swapped in at the bottom of a short fade.
        const bool swap = current != order;
        if (swap && duck <= 0.0f) { current = order; for (auto& u : units) u->reset(); }

        for (int m : current)
        {
            const auto k = (size_t) m;
            if (! on[k] && ! running[k]) continue;
            if (on[k] && ! running[k]) { units[k]->reset(); running[k] = true; blend[k] = 0; }
            if (on[k] && blend[k] >= 1.0f) { units[k]->process (ch, n, value.data(), ck); continue; }
            float dry[2][chunk];
            for (int c = 0; c < 2; ++c) std::copy_n (ch[c], n, dry[c]);
            units[k]->process (ch, n, value.data(), ck);
            for (int i = 0; i < n; ++i)
            {
                blend[k] = juce::jlimit (0.0f, 1.0f, blend[k] + (on[k] ? blendStep : -blendStep));
                for (int c = 0; c < 2; ++c) ch[c][i] = dry[c][i] + blend[k] * (ch[c][i] - dry[c][i]);
            }
            if (! on[k] && blend[k] <= 0.0f) running[k] = false;
        }

        const float out = dB (value[outGain]), w = value[width];
        for (int i = 0; i < n; ++i)
        {
            duck = juce::jlimit (0.0f, 1.0f, duck + (current != order ? -blendStep : blendStep));
            float l = ch[0][i], r = ch[1][i];
            if (w != 1.0f) { const float m = 0.5f * (l + r), s = 0.5f * (l - r) * w; l = m + s; r = m - s; }
            l *= out * duck; r *= out * duck;
            if (! std::isfinite (l + r)) { l = r = 0; fresh = true; }
            const float peak = juce::jmax (std::abs (l), std::abs (r)), need = peak > 0.97f ? 0.97f / peak : 1.0f;
            limiter = need < limiter ? need : juce::jmin (need, limiter + release * (1.0f - limiter) + 1.0e-7f);
            ch[0][i] = l * limiter; ch[1][i] = r * limiter;
        }
        if (fresh) { reset(); std::copy_n (targets, numParams, value.begin()); return; }     // a unit blew up: start clean
        ck.ppq += n * ck.bpm / (60.0 * rate);
    }
}
}
