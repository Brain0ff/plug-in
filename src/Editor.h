#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Processor.h"

struct Look : juce::LookAndFeel_V4
{
    Look();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
};

class Canvas : public juce::Component
{
public:
    explicit Canvas (MazokProcessor& p) : proc (p) { setOpaque (true); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent& e) override { hover = e.position; repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { hover = { -1, -1 }; repaint(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void sourceChanged();

    int fx = 0;
    double snapBeats = 0.0;     // 0 = free hand
    bool eraser = false;
    double cursor = 0.0;        // seconds, where the preview starts

private:
    double timeAt (float x) const;
    float xAt (double t) const;
    float valueAt (float y) const;
    void stroke (juce::Point<float> from, juce::Point<float> to, bool erase);
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().withTrimmedTop (22.0f); }

    MazokProcessor& proc;
    std::vector<float> peaks;   // one per 1/envRate s
    double viewStart = 0.0, viewLength = 10.0;
    juce::Point<float> last, hover { -1, -1 };
    bool painting = false;
};

class DragChip : public juce::Component
{
public:
    std::function<juce::File()> makeFile;
    juce::String text;
    juce::Colour colour;
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { started = false; }
private:
    bool started = false;
};

class MazokEditor : public juce::AudioProcessorEditor,
                    public juce::FileDragAndDropTarget,
                    public juce::DragAndDropContainer,
                    private juce::Timer
{
public:
    explicit MazokEditor (MazokProcessor&);
    ~MazokEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray&, int, int) override;
    void selectFx (int);

private:
    void timerCallback() override;
    void togglePlay();
    juce::File exportOrWarn (int which);

    MazokProcessor& proc;
    Look look;
    Canvas canvas;
    juce::TextButton rec, play, dry, erase, undo, clear, folder;
    juce::ComboBox snap;
    juce::Label status;
    std::array<juce::TextButton, mazok::numFx> fxButtons;
    DragChip dragLayer, dragMix;

    struct Knob
    {
        int fx;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> link;
    };
    std::vector<Knob> knobs;
    int seenVersion = -1, messageTicks = 0;
};
