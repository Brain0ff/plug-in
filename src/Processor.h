#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Engine.h"

class MazokProcessor : public juce::AudioProcessor,
                       private juce::Thread,
                       private juce::Timer,
                       private juce::AudioProcessorValueTreeState::Listener
{
public:
    enum RecState { idle, armed, recording, captured };

    MazokProcessor();
    ~MazokProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                         { return true; }
    const juce::String getName() const override             { return "Mazok"; }
    bool acceptsMidi() const override                       { return false; }
    bool producesMidi() const override                      { return false; }
    double getTailLengthSeconds() const override            { return mazok::tailSeconds; }
    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override                   {}
    const juce::String getProgramName (int) override        { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Recording and files (message thread)
    void arm();
    void stopRecording();
    int  getRecState() const                                { return recState.load(); }
    double getRecordedSeconds() const;
    bool loadFile (const juce::File&);
    void setSource (std::shared_ptr<const mazok::Source>);
    std::shared_ptr<const mazok::Source> getSource() const;
    juce::File exportStem (int which) const;                // -1 = whole mix, else an Fx
    static juce::File exportFolder();

    // Painting (message thread)
    mazok::Envelopes getEnvelopes() const;
    void paint (int fx, double from, double to, float valueFrom, float valueTo);
    void clearFx (int fx);
    void beginEdit();
    void undo();
    bool canUndo() const                                    { return ! history.empty(); }

    // Playback
    std::atomic<bool> dryOnly { false }, previewing { false };
    std::atomic<double> playheadSeconds { -1.0 };
    void startPreview (double seconds);
    bool isRendering() const                                { return dirty.load() || busy.load(); }

    std::atomic<int> sourceVersion { 0 };
    juce::AudioProcessorValueTreeState params;

private:
    void run() override;
    void timerCallback() override;
    void parameterChanged (const juce::String&, float) override { markDirty(); }
    void markDirty()                                        { dirty = true; notify(); }
    void finishRecording();
    mazok::Params currentParams() const;

    struct Playable { mazok::Rendered r; juce::AudioBuffer<float> dry; };
    std::shared_ptr<const Playable> playable;
    mutable juce::SpinLock playLock;

    mutable juce::CriticalSection dataLock;                 // source, envelopes
    std::shared_ptr<const mazok::Source> source;
    juce::MemoryBlock sourceFlac;
    mazok::Envelopes envelopes;
    std::vector<mazok::Envelopes> history;

    std::atomic<bool> dirty { false }, busy { false };
    std::atomic<double> hostRate { 48000.0 }, hostBpm { 120.0 }, hostBar { 4.0 };

    juce::AudioBuffer<float> capture;
    std::atomic<int> recState { idle }, captureLength { 0 };
    double capRate = 48000.0, capBpm = 120.0, capPpq = 0.0, capBar = 4.0, lastPpq = 0.0;

    int readPos = -1;
    std::atomic<int> previewStart { 0 };
    std::atomic<bool> previewRestart { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MazokProcessor)
};
