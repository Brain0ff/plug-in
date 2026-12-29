#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <functional>
#include <vector>

namespace mazok
{
enum Fx { fxReverse = 0, fxDistortion, fxFormant, fxStutter, fxDelay, numFx };
inline bool isSend (int fx) { return fx == fxReverse || fx == fxDelay; }

constexpr double envRate = 200.0;       // paint points per second
constexpr double maxSeconds = 180.0;
constexpr double tailSeconds = 6.0;

using Envelope = std::vector<float>;    // 0..1, one value per 1/envRate s
using Envelopes = std::array<Envelope, numFx>;

struct Params
{
    float revLength = 1.5f, revBright = 0.6f, revLevel = 0.7f;
    float distDrive = 0.5f, distTone = 0.7f, distLevel = 0.8f;
    float formShift = -5.0f, formLevel = 1.0f;
    float stutBeats = 0.25f, stutFade = 0.0f, stutLevel = 1.0f;
    float delBeats = 0.75f, delFeedback = 0.45f, delLevel = 0.6f;
    bool operator== (const Params&) const = default;
};

struct Source
{
    juce::AudioBuffer<float> audio;     // stereo
    double sampleRate = 48000.0, bpm = 120.0;
    double startPpq = 0.0;              // position in the project, quarter notes
    double barQuarters = 4.0;
    double seconds() const { return audio.getNumSamples() / sampleRate; }
};

struct Rendered
{
    juce::AudioBuffer<float> main;                      // vocal with the insert effects
    std::array<juce::AudioBuffer<float>, numFx> layers; // each effect on its own
    juce::AudioBuffer<float> mix;                       // main + sends
    double sampleRate = 48000.0, bpm = 120.0, startPpq = 0.0;
    int sourceLength = 0;
};

float envAt (const Envelope&, double seconds);

// Returns false if it was cancelled.
bool render (const Source&, const Envelopes&, const Params&, Rendered&,
             const std::function<bool()>& shouldStop = [] { return false; });
}
