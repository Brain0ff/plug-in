#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Dsp.h"

class KuznyaProcessor : public juce::AudioProcessor
{
public:
    using Order = std::array<int, kuznya::numModules>;

    KuznyaProcessor();
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override                                   { board.reset(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                         { return true; }
    const juce::String getName() const override             { return "Kuznya"; }
    bool acceptsMidi() const override                       { return false; }
    bool producesMidi() const override                      { return false; }
    double getTailLengthSeconds() const override            { return 20.0; }
    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override                   {}
    const juce::String getProgramName (int) override        { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    Order getOrder() const;
    void setOrder (const Order&);
    void moveModule (int module, int toSlot);
    void loadPreset (int);

    juce::AudioProcessorValueTreeState state;
    std::atomic<float> inPeak { 0 }, outPeak { 0 };
    std::atomic<int> preset { 0 };

private:
    static Order defaultOrder();
    kuznya::Board board;
    std::array<std::atomic<float>*, kuznya::numParams> values {};
    std::array<std::atomic<float>*, kuznya::numModules> switches {};
    std::atomic<juce::uint64> packedOrder { 0 };            // four bits per slot
    juce::AudioBuffer<float> work;
    double freePpq = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KuznyaProcessor)
};
