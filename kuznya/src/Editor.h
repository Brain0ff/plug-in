#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Processor.h"

struct NeonLook : juce::LookAndFeel_V4
{
    NeonLook();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
};

// The pedal chain: click selects, the lamp switches, dragging reorders.
class Chain : public juce::Component
{
public:
    explicit Chain (KuznyaProcessor& p) : proc (p) {}
    std::function<void (int)> onSelect;
    int selected = 0;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    juce::Rectangle<float> tile (int slot) const;
    int slotAt (float x) const;
    void drawTile (juce::Graphics&, juce::Rectangle<float>, int module, bool lifted);
    KuznyaProcessor& proc;
    int held = -1; float dragX = 0; bool dragging = false;
};

class KuznyaEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit KuznyaEditor (KuznyaProcessor&);
    ~KuznyaEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void select (int module);
private:
    void timerCallback() override;
    void step (int);
    KuznyaProcessor& proc;
    NeonLook look;
    Chain chain;
    juce::ComboBox presetBox;
    juce::TextButton prev, next;
    using APVTS = juce::AudioProcessorValueTreeState;
    struct Control
    {
        int param;
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::Slider> knob;
        std::unique_ptr<juce::ComboBox> box;
        std::unique_ptr<APVTS::SliderAttachment> knobLink;
        std::unique_ptr<APVTS::ComboBoxAttachment> boxLink;
        juce::Component* main() const { return knob ? (juce::Component*) knob.get() : box.get(); }
    };
    std::vector<Control> controls;
    juce::Rectangle<int> panelArea, meterArea;
    float inLevel = 0, outLevel = 0;
    juce::uint64 seen = 0;
};
