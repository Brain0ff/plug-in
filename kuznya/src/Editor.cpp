#include "Editor.h"
#include "Presets.h"
using namespace juce;
using namespace kuznya;

static String T (const char* s) { return String::fromUTF8 (s); }
static const Colour bg (0xff0e0f14), panelCol (0xff181a22), edge (0xff2c303d), textCol (0xffe8eaf0), dimText (0xff9aa2b4);
static Colour colourOf (int m) { return Colour (modules[(size_t) m].colour); }

NeonLook::NeonLook()
{
    setColour (ComboBox::backgroundColourId, panelCol.brighter (0.06f));
    setColour (ComboBox::outlineColourId, edge);
    setColour (ComboBox::textColourId, textCol);
    setColour (ComboBox::arrowColourId, dimText);
    setColour (PopupMenu::backgroundColourId, panelCol);
    setColour (PopupMenu::textColourId, textCol);
    setColour (PopupMenu::highlightedBackgroundColourId, edge);
    setColour (TextButton::buttonColourId, panelCol);
    setColour (TextButton::textColourOffId, textCol);
    setColour (Slider::textBoxTextColourId, textCol);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
}

Label* NeonLook::createSliderTextBox (Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (FontOptions (15.0f));
    l->setColour (Label::outlineColourId, Colours::transparentBlack);
    return l;
}

void NeonLook::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto r = Rectangle<int> (x, y, w, h).toFloat().reduced (6.0f);
    const float rad = jmin (r.getWidth(), r.getHeight()) * 0.5f, a = a0 + pos * (a1 - a0);
    const auto c = r.getCentre();
    const auto col = s.findColour (Slider::rotarySliderFillColourId);
    const auto arc = [&] (float from, float to, Colour k, float t)
    {
        Path p; p.addCentredArc (c.x, c.y, rad, rad, 0, from, to, true);
        g.setColour (k); g.strokePath (p, PathStrokeType (t, PathStrokeType::curved, PathStrokeType::rounded));
    };
    arc (a0, a1, edge, 4.0f);
    const float zero = s.getMinimum() < 0 && s.getMaximum() > 0 ? a0 + (float) s.valueToProportionOfLength (0.0) * (a1 - a0) : a0;
    if (std::abs (a - zero) > 0.01f)
    {
        arc (jmin (zero, a), jmax (zero, a), col.withAlpha (0.22f), 10.0f);
        arc (jmin (zero, a), jmax (zero, a), col, 4.0f);
    }
    g.setColour (panelCol.brighter (0.12f));
    g.fillEllipse (Rectangle<float> (rad * 1.44f, rad * 1.44f).withCentre (c));
    g.setColour (textCol);
    g.drawLine (Line<float> (c.getPointOnCircumference (rad * 0.28f, a), c.getPointOnCircumference (rad * 0.64f, a)), 3.0f);
}

//==============================================================================
Rectangle<float> Chain::tile (int slot) const
{
    const float w = (float) getWidth() / (float) (numModules + 1);
    return { (float) slot * w, 0, w, (float) getHeight() };
}
int Chain::slotAt (float x) const { return jlimit (0, (int) numModules, (int) (x * (float) (numModules + 1) / (float) jmax (1, getWidth()))); }

void Chain::drawTile (Graphics& g, Rectangle<float> t, int m, bool lifted)
{
    const auto r = t.reduced (3.0f);
    const bool master = m == mMaster;
    const bool on = master || proc.state.getRawParameterValue (String ("on_") + modules[(size_t) m].id)->load() > 0.5f;
    const auto col = colourOf (m);
    g.setColour (lifted ? panelCol.brighter (0.15f) : on ? panelCol.interpolatedWith (col, 0.14f) : panelCol);
    g.fillRoundedRectangle (r, 7.0f);
    g.setColour (m == selected ? col : on ? col.withAlpha (0.45f) : edge);
    g.drawRoundedRectangle (r, 7.0f, m == selected ? 2.0f : 1.0f);
    if (! master)
    {
        const auto lamp = Rectangle<float> (12, 12).withCentre ({ r.getCentreX(), r.getY() + 20 });
        if (on) { g.setColour (col.withAlpha (0.25f)); g.fillEllipse (lamp.expanded (5)); }
        g.setColour (on ? col : edge.brighter (0.2f));
        g.fillEllipse (lamp);
    }
    g.setColour (on ? textCol : dimText);
    g.setFont (FontOptions (14.0f));
    g.drawFittedText (T (modules[(size_t) m].name), r.withTrimmedTop (master ? 0.0f : 32.0f).toNearestInt().reduced (3, 0), Justification::centred, 1, 0.75f);
}

void Chain::paint (Graphics& g)
{
    const auto order = proc.getOrder();
    for (int i = 0; i < numModules; ++i)
        if (! (dragging && order[(size_t) i] == held)) drawTile (g, tile (i), order[(size_t) i], false);
    drawTile (g, tile (numModules), mMaster, false);
    if (dragging) drawTile (g, tile (0).withX (jlimit (0.0f, tile (numModules).getX() - tile (0).getWidth(), dragX - tile (0).getWidth() / 2)), held, true);
}

void Chain::mouseDown (const MouseEvent& e)
{
    const int slot = slotAt (e.position.x);
    if (slot == numModules) { held = -1; onSelect (mMaster); return; }
    held = proc.getOrder()[(size_t) slot];
    onSelect (held);
}
void Chain::mouseDrag (const MouseEvent& e)
{
    if (held < 0 || (! dragging && e.getDistanceFromDragStart() < 8)) return;
    dragging = true;
    dragX = e.position.x;
    const auto order = proc.getOrder();
    const int now = (int) (std::find (order.begin(), order.end(), held) - order.begin()), want = jmin ((int) numModules - 1, slotAt (dragX));
    if (now != want) proc.moveModule (held, want);
    repaint();
}
void Chain::mouseUp (const MouseEvent& e)
{
    if (held >= 0 && ! dragging && (e.position.y < 34.0f || e.mods.isRightButtonDown() || e.getNumberOfClicks() == 2))
    {
        auto* p = proc.state.getParameter (String ("on_") + modules[(size_t) held].id);
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f);
        p->endChangeGesture();
    }
    dragging = false; held = -1;
    repaint();
}

//==============================================================================
KuznyaEditor::KuznyaEditor (KuznyaProcessor& p) : AudioProcessorEditor (p), proc (p), chain (p)
{
    setLookAndFeel (&look);
    chain.onSelect = [this] (int m) { select (m); };
    addAndMakeVisible (chain);

    int id = 1;
    for (const auto& q : presets()) presetBox.addItem (T (q.name), id++);
    presetBox.setSelectedItemIndex (proc.preset, dontSendNotification);
    presetBox.onChange = [this] { proc.loadPreset (presetBox.getSelectedItemIndex()); };
    presetBox.setWantsKeyboardFocus (false);
    addAndMakeVisible (presetBox);
    prev.setButtonText ("<"); next.setButtonText (">");
    prev.onClick = [this] { step (-1); }; next.onClick = [this] { step (1); };
    for (auto* b : { &prev, &next }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }

    for (int i = 0; i < numParams; ++i)
    {
        const auto& q = params[(size_t) i];
        Control c;
        c.param = i;
        c.label = std::make_unique<Label> (String(), T (q.name));
        c.label->setJustificationType (Justification::centred);
        c.label->setColour (Label::textColourId, dimText);
        c.label->setFont (FontOptions (15.0f));
        if (isChoice (i))
        {
            c.box = std::make_unique<ComboBox>();
            c.box->addItemList (StringArray::fromTokens (T (q.choices), "|", ""), 1);
            c.box->setWantsKeyboardFocus (false);
            c.boxLink = std::make_unique<APVTS::ComboBoxAttachment> (proc.state, q.id, *c.box);
        }
        else
        {
            c.knob = std::make_unique<Slider> (Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow);
            c.knob->setTextBoxStyle (Slider::TextBoxBelow, false, 90, 20);
            c.knob->setColour (Slider::rotarySliderFillColourId, colourOf (q.module));
            c.knobLink = std::make_unique<APVTS::SliderAttachment> (proc.state, q.id, *c.knob);
            c.knob->setDoubleClickReturnValue (true, q.def);
        }
        addChildComponent (*c.label);
        addChildComponent (c.main());
        controls.push_back (std::move (c));
    }
    setResizable (true, true);
    setResizeLimits (860, 430, 1900, 950);
    setSize (980, 490);
    int first = mReverb;
    for (int m : proc.getOrder()) if (proc.state.getRawParameterValue (String ("on_") + modules[(size_t) m].id)->load() > 0.5f) { first = m; break; }
    select (first);
    startTimerHz (30);
}
KuznyaEditor::~KuznyaEditor() { stopTimer(); setLookAndFeel (nullptr); }

void KuznyaEditor::step (int d)
{
    const int n = (int) presets().size();
    presetBox.setSelectedItemIndex ((presetBox.getSelectedItemIndex() + d + n) % n);
}

void KuznyaEditor::select (int m)
{
    chain.selected = m;
    for (auto& c : controls) { const bool v = params[(size_t) c.param].module == m; c.label->setVisible (v); c.main()->setVisible (v); }
    resized(); repaint();
}

void KuznyaEditor::timerCallback()
{
    inLevel = jmax (proc.inPeak.exchange (0), inLevel * 0.85f);
    outLevel = jmax (proc.outPeak.exchange (0), outLevel * 0.85f);
    repaint (meterArea);
    if (presetBox.getSelectedItemIndex() != proc.preset) presetBox.setSelectedItemIndex (proc.preset, dontSendNotification);
    uint64 now = 0;
    for (int m : proc.getOrder()) now = now * 32 + (uint64) m * 2 + (proc.state.getRawParameterValue (String ("on_") + modules[(size_t) m].id)->load() > 0.5f ? 1u : 0u);
    if (now != seen) { seen = now; chain.repaint(); }
}

void KuznyaEditor::paint (Graphics& g)
{
    g.fillAll (bg);
    g.setColour (textCol);
    g.setFont (FontOptions (26.0f, Font::bold));
    g.drawText (T ("Кузня"), 18, 10, 120, 36, Justification::centredLeft);

    const auto col = colourOf (chain.selected);
    g.setColour (panelCol);
    g.fillRoundedRectangle (panelArea.toFloat(), 9.0f);
    g.setColour (col.withAlpha (0.5f));
    g.drawRoundedRectangle (panelArea.toFloat().reduced (0.5f), 9.0f, 1.0f);
    auto head = panelArea.reduced (18, 10).removeFromTop (28);
    g.setColour (col);
    g.setFont (FontOptions (20.0f, Font::bold));
    const auto& info = modules[(size_t) chain.selected];
    g.drawText (T (info.name), head.removeFromLeft (130), Justification::centredLeft);
    g.setColour (dimText);
    g.setFont (FontOptions (15.0f));
    g.drawText (T (info.hint), head, Justification::centredLeft);

    auto m = meterArea;
    const auto meter = [&] (Rectangle<int> r, const char* name, float level)
    {
        g.setColour (dimText); g.setFont (FontOptions (13.0f));
        g.drawText (T (name), r.removeFromLeft (44), Justification::centredLeft);
        const auto bar = r.toFloat().withSizeKeepingCentre ((float) r.getWidth(), 6.0f);
        g.setColour (edge); g.fillRoundedRectangle (bar, 3.0f);
        const float v = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (level) + 60.0f) / 60.0f);
        g.setColour (level > 0.96f ? Colour (0xffff4d5e) : Colour (0xff4de3d0));
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * v), 3.0f);
    };
    meter (m.removeFromTop (m.getHeight() / 2), "Вхід", inLevel);
    meter (m, "Вихід", outLevel);
}

void KuznyaEditor::resized()
{
    auto r = getLocalBounds().reduced (14, 10);
    auto top = r.removeFromTop (36);
    top.removeFromLeft (120);
    meterArea = top.removeFromRight (210);
    prev.setBounds (top.removeFromLeft (34).reduced (0, 2)); top.removeFromLeft (6);
    presetBox.setBounds (top.removeFromLeft (260).reduced (0, 2)); top.removeFromLeft (6);
    next.setBounds (top.removeFromLeft (34).reduced (0, 2));
    r.removeFromTop (12);
    chain.setBounds (r.removeFromTop (76));
    r.removeFromTop (10);
    panelArea = r;

    std::vector<Control*> shown;
    for (auto& c : controls) if (c.main()->isVisible()) shown.push_back (&c);
    if (shown.empty()) return;
    auto body = r.reduced (14, 10).withTrimmedTop (34);
    const int rows = shown.size() > 6 ? 2 : 1, per = ((int) shown.size() + rows - 1) / rows;
    const int cw = jmin (190, body.getWidth() / per), rh = jmin (190, body.getHeight() / rows);
    for (int i = 0; i < (int) shown.size(); ++i)
    {
        auto cell = Rectangle<int> (body.getX() + (i % per) * cw, body.getY() + (i / per) * rh, cw, rh).reduced (4, 2);
        shown[(size_t) i]->label->setBounds (cell.removeFromTop (22));
        if (shown[(size_t) i]->box) shown[(size_t) i]->box->setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 6, 32));
        else shown[(size_t) i]->knob->setBounds (cell);
    }
}
