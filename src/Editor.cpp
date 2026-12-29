#include "Editor.h"
using namespace juce;

static String T (const char* utf8) { return String::fromUTF8 (utf8); }
static const Colour bg (0xff14161b), panel (0xff1d2027), line (0xff343944), textCol (0xffe8eaf0), dimText (0xff98a0b0);

struct FxInfo { const char* name; uint32 colour; const char* hint; };
static const FxInfo fxInfo[mazok::numFx] {
    { "Реверс-ревер", 0xff5cc8ff, "наростає перед замазаним словом" },
    { "Дисторшн",     0xffff6b4a, "вище мазок = більше бруду" },
    { "Форманта",     0xffb68cff, "вище мазок = сильніший зсув" },
    { "Статтер",      0xffffd24a, "повторює початок замазаного шматка" },
    { "Ділей",        0xff5fe0a0, "луна тільки від замазаного" } };
static Colour fxColour (int fx) { return Colour (fxInfo[fx].colour); }

//==============================================================================
Look::Look()
{
    setColour (TextButton::buttonColourId, panel);
    setColour (TextButton::textColourOffId, textCol);
    setColour (TextButton::textColourOnId, Colours::black);
    setColour (ComboBox::backgroundColourId, panel);
    setColour (ComboBox::outlineColourId, line);
    setColour (ComboBox::textColourId, textCol);
    setColour (PopupMenu::backgroundColourId, panel);
    setColour (PopupMenu::textColourId, textCol);
    setColour (Label::textColourId, dimText);
    setColour (Slider::textBoxTextColourId, textCol);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
}

void Look::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto r = Rectangle<int> (x, y, w, h).toFloat().reduced (5.0f);
    const float radius = jmin (r.getWidth(), r.getHeight()) * 0.5f;
    const auto c = r.getCentre();
    const float a = a0 + pos * (a1 - a0);
    const auto arc = [&] (float from, float to, Colour col)
    {
        Path p;
        p.addCentredArc (c.x, c.y, radius, radius, 0.0f, from, to, true);
        g.setColour (col);
        g.strokePath (p, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
    };
    arc (a0, a1, line);
    const bool bipolar = s.getMinimum() < 0;
    const float mid = 0.5f * (a0 + a1), start = bipolar ? mid : a0;
    arc (jmin (start, a), jmax (start, a), s.findColour (Slider::rotarySliderFillColourId));
    g.setColour (textCol);
    g.drawLine (Line<float> (c.getPointOnCircumference (radius * 0.35f, a), c.getPointOnCircumference (radius * 0.75f, a)), 2.5f);
}

//==============================================================================
double Canvas::timeAt (float x) const { return viewStart + x / jmax (1, getWidth()) * viewLength; }
float Canvas::xAt (double t) const    { return (float) ((t - viewStart) / viewLength * getWidth()); }
float Canvas::valueAt (float y) const
{
    const auto r = area().reduced (0, 8);
    return jlimit (0.0f, 1.0f, (r.getBottom() - y) / r.getHeight());
}

void Canvas::sourceChanged()
{
    peaks.clear();
    cursor = viewStart = 0.0;
    if (auto s = proc.getSource())
    {
        const int n = s->audio.getNumSamples(), count = (int) std::ceil (s->seconds() * mazok::envRate);
        for (int i = 0; i < count; ++i)
        {
            const int a = (int) (i * s->sampleRate / mazok::envRate);
            const int b = jmin (n, (int) ((i + 1) * s->sampleRate / mazok::envRate) + 1);
            peaks.push_back (b > a ? s->audio.getMagnitude (a, b - a) : 0.0f);
        }
        const float top = peaks.empty() ? 1.0f : jmax (1.0e-4f, *std::max_element (peaks.begin(), peaks.end()));
        for (auto& p : peaks) p /= top;
        viewLength = jmax (0.5, s->seconds());
    }
    repaint();
}

void Canvas::paint (Graphics& g)
{
    g.fillAll (Colour (0xff101217));
    const auto r = area();
    const auto src = proc.getSource();
    if (src == nullptr)
    {
        g.setColour (textCol);
        g.setFont (FontOptions (20.0f));
        g.drawFittedText (T ("Кинь сюди файл з вокалом\nабо тисни «Запис» і Play у FL Studio"), getLocalBounds(), Justification::centred, 3);
        return;
    }

    // bars and beats
    const double beat = 60.0 / src->bpm;
    const double pxPerBeat = beat / viewLength * getWidth();
    g.setFont (FontOptions (12.0f));
    float lastLabel = -100.0f;
    for (auto b = (int64) std::ceil (src->startPpq + viewStart / beat); ; ++b)
    {
        const double t = ((double) b - src->startPpq) * beat;
        if (t > viewStart + viewLength) break;
        const double inBar = std::fmod ((double) b, src->barQuarters);
        const bool bar = std::abs (inBar) < 1.0e-6;
        const float x = xAt (t);
        if (bar ? pxPerBeat * src->barQuarters > 6 : pxPerBeat > 12)
        {
            g.setColour (line.withAlpha (bar ? 0.9f : 0.35f));
            g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        }
        if (bar && x - lastLabel > 34.0f)
        {
            g.setColour (dimText);
            g.drawText (String ((int) std::llround ((double) b / src->barQuarters) + 1), (int) x + 4, 0, 40, 22, Justification::centredLeft);
            lastLabel = x;
        }
    }

    // waveform
    const float mid = r.getCentreY(), hh = r.getHeight() * 0.44f;
    g.setColour (Colour (0xff6d7688));
    for (int x = 0; x < getWidth(); ++x)
    {
        const int a = (int) (timeAt ((float) x) * mazok::envRate), b = jmax (a + 1, (int) (timeAt ((float) x + 1.0f) * mazok::envRate));
        float m = 0.0f;
        for (int i = jmax (0, a); i < jmin (b, (int) peaks.size()); ++i) m = jmax (m, peaks[(size_t) i]);
        g.fillRect ((float) x, mid - m * hh, 1.0f, jmax (1.0f, 2.0f * m * hh));
    }

    // paint: the selected effect goes on top
    const auto env = proc.getEnvelopes();
    const auto lane = r.reduced (0, 8);
    for (int k = 0; k < mazok::numFx; ++k)
    {
        const int e = (fx + 1 + k) % mazok::numFx;
        const bool top = e == fx;
        Path p;
        bool open = false;
        const auto close = [&] (float x) { p.lineTo (x, lane.getBottom()); p.closeSubPath(); open = false; };
        for (int x = 0; x <= getWidth(); ++x)
        {
            const float v = mazok::envAt (env[(size_t) e], timeAt ((float) x));
            if (v > 0.004f)
            {
                const float y = lane.getBottom() - v * lane.getHeight();
                if (! open) { p.startNewSubPath ((float) x, lane.getBottom()); open = true; }
                p.lineTo ((float) x, y);
            }
            else if (open) close ((float) x);
        }
        if (open) close ((float) getWidth());
        g.setColour (fxColour (e).withAlpha (top ? 0.42f : 0.16f));
        g.fillPath (p);
        g.setColour (fxColour (e).withAlpha (top ? 1.0f : 0.5f));
        g.strokePath (p, PathStrokeType (top ? 2.0f : 1.0f));
    }

    g.setColour (textCol.withAlpha (0.7f));
    g.fillRect (xAt (cursor) - 0.5f, r.getY(), 1.0f, r.getHeight());
    if (const double t = proc.playheadSeconds.load(); t >= 0)
    {
        g.setColour (Colours::white);
        g.fillRect (xAt (t) - 1.0f, r.getY(), 2.0f, r.getHeight());
    }
    if (hover.x >= 0 && hover.y > r.getY())
    {
        g.setColour (eraser ? textCol : fxColour (fx));
        g.drawEllipse (Rectangle<float> (14, 14).withCentre (hover), 2.0f);
        g.setFont (FontOptions (13.0f));
        g.drawText (eraser ? T ("стерти") : String (roundToInt (valueAt (hover.y) * 100)) + "%",
                    Rectangle<float> (60, 18).withPosition (jmin (hover.x + 12, (float) getWidth() - 62), hover.y - 20), Justification::left);
    }
}

void Canvas::stroke (Point<float> a, Point<float> b, bool wipe)
{
    const auto s = proc.getSource();
    if (s == nullptr) return;
    double t0 = timeAt (a.x), t1 = timeAt (b.x);
    float v0 = wipe ? 0.0f : valueAt (a.y), v1 = wipe ? 0.0f : valueAt (b.y);
    if (snapBeats > 0)
    {
        const double cell = snapBeats * 60.0 / s->bpm, off = std::fmod (s->startPpq, snapBeats) * 60.0 / s->bpm;
        t0 = std::floor ((jmin (timeAt (a.x), timeAt (b.x)) + off) / cell) * cell - off;
        t1 = (std::floor ((jmax (timeAt (a.x), timeAt (b.x)) + off) / cell) + 1.0) * cell - off - 1.0 / mazok::envRate;
        v0 = v1;
    }
    if (t1 < 0 && t0 < 0) return;
    proc.paint (fx, jmax (0.0, t0), jmax (0.0, t1), v0, v1);
    repaint();
}

void Canvas::mouseDown (const MouseEvent& e)
{
    if (proc.getSource() == nullptr) return;
    if (e.position.y < 22.0f)
    {
        cursor = jmax (0.0, timeAt (e.position.x));
        if (proc.previewing) proc.startPreview (cursor);
        repaint();
        return;
    }
    proc.beginEdit();
    painting = true;
    last = e.position;
    stroke (last, last, eraser || e.mods.isRightButtonDown());
}

void Canvas::mouseDrag (const MouseEvent& e)
{
    hover = e.position;
    if (! painting) return;
    stroke (last, e.position, eraser || e.mods.isRightButtonDown());
    last = e.position;
}

void Canvas::mouseUp (const MouseEvent&) { painting = false; }

void Canvas::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    const auto s = proc.getSource();
    if (s == nullptr) return;
    const double full = jmax (0.5, s->seconds());
    if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
        viewStart -= (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * viewLength * 0.5;
    else
    {
        const double t = timeAt (e.position.x);
        const double next = jlimit (0.25, full, viewLength * std::pow (0.4, (double) w.deltaY));
        viewStart = t - (t - viewStart) * next / viewLength;
        viewLength = next;
    }
    viewStart = jlimit (0.0, jmax (0.0, full - viewLength), viewStart);
    repaint();
}

//==============================================================================
void DragChip::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (colour.withAlpha (isMouseOver() ? 0.35f : 0.2f));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (colour);
    g.drawRoundedRectangle (r, 6.0f, 1.5f);
    g.setColour (textCol);
    g.setFont (FontOptions (14.0f));
    g.drawFittedText (text, getLocalBounds().reduced (6), Justification::centred, 2);
}

void DragChip::mouseDrag (const MouseEvent& e)
{
    if (started || e.getDistanceFromDragStart() < 6) return;
    started = true;
    if (const auto f = makeFile(); f.existsAsFile())
        DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
}

//==============================================================================
MazokEditor::MazokEditor (MazokProcessor& p) : AudioProcessorEditor (p), proc (p), canvas (p)
{
    setLookAndFeel (&look);
    setWantsKeyboardFocus (true);

    const auto button = [this] (TextButton& b, const char* text, std::function<void()> f)
    {
        b.setButtonText (T (text));
        b.onClick = std::move (f);
        b.setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    };
    button (rec, "Запис", [this] { proc.getRecState() == MazokProcessor::idle ? proc.arm() : proc.stopRecording(); });
    button (play, "Слухати", [this] { togglePlay(); });
    button (dry, "Без ефектів", [this] { proc.dryOnly = dry.getToggleState(); });
    dry.setClickingTogglesState (true);
    dry.setToggleState (proc.dryOnly, dontSendNotification);
    dry.setColour (TextButton::buttonOnColourId, textCol);
    button (erase, "Гумка", [this] { canvas.eraser = erase.getToggleState(); });
    erase.setClickingTogglesState (true);
    erase.setColour (TextButton::buttonOnColourId, textCol);
    button (undo, "Назад", [this] { proc.undo(); canvas.repaint(); });
    button (clear, "Стерти шар", [this] { proc.clearFx (canvas.fx); canvas.repaint(); });
    button (folder, "Папка з WAV", [] { MazokProcessor::exportFolder().createDirectory(); MazokProcessor::exportFolder().startAsProcess(); });

    snap.addItemList ({ T ("Вільно"), T ("Сітка 1/4"), T ("Сітка 1/8"), T ("Сітка 1/16"), T ("Сітка 1/32") }, 1);
    snap.onChange = [this] { constexpr double b[] { 0, 1, 0.5, 0.25, 0.125 }; canvas.snapBeats = b[jlimit (0, 4, snap.getSelectedItemIndex())]; };
    snap.setSelectedItemIndex (0);
    snap.setWantsKeyboardFocus (false);
    addAndMakeVisible (snap);

    for (int i = 0; i < mazok::numFx; ++i)
    {
        auto& b = fxButtons[(size_t) i];
        button (b, fxInfo[i].name, [this, i] { selectFx (i); });
        b.setColour (TextButton::buttonOnColourId, fxColour (i));
        b.setTooltip (T (fxInfo[i].hint));
    }

    const auto knob = [this] (int fx, const char* id, const char* name)
    {
        Knob k { fx, std::make_unique<Slider> (Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow), std::make_unique<Label>(), nullptr };
        k.slider->setColour (Slider::rotarySliderFillColourId, fxColour (fx));
        k.slider->setTextBoxStyle (Slider::TextBoxBelow, false, 70, 18);
        k.link = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.params, id, *k.slider);
        k.label->setText (T (name), dontSendNotification);
        k.label->setJustificationType (Justification::centred);
        addChildComponent (*k.slider);
        addChildComponent (*k.label);
        knobs.push_back (std::move (k));
    };
    using namespace mazok;
    knob (fxReverse, "revLength", "Довжина, с");  knob (fxReverse, "revBright", "Яскравість");   knob (fxReverse, "revLevel", "Гучність");
    knob (fxDistortion, "distDrive", "Бруд");     knob (fxDistortion, "distTone", "Тон");        knob (fxDistortion, "distLevel", "Гучність");
    knob (fxFormant, "formShift", "Зсув");        knob (fxFormant, "formLevel", "Гучність");
    knob (fxStutter, "stutRate", "Крок");         knob (fxStutter, "stutFade", "Затухання");     knob (fxStutter, "stutLevel", "Гучність");
    knob (fxDelay, "delTime", "Час");             knob (fxDelay, "delFeedback", "Повтори");      knob (fxDelay, "delLevel", "Гучність");

    dragLayer.makeFile = [this] { return exportOrWarn (canvas.fx); };
    dragMix.makeFile = [this] { return exportOrWarn (-1); };
    dragMix.text = T ("Тягни у FL: все разом");
    dragMix.colour = textCol;
    for (auto* c : { &dragLayer, &dragMix }) { c->setRepaintsOnMouseActivity (true); c->setMouseCursor (MouseCursor::DraggingHandCursor); addAndMakeVisible (c); }

    status.setFont (FontOptions (14.0f));
    addAndMakeVisible (status);
    addAndMakeVisible (canvas);
    setResizable (true, true);
    setResizeLimits (820, 460, 2400, 1400);
    setSize (1000, 580);
    selectFx (0);
    timerCallback();
    startTimerHz (30);
}

MazokEditor::~MazokEditor() { stopTimer(); setLookAndFeel (nullptr); }

void MazokEditor::selectFx (int fx)
{
    canvas.fx = fx;
    for (int i = 0; i < mazok::numFx; ++i) fxButtons[(size_t) i].setToggleState (i == fx, dontSendNotification);
    for (auto& k : knobs) { k.slider->setVisible (k.fx == fx); k.label->setVisible (k.fx == fx); }
    dragLayer.text = T ("Тягни у FL: ") + T (fxInfo[fx].name);
    dragLayer.colour = fxColour (fx);
    resized();
    repaint();
}

void MazokEditor::togglePlay()
{
    if (proc.previewing) proc.previewing = false;
    else if (proc.getSource() != nullptr) proc.startPreview (canvas.cursor);
}

File MazokEditor::exportOrWarn (int which)
{
    const auto f = proc.isRendering() ? File() : proc.exportStem (which);
    status.setText (f != File() ? T ("Файл: ") + f.getFileName() + T (". Клади на початок такту з назви (bar)")
                                : proc.isRendering() ? T ("Ще рахую звук, спробуй за секунду") : T ("Порожньо: спершу щось намалюй"), dontSendNotification);
    messageTicks = 150;
    return f;
}

bool MazokEditor::keyPressed (const KeyPress& k)
{
    if (k == KeyPress ('z', ModifierKeys::commandModifier, 0)) { proc.undo(); canvas.repaint(); return true; }
    if (k.getKeyCode() >= '1' && k.getKeyCode() < '1' + mazok::numFx) { selectFx (k.getKeyCode() - '1'); return true; }
    return false;       // Space stays with FL Studio
}

void MazokEditor::filesDropped (const StringArray& files, int, int)
{
    if (proc.getRecState() != MazokProcessor::idle || files.isEmpty()) return;
    if (! proc.loadFile (File (files[0])))
    {
        status.setText (T ("Не можу прочитати цей файл. Спробуй WAV"), dontSendNotification);
        messageTicks = 150;
    }
}

void MazokEditor::timerCallback()
{
    if (const int v = proc.sourceVersion.load(); v != seenVersion) { seenVersion = v; canvas.sourceChanged(); }
    const int s = proc.getRecState();
    rec.setButtonText (s == MazokProcessor::idle ? T ("Запис") : T ("Стоп"));
    rec.setColour (TextButton::buttonColourId, s == MazokProcessor::idle ? panel : Colour (0xffc0333b));
    play.setButtonText (proc.previewing ? T ("Стоп") : T ("Слухати"));
    undo.setEnabled (proc.canUndo());

    if (messageTicks > 0) --messageTicks;
    else
    {
        String t = T (fxInfo[canvas.fx].name) + ": " + T (fxInfo[canvas.fx].hint);
        if (s == MazokProcessor::armed)          t = T ("Чекаю: тисни Play у FL Studio");
        else if (s == MazokProcessor::recording) t = T ("Пишу: ") + String (proc.getRecordedSeconds(), 1) + T (" с із 180");
        else if (proc.isRendering())             t = T ("Рахую звук...");
        status.setText (t, dontSendNotification);
    }
    if (proc.playheadSeconds.load() >= 0 || proc.previewing) canvas.repaint();
}

void MazokEditor::paint (Graphics& g)
{
    g.fillAll (bg);
    g.setColour (textCol);
    g.setFont (FontOptions (24.0f, Font::bold));
    g.drawText (T ("Мазок"), 16, 10, 100, 34, Justification::centredLeft);
}

void MazokEditor::resized()
{
    auto r = getLocalBounds().reduced (14, 10);
    auto top = r.removeFromTop (34);
    top.removeFromLeft (100);
    const auto place = [&top] (Component& c, int w) { c.setBounds (top.removeFromLeft (w)); top.removeFromLeft (8); };
    place (rec, 80); place (play, 90); place (dry, 110); place (snap, 116); place (erase, 74); place (undo, 74); place (clear, 104);

    r.removeFromTop (10);
    auto bottom = r.removeFromBottom (112);
    status.setBounds (r.removeFromBottom (26));
    auto tabs = r.removeFromBottom (36);
    r.removeFromBottom (8);
    canvas.setBounds (r);
    const int w = tabs.getWidth() / mazok::numFx;
    for (auto& b : fxButtons) b.setBounds (tabs.removeFromLeft (w).reduced (2, 0));

    auto right = bottom.removeFromRight (250);
    dragLayer.setBounds (right.removeFromTop (36).reduced (0, 2));
    dragMix.setBounds (right.removeFromTop (36).reduced (0, 2));
    folder.setBounds (right.removeFromTop (34).reduced (0, 2));
    for (auto& k : knobs)
        if (k.fx == canvas.fx)
        {
            auto cell = bottom.removeFromLeft (112);
            k.label->setBounds (cell.removeFromTop (20));
            k.slider->setBounds (cell);
        }
}
