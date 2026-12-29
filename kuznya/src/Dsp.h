#pragma once
#include <juce_dsp/juce_dsp.h>
#include <memory>
#include <vector>
#include "Spec.h"

namespace kuznya
{
constexpr int chunk = 32;

struct Clock { double ppq = 0, bpm = 120; };

struct Unit
{
    virtual ~Unit() = default;
    virtual void prepare (double sr) = 0;
    virtual void reset() = 0;
    // n <= chunk; p holds all parameters, already smoothed
    virtual void process (float* const* io, int n, const float* p, const Clock&) = 0;
};

std::unique_ptr<Unit> makeUnit (int module);

// The whole board: nine units in any order, then the output stage.
class Board
{
public:
    Board();
    void prepare (double sr);
    void reset();
    void process (float* const* io, int n, const float* targets, const bool* on,
                  const std::array<int, numModules>& order, Clock clock);
private:
    std::array<std::unique_ptr<Unit>, numModules> units;
    std::array<float, numModules> blend {};
    std::array<bool, numModules> running {};
    std::array<int, numModules> current {};
    std::array<float, numParams> value {};
    bool fresh = true;
    double rate = 48000;
    float smooth = 0.1f, blendStep = 0.002f, duck = 1.0f, limiter = 1.0f, release = 0.0f;
};
}
