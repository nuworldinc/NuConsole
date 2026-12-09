#include "StripComponents.h"

using namespace ncstyle;

//==============================================================================
// Small helpers
static void stylePlateButton (juce::TextButton& b, juce::Colour bg, juce::Colour textOff, juce::Colour textOn)
{
    b.setColour (juce::TextButton::buttonColourId, bg);
    b.setColour (juce::TextButton::buttonOnColourId, bg);
    b.setColour (juce::TextButton::textColourOffId, textOff);
    b.setColour (juce::TextButton::textColourOnId, textOn);
}

static void setupKnob (juce::Slider& s, double lo, double hi, double step)
{
    s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    s.setRange (lo, hi, step);
    s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    // Symmetric about 12 o'clock (Dec 9 pass, Finding 7a): the old range
    // (0.75pi -> 2.25pi) put the CENTRE of every knob pointing LEFT.
    // BoardLookAndFeel::drawRotarySlider draws the pointer pointing UP at
    // angle 0 and rotates it by start + pos * (end - start), so with
    // -0.75pi -> +0.75pi: minimum points down-left, CENTRE points straight
    // UP, maximum points down-right — for every rotary knob on the board.
    s.setRotaryParameters (juce::MathConstants<float>::pi * -0.75f,
                           juce::MathConstants<float>::pi * 0.75f, true);
}

//==============================================================================
void SlotButton::refresh (const InsertSlot& slot)
{
    state = slot.state.load();
    bypassed = slot.bypassed.load();
    switch (state)
    {
        case SlotState::Empty:
            title = "+ ADD PLUGIN"; sub.clear(); break;
        case SlotState::Loaded:
            title = slot.pluginName;
            sub = bypassed ? "BYPASSED" : juce::String::fromUTF8 ("BYPASS \u25CB");
            if (slot.versionNote.isNotEmpty()) sub = slot.versionNote;
            break;
        case SlotState::FailedBypassed:
            title = slot.pluginName;
            sub = juce::String::fromUTF8 ("FAILED \u2014 BYPASSED"); break;
        case SlotState::Missing:
            title = juce::String::fromUTF8 ("MISSING \u2014 ") + slot.missingName;
            sub = juce::String::fromUTF8 ("Slot loads empty \u2014 signal passes dry."); break;
    }
    repaint();
}

void SlotButton::paint (juce::Graphics& g)
{
    // Whole-strip X-off (fix round 2026-12-09, Nia Item 3): every colour
    // this bar paints is pulled toward the strip's dark off-state, so the
    // insert bars read dead at a glance — per-component dimmed colours,
    // not an overlay.
    auto dimC = [this] (juce::Colour c) -> juce::Colour
    {
        return stripOff ? c.interpolatedWith (juce::Colour (0xff17171a), 0.74f).darker (0.18f) : c;
    };
    auto area = getLocalBounds().toFloat().reduced (0.5f);
    const bool loaded = state == SlotState::Loaded;
    juce::Colour bg = juce::Colour (0xff17171a);
    if (loaded && ! bypassed) bg = juce::Colour (0xff1d2416);
    bg = dimC (bg);
    juce::ColourGradient grad (bg.brighter (0.14f), area.getX(), area.getY(),
                               bg.darker (0.25f), area.getX(), area.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (juce::Colours::black.withAlpha (0.65f));
    g.drawRoundedRectangle (area, 4.0f, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (stripOff ? 0.03f : 0.10f));
    g.drawLine (area.getX() + 4.0f, area.getY() + 1.0f, area.getRight() - 4.0f, area.getY() + 1.0f, 1.0f);

    auto textArea = getLocalBounds().reduced (8, 2);
    if (state == SlotState::Empty)
    {
        g.setColour (dimC (dimText()));
        g.setFont (boldFont (13.0f));
        g.drawFittedText (title, textArea, juce::Justification::centred, 1);
        return;
    }

    // status dot
    juce::Colour dot = ledGreen();
    if (state == SlotState::Missing || state == SlotState::FailedBypassed) dot = amber();
    if (bypassed) dot = juce::Colour (0xff777777);
    dot = dimC (dot);
    g.setColour (dot);
    g.fillEllipse (9.0f, getHeight() * 0.5f - 4.0f, 8.0f, 8.0f);
    if (state == SlotState::Loaded && ! bypassed)
    {
        g.setColour (dot.withAlpha (0.3f));
        g.fillEllipse (6.5f, getHeight() * 0.5f - 6.5f, 13.0f, 13.0f);
    }

    auto textX = textArea.withX (22);
    if (sub.isEmpty())
    {
        g.setColour (dimC (state == SlotState::Missing ? amber() : creamText()));
        g.setFont (boldFont (13.5f));
        g.drawFittedText (title, textX, juce::Justification::centredLeft, 1);
    }
    else
    {
        g.setColour (dimC (state == SlotState::Missing || state == SlotState::FailedBypassed ? amber() : creamText()));
        g.setFont (boldFont (13.0f));
        g.drawFittedText (title, textX.removeFromTop (getHeight() / 2), juce::Justification::bottomLeft, 1);
        g.setColour (dimC (dimText()).withAlpha (0.9f));
        g.setFont (plainFont (9.5f));
        g.drawFittedText (sub, textX, juce::Justification::topLeft, 1);
    }

    if (showBypassZone())
    {
        // right-hand bypass hit zone marker (the small circle of the design)
        auto zone = juce::Rectangle<float> ((float) getWidth() - 24.0f, getHeight() * 0.5f - 7.0f, 14.0f, 14.0f);
        g.setColour (dimC (bypassed ? amber() : dimText()));
        g.drawEllipse (zone, 1.4f);
        if (bypassed) g.drawLine (zone.getX() + 2.0f, zone.getBottom() - 2.0f, zone.getRight() - 2.0f, zone.getY() + 2.0f, 1.4f);
    }
}

void SlotButton::mouseUp (const juce::MouseEvent& e)
{
    if (showBypassZone() && e.x > getWidth() - 28)
    {
        if (onBypassToggle) onBypassToggle();
        return;
    }
    if (onMainClick) onMainClick();
}

//==============================================================================
FaderReadout::FaderReadout()
{
    label.setFont (boldFont (14.5f));
    label.setColour (juce::Label::textColourId, lcdGreen());
    label.setJustificationType (juce::Justification::centred);
    label.setText ("0.0 dB", juce::dontSendNotification);
    addAndMakeVisible (label);
}

void FaderReadout::refresh()
{
    if (editing || getDb == nullptr) return;
    label.setText (ncreadout::formatDb (getDb()), juce::dontSendNotification);
}

void FaderReadout::setOffState (bool off)
{
    offState = off;
    // The readout is part of the strip: on an X-off strip it reads as a
    // powered-down LCD (muted grey-green), never the live bright green.
    label.setColour (juce::Label::textColourId, off ? juce::Colour (0xff46604c) : lcdGreen());
    repaint();
}

void FaderReadout::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (offState ? lcdBg().darker (0.35f) : lcdBg());
    g.fillRoundedRectangle (area, 3.0f);
    g.setColour (gold().withAlpha (offState ? 0.10f : 0.35f));
    g.drawRoundedRectangle (area, 3.0f, 1.0f);
    if (! offState)
    {
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.fillRoundedRectangle (area.withHeight (area.getHeight() * 0.45f), 3.0f);
    }
}

void FaderReadout::resized()
{
    label.setBounds (getLocalBounds());
    if (editor != nullptr) editor->setBounds (getLocalBounds());
}

void FaderReadout::mouseUp (const juce::MouseEvent&)
{
    if (! editing) beginEdit();
}

void FaderReadout::beginEdit()
{
    if (getDb == nullptr) return;
    editing = true;
    editor = std::make_unique<juce::TextEditor> ("readoutEditor");
    editor->setText (juce::String (getDb(), 1), false);
    editor->setFont (boldFont (14.0f));
    editor->setJustification (juce::Justification::centred);
    editor->setColour (juce::TextEditor::textColourId, lcdGreen());
    editor->setColour (juce::TextEditor::backgroundColourId, lcdBg());
    editor->addListener (this);
    addAndMakeVisible (*editor);
    editor->setBounds (getLocalBounds());
    editor->grabKeyboardFocus();
    editor->selectAll();
}

void FaderReadout::endEdit (bool apply)
{
    if (! editing) return;
    editing = false;
    if (apply && editor != nullptr && setDb != nullptr)
    {
        double db = 0.0;
        if (ncreadout::parseDb (editor->getText(), db)) setDb (db);
    }
    editor.reset();
    refresh();
    repaint();
}

//==============================================================================
InterfaceClusterComponent::InterfaceClusterComponent()
{
    setupKnob (gainKnob, 0.0, 10.0, 0.1);
    gainKnob.setValue (4.0, juce::dontSendNotification);
    gainKnob.setEnabled (false);   // locked in P1 — no control door is wired
    addAndMakeVisible (gainKnob);
}

//==============================================================================
// Locked-cluster geometry (SB-2/SB-3/SB-7 fix round). One proportional
// layout drives both paint() and resized(), so the GAIN label, the +48V
// label, the no-door note and the door line can never overlap at any size:
// at strip size every row is placed on a 150-unit grid scaled by s; on the
// dedicated locked-state screen (large mode) the same elements are placed
// at design fractions of the frame so the cluster fills its panel.
namespace
{
struct ClusterGeom
{
    bool large = false;
    float s = 1.0f;
    juce::Rectangle<float> plate;
    juce::Rectangle<int> knob;
    float discCX = 0.0f, discCY = 0.0f, discR = 0.0f;
    juce::Rectangle<int> label48, labelGain, note, door;
    float plateFont = 12.5f, labelFont = 11.0f, noteFont = 10.5f, doorFont = 9.5f;
    float lockW = 17.0f, lockH = 20.0f;
};

ClusterGeom clusterGeom (juce::Rectangle<int> b)
{
    ClusterGeom g;
    const float W = (float) b.getWidth(), H = (float) b.getHeight();
    const float cx = (float) b.getCentreX();
    g.large = H > 200.0f;
    if (! g.large)
    {
        // Compact (in-strip): the whole cluster is a 150-unit design scaled
        // by s. Rows: plate 5..26, controls 30..86, labels 89..102,
        // note 104..134, door 136..148 — separated by construction.
        const float s = juce::jmin (H / 150.0f, W / 215.0f);
        g.s = s;
        g.plate = juce::Rectangle<float> (cx - 59.0f * s, (float) b.getY() + 5.0f * s, 118.0f * s, 21.0f * s);
        const int k = (int) std::round (56.0f * s);
        g.knob = juce::Rectangle<int> ((int) std::round (cx + 48.0f * s) - k / 2,
                                       b.getY() + (int) std::round (30.0f * s), k, k);
        g.discCX = cx - 48.0f * s;
        g.discCY = (float) g.knob.getCentreY();
        g.discR = 18.0f * s;
        const int labelY = g.knob.getBottom() + (int) std::round (3.0f * s);
        const int labelH = (int) std::round (13.0f * s);
        g.label48 = juce::Rectangle<int> ((int) (g.discCX - 30.0f * s), labelY, (int) (60.0f * s), labelH);
        g.labelGain = juce::Rectangle<int> (g.knob.getX(), labelY, g.knob.getWidth(), labelH);
        g.note = juce::Rectangle<int> (b.getX() + 8, b.getBottom() - (int) std::round (46.0f * s),
                                       b.getWidth() - 16, (int) std::round (30.0f * s));
        g.door = juce::Rectangle<int> (b.getX(), b.getBottom() - (int) std::round (14.0f * s),
                                       b.getWidth(), (int) std::round (12.0f * s));
        g.plateFont = 12.5f * s; g.labelFont = 11.0f * s;
        g.noteFont = juce::jmax (8.5f, 10.5f * s); g.doorFont = juce::jmax (8.0f, 9.5f * s);
        g.lockW = 17.0f * s; g.lockH = 20.0f * s;
    }
    else
    {
        // Large (dedicated locked-state screen): design-scale placement —
        // plate high, big greyed controls mid-frame, note and door line in
        // the lower third, per nuconsole-final--interface-locked-state.png.
        const float s = juce::jmin (3.2f, juce::jmin (W / 215.0f, H / 190.0f));
        g.s = s;
        g.plate = juce::Rectangle<float> (cx - 62.0f * s, (float) b.getY() + H * 0.09f, 124.0f * s, 22.0f * s);
        const int k = (int) std::round (56.0f * s);
        g.knob = juce::Rectangle<int> ((int) std::round (cx + 52.0f * s) - k / 2,
                                       b.getY() + (int) std::round (H * 0.27f), k, k);
        g.discCX = cx - 52.0f * s;
        g.discCY = (float) g.knob.getCentreY();
        g.discR = 23.0f * s;   // design: the +48V disc is near knob-sized
        const int labelY = g.knob.getBottom() + (int) std::round (8.0f * s);
        const int labelH = (int) std::round (14.0f * s);
        g.label48 = juce::Rectangle<int> ((int) (g.discCX - 34.0f * s), labelY, (int) (68.0f * s), labelH);
        g.labelGain = juce::Rectangle<int> (g.knob.getX(), labelY, g.knob.getWidth(), labelH);
        const int noteW = (int) juce::jmin (W * 0.56f, 300.0f * s);
        g.note = juce::Rectangle<int> ((int) cx - noteW / 2, b.getY() + (int) std::round (H * 0.60f),
                                       noteW, (int) std::round (H * 0.15f));
        g.door = juce::Rectangle<int> (b.getX(), b.getY() + (int) std::round (H * 0.83f),
                                       b.getWidth(), (int) std::round (H * 0.05f));
        g.plateFont = juce::jlimit (18.0f, 34.0f, H * 0.037f);
        g.labelFont = juce::jlimit (14.0f, 28.0f, H * 0.030f);
        g.noteFont = juce::jlimit (16.0f, 29.0f, H * 0.031f);
        g.doorFont = juce::jlimit (13.0f, 22.0f, H * 0.023f);
        g.lockW = 20.0f * s; g.lockH = 24.0f * s;
    }
    return g;
}
} // namespace

void InterfaceClusterComponent::resized()
{
    gainKnob.setBounds (clusterGeom (getLocalBounds()).knob);
}

void InterfaceClusterComponent::paint (juce::Graphics& g)
{
    const auto geom = clusterGeom (getLocalBounds());
    auto area = getLocalBounds().toFloat().reduced (0.5f);
    if (! geom.large)
    {
        // In-strip: the cluster is its own small panel on the strip.
        drawBrushedPanel (g, area, stripOff ? panelDark().darker (0.4f) : panelDark(), 5.0f);
        g.setColour (gold().withAlpha (stripOff ? 0.14f : 0.55f));
        g.drawRoundedRectangle (area, 5.0f, 1.0f);
    }
    // Large mode: the parent frame paints the brushed panel (the dedicated
    // locked-state screen) — the cluster itself fills it, no inner panel.

    // gold INTERFACE plate — on an X-off strip the plate itself goes to a
    // dead brushed grey (fix round 2026-12-09, Nia Item 3)
    auto plate = geom.plate;
    drawMetalPlate (g, plate, stripOff ? juce::Colour (0xff4c4c51) : gold());
    g.setColour (stripOff ? juce::Colour (0xff242428) : juce::Colour (0xff3a2a05));
    g.setFont (boldFont (geom.plateFont));
    g.drawFittedText ("INTERFACE", plate.toNearestInt(), juce::Justification::centred, 1);
    drawScrew (g, plate.getX() + plate.getHeight() * 0.42f, plate.getCentreY(), plate.getHeight() * 0.17f);
    drawScrew (g, plate.getRight() - plate.getHeight() * 0.42f, plate.getCentreY(), plate.getHeight() * 0.17f);

    const float midY = geom.discCY;
    // greyed +48V disc (left) with padlock — same locked greys as the knob
    const float discR = geom.discR;
    const float discX = geom.discCX;
    juce::ColourGradient disc (juce::Colour (0xff6a6a70), discX - discR, midY - discR,
                               juce::Colour (0xff3c3c41), discX + discR, midY + discR, false);
    g.setGradientFill (disc);
    g.fillEllipse (discX - discR, midY - discR, discR * 2.0f, discR * 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawEllipse (discX - discR, midY - discR, discR * 2.0f, discR * 2.0f, 1.0f);
    drawPadlock (g, juce::Rectangle<float> (discX + discR + 4.0f, midY - geom.lockH * 0.5f, geom.lockW, geom.lockH),
                 juce::Colour (0xff9a9aa0));
    g.setColour (juce::Colour (0xff8b8b91));
    g.setFont (boldFont (geom.labelFont));
    g.drawFittedText ("+48V", geom.label48, juce::Justification::centred, 1);

    // padlock beside the (disabled, grey-drawn) GAIN knob, and its caption —
    // the caption sits in its own row, clear of the note below (SB-3).
    drawPadlock (g, juce::Rectangle<float> ((float) geom.knob.getRight() + 4.0f, midY - geom.lockH * 0.5f,
                                            geom.lockW, geom.lockH),
                 juce::Colour (0xff9a9aa0));
    g.setColour (juce::Colour (0xff8b8b91));
    g.setFont (boldFont (geom.labelFont));
    g.drawFittedText ("GAIN", geom.labelGain, juce::Justification::centred, 1);

    // the plain note, exactly as designed, on its own lines
    g.setColour (creamText().withAlpha (stripOff ? 0.32f : 0.92f));
    g.setFont (plainFont (geom.noteFont));
    g.drawFittedText (juce::String::fromUTF8 ("Set phantom & gain on your interface \u2014 this model doesn't let software control it."),
                      geom.note, juce::Justification::centredTop, 3);
    g.setColour (stripOff ? juce::Colour (0xff5c5c62) : goldText());
    g.setFont (boldFont (geom.doorFont));
    g.drawFittedText (juce::String::fromUTF8 ("APOLLO \u2014 NO CONTROL DOOR"),
                      geom.door, juce::Justification::centred, 1);
}

//==============================================================================
StripComponent::StripComponent (ConsoleServices& services, int id, StripKind k,
                                const juce::String& ch, const juce::String& footText)
    : svc (services), stripId (id), kind (k), chLabel (ch), defaultFootText (footText)
{
    auto* s = strip();
    jassert (s != nullptr);

    // --- name plate: CH label is painted; the name itself is an editable label
    nameLabel.setText (s != nullptr ? s->name : juce::String(), juce::dontSendNotification);
    nameLabel.setFont (boldFont (17.0f));
    nameLabel.setJustificationType (juce::Justification::centred);
    nameLabel.setEditable (true, false, false);   // click-to-rename (Addendum 4B)
    {
        const bool darkTextOnPlate = (kind == StripKind::Input && stripId == ConsoleEngine::idxVocal)
                                     || kind == StripKind::Virtual || kind == StripKind::Cue;
        nameLabel.setColour (juce::Label::textColourId,
                             darkTextOnPlate ? juce::Colour (0xff2e2004) : creamText());
        nameLabel.setColour (juce::Label::textWhenEditingColourId, creamText());
        nameLabel.setColour (juce::Label::backgroundWhenEditingColourId, lcdBg());
        nameLabel.setColour (juce::Label::outlineWhenEditingColourId, gold());
    }
    nameLabel.onTextChange = [this]
    {
        if (auto* st = strip()) st->name = nameLabel.getText().trim().toUpperCase();
        nameLabel.setText (strip() != nullptr ? strip()->name : juce::String(), juce::dontSendNotification);
        if (svc.namesChanged) svc.namesChanged();
        updateFootText();
    };
    addAndMakeVisible (nameLabel);

    // --- Channel X (Dec 9, Finding 4): one button, same place on every
    //     strip. On a FIXED strip it toggles the channel off/on (the strip
    //     stays on the board, dark; one click restores it exactly). On an
    //     ADDED BUS strip it removes the bus (the flow Sonny praised).
    //     When the channel is off the X lights gold, so the reason the
    //     strip is dark is obvious at a glance.
    xBtn.setTooltip (kind == StripKind::Bus ? "Remove this bus"
                                            : "Channel off / on — cut the whole channel");
    stylePlateButton (xBtn, juce::Colour (0xff2a2a2e), dimText(), juce::Colour (0xff2a1e05));
    xBtn.setColour (juce::TextButton::buttonOnColourId, gold());
    xBtn.setClickingTogglesState (false);
    xBtn.onClick = [this]
    {
        if (kind == StripKind::Bus)
        {
            const int b = ncid::busIndex (stripId);
            svc.engine.removeBus (b);
            if (svc.layoutChanged) svc.layoutChanged();
            return;
        }
        if (auto* st = strip())
        {
            st->disabled = ! st->disabled.load();
            applyDisabledState();
            repaint();
        }
    };
    addAndMakeVisible (xBtn);

    virtualTag.setText (juce::String::fromUTF8 ("\u25C6 VIRTUAL TRACK \u25C6"), juce::dontSendNotification);
    virtualTag.setFont (boldFont (9.5f));
    virtualTag.setColour (juce::Label::textColourId, juce::Colour (0xff2e2004));
    virtualTag.setJustificationType (juce::Justification::centred);
    virtualTag.setVisible (kind == StripKind::Virtual);
    addAndMakeVisible (virtualTag);

    // --- input selector
    if (kind == StripKind::Input && stripId == ConsoleEngine::idxVocal)
    { inputSelector.addItem (juce::String::fromUTF8 ("MIC \u00B7 APOLLO IN 1"), 1); inputSelector.addItem (juce::String::fromUTF8 ("LINE \u00B7 APOLLO IN 1"), 2); }
    else if (kind == StripKind::Input)
    { inputSelector.addItem (juce::String::fromUTF8 ("LINE \u00B7 APOLLO IN 2"), 1); inputSelector.addItem (juce::String::fromUTF8 ("MIC \u00B7 APOLLO IN 2"), 2); }
    else if (kind == StripKind::Playback)
    {
        // MUSIC IN can take any stereo pair the device offers. Item id N
        // (1-based) selects device input pair (2N-2, 2N-1); the engine
        // default is LINE 3/4 (pair index 1, item id 2). Fix pass
        // 2026-12-09: this selector previously held the single LINE 3/4
        // item and had no onChange wiring at all — a dead control on
        // Sonny's machine (he could not change the Music In source).
        inputSelector.addItem (juce::String::fromUTF8 ("STEREO \u00B7 LINE 1/2"), 1);
        inputSelector.addItem (juce::String::fromUTF8 ("STEREO \u00B7 LINE 3/4"), 2);
        inputSelector.addItem (juce::String::fromUTF8 ("STEREO \u00B7 LINE 5/6"), 3);
        inputSelector.addItem (juce::String::fromUTF8 ("STEREO \u00B7 LINE 7/8"), 4);
    }
    else if (kind == StripKind::Virtual && stripId == ConsoleEngine::idxVirtual) inputSelector.addItem ("TO YOUR DAW", 1);
    else if (kind == StripKind::Virtual) inputSelector.addItem ("DAW RETURN", 1);
    else if (kind == StripKind::Cue) inputSelector.addItem ("HEADPHONE FEED", 1);
    else inputSelector.addItem ("GROUP INPUT", 1);
    if (kind == StripKind::Playback)
    {
        inputSelector.onChange = [this]
        {
            if (auto* st = strip())
            {
                const int pair = juce::jlimit (0, 3, inputSelector.getSelectedId() - 1);
                st->inputChannelA = pair * 2;
                st->inputChannelB = pair * 2 + 1;
            }
        };
        const int curPair = s != nullptr ? juce::jlimit (0, 3, s->inputChannelA.load() / 2) : 1;
        inputSelector.setSelectedId (curPair + 1, juce::dontSendNotification);
    }
    else
    {
        inputSelector.setSelectedId (1, juce::dontSendNotification);
    }
    addAndMakeVisible (inputSelector);

    // --- interface cluster (input strips, locked in P1)
    if (kind == StripKind::Input)
    {
        interfaceCluster = std::make_unique<InterfaceClusterComponent>();
        addAndMakeVisible (*interfaceCluster);
    }

    // --- front end (input strips): TRIM / PHASE / HPF
    setupKnob (trimKnob, -24.0, 24.0, 0.1);
    trimKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 46, 13);
    trimKnob.textFromValueFunction = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (v, 1); };
    trimKnob.onValueChange = [this] { if (auto* st = strip()) st->trimDb = trimKnob.getValue(); };
    trimKnob.setVisible (kind == StripKind::Input);
    addAndMakeVisible (trimKnob);

    stylePlateButton (phaseBtn, juce::Colour (0xff1d1d21), dimText(), juce::Colour (0xff2a1e05));
    phaseBtn.setColour (juce::TextButton::buttonOnColourId, gold());
    phaseBtn.setClickingTogglesState (true);
    phaseBtn.onClick = [this] { if (auto* st = strip()) st->phaseInvert = phaseBtn.getToggleState(); };
    phaseBtn.setVisible (kind == StripKind::Input);
    addAndMakeVisible (phaseBtn);

    stylePlateButton (hpfBtn, juce::Colour (0xff1d1d21), dimText(), juce::Colour (0xff2a1e05));
    hpfBtn.setColour (juce::TextButton::buttonOnColourId, gold());
    hpfBtn.setClickingTogglesState (true);
    hpfBtn.onClick = [this] { if (auto* st = strip()) st->hpfEnabled = hpfBtn.getToggleState(); };
    hpfBtn.setVisible (kind == StripKind::Input);
    addAndMakeVisible (hpfBtn);

    frontEndCaption.setText ("TRIM", juce::dontSendNotification);
    frontEndCaption.setFont (boldFont (9.5f));
    frontEndCaption.setColour (juce::Label::textColourId, dimText());
    frontEndCaption.setJustificationType (juce::Justification::centred);
    frontEndCaption.setVisible (kind == StripKind::Input);
    addAndMakeVisible (frontEndCaption);

    // --- mono / stereo switch
    stylePlateButton (monoBtn, juce::Colour (0xff1d1d21), dimText(), juce::Colour (0xff2a1e05));
    monoBtn.setColour (juce::TextButton::buttonOnColourId, gold());
    stylePlateButton (stereoBtn, juce::Colour (0xff1d1d21), dimText(), juce::Colour (0xff2a1e05));
    stereoBtn.setColour (juce::TextButton::buttonOnColourId, gold());
    monoBtn.onClick = [this] { if (auto* st = strip()) { st->stereo = false; syncToggleStates(); repaint(); } };
    stereoBtn.onClick = [this] { if (auto* st = strip()) { st->stereo = true; syncToggleStates(); repaint(); } };
    addAndMakeVisible (monoBtn); addAndMakeVisible (stereoBtn);

    // --- inserts
    insertsHeading.setFont (boldFont (12.0f));
    insertsHeading.setColour (juce::Label::textColourId, goldText());
    insertsHeading.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (insertsHeading);
    for (int i = 0; i < ChannelStrip::numInsertSlots; ++i)
    {
        auto btn = std::make_unique<SlotButton>();
        btn->onMainClick = [this, i]
        {
            auto* st = strip(); if (st == nullptr) return;
            if (st->inserts[(size_t) i].state.load() == SlotState::Loaded)
            { if (svc.requestSlotEditor) svc.requestSlotEditor (stripId, i); }
            else if (svc.requestLibraryFor) svc.requestLibraryFor (stripId);
        };
        auto* btnPtr = btn.get();
        btn->onBypassToggle = [this, i, btnPtr]
        {
            auto* st = strip(); if (st == nullptr) return;
            auto& slot = st->inserts[(size_t) i];
            slot.bypassed = ! slot.bypassed.load();
            btnPtr->refresh (slot);
        };
        addAndMakeVisible (*btn);
        slotButtons[(size_t) i] = std::move (btn);
    }

    printOnlyTag.setText ("PRINT-ONLY", juce::dontSendNotification);
    printOnlyTag.setFont (boldFont (10.5f));
    printOnlyTag.setColour (juce::Label::textColourId, amber());
    printOnlyTag.setColour (juce::Label::backgroundColourId, juce::Colour (0xff2a1e08));
    printOnlyTag.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (printOnlyTag);
    printOnlyTag.setVisible (false);   // after addAndMakeVisible, which forces visible

    // --- pan / balance
    setupKnob (panKnob, -1.0, 1.0, 0.01);
    panKnob.setDoubleClickReturnValue (true, 0.0);
    panKnob.onValueChange = [this]
    {
        if (auto* st = strip()) st->pan = panKnob.getValue();
        if (auto* st = strip())
            panValueLabel.setText ((st->stereo.load() ? "BALANCE " : "PAN ") + ncreadout::formatPan (panKnob.getValue()),
                                   juce::dontSendNotification);
    };
    addAndMakeVisible (panKnob);
    panValueLabel.setFont (boldFont (11.0f));
    panValueLabel.setColour (juce::Label::textColourId, goldText());
    panValueLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (panValueLabel);

    // --- sends (each with a destination selector under its knob —
    //     Dec 9, Sonny: a send must SHOW where it is going)
    setupKnob (sendAKnob, 0.0, 1.0, 0.01);
    sendAKnob.onValueChange = [this] { if (auto* st = strip()) st->sendA = sendAKnob.getValue(); };
    addAndMakeVisible (sendAKnob);
    setupKnob (sendBKnob, 0.0, 1.0, 0.01);
    sendBKnob.onValueChange = [this] { if (auto* st = strip()) st->sendB = sendBKnob.getValue(); };
    addAndMakeVisible (sendBKnob);
    for (auto* btn : { &sendADestBtn, &sendBDestBtn })
    {
        stylePlateButton (*btn, juce::Colour (0xff101014), goldText(), goldText());
        btn->setTooltip ("Choose where this send goes");
        addAndMakeVisible (*btn);
    }
    sendADestBtn.onClick = [this] { showSendDestMenu (true); };
    sendBDestBtn.onClick = [this] { showSendDestMenu (false); };

    // --- mute / solo (board-style, by the fader)
    stylePlateButton (muteBtn, juce::Colour (0xff1d1d21), dimText(), creamText());
    muteBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff8e1f1f));
    muteBtn.setClickingTogglesState (true);
    muteBtn.onClick = [this] { if (auto* st = strip()) st->mute = muteBtn.getToggleState(); };
    addAndMakeVisible (muteBtn);
    stylePlateButton (soloBtn, juce::Colour (0xff1d1d21), dimText(), juce::Colour (0xff2a1e05));
    soloBtn.setColour (juce::TextButton::buttonOnColourId, amber());
    soloBtn.setClickingTogglesState (true);
    soloBtn.onClick = [this] { if (auto* st = strip()) st->solo = soloBtn.getToggleState(); };
    addAndMakeVisible (soloBtn);

    // --- fader + readout (Addendum 6)
    fader.setSliderStyle (juce::Slider::LinearVertical);
    fader.setRange (-60.0, 6.0, 0.1);
    fader.setSkewFactorFromMidPoint (-10.0);
    fader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    fader.setDoubleClickReturnValue (true, 0.0);
    fader.onValueChange = [this] { if (auto* st = strip()) st->setFaderDb (fader.getValue()); readout.refresh(); };
    addAndMakeVisible (fader);

    readout.getDb = [this] { auto* st = strip(); return st != nullptr ? st->getFaderDb() : 0.0; };
    readout.setDb = [this] (double db)
    {
        if (auto* st = strip()) st->setFaderDb (db);
        fader.setValue (db, juce::dontSendNotification);
        readout.refresh();
    };
    addAndMakeVisible (readout);

    // --- clip memory light (tap to clear this strip's clip)
    stylePlateButton (clipBtn, juce::Colour (0xff1d1d21), juce::Colour (0xff5a2a2a), juce::Colours::white);
    clipBtn.setColour (juce::TextButton::buttonOnColourId, ledRed());
    clipBtn.onClick = [this] { if (auto* st = strip()) st->clearClip(); };
    addAndMakeVisible (clipBtn);

    // --- foot route plate
    stylePlateButton (footBtn, juce::Colour (0xff141416), goldText(), goldText());
    footBtn.onClick = [this] { showRouteMenu(); };
    addAndMakeVisible (footBtn);

    refreshFromEngine();
    startTimerHz (30);
}

StripComponent::~StripComponent() { stopTimer(); }

void StripComponent::syncToggleStates()
{
    auto* st = strip(); if (st == nullptr) return;
    phaseBtn.setToggleState (st->phaseInvert.load(), juce::dontSendNotification);
    hpfBtn.setToggleState (st->hpfEnabled.load(), juce::dontSendNotification);
    monoBtn.setToggleState (! st->stereo.load(), juce::dontSendNotification);
    stereoBtn.setToggleState (st->stereo.load(), juce::dontSendNotification);
    muteBtn.setToggleState (st->mute.load(), juce::dontSendNotification);
    soloBtn.setToggleState (st->solo.load(), juce::dontSendNotification);
    if (auto* s2 = strip())
        panValueLabel.setText ((s2->stereo.load() ? "BALANCE " : "PAN ") + ncreadout::formatPan (s2->pan.load()),
                               juce::dontSendNotification);
}

void StripComponent::updateFootText()
{
    // The foot plate IS the strip's output destination chooser (Dec 9 pass,
    // Finding 3): a gold button, written in words, on every strip — never a
    // knob (Finding 7b). It shows where the strip's main output goes.
    auto* st = strip(); if (st == nullptr) return;
    const juce::String head = juce::String::fromUTF8 ("OUT \u2192 ");
    const auto dest = (StripDest) st->outputDest.load();
    juce::String text;
    switch (dest)
    {
        case StripDest::Master:    text = head + "MASTER"; break;
        case StripDest::Virtual12: text = head + "VIRTUAL 1/2"; break;
        case StripDest::Virtual34: text = head + "VIRTUAL 3/4"; break;
        case StripDest::CueMix:    text = head + "CUE MIX"; break;
        case StripDest::Bus:
            if (auto* b = svc.engine.bus (st->outputBus.load())) text = head + b->name.toUpperCase();
            else text = head + "MASTER";
            break;
    }
    footBtn.setButtonText (text);
}

juce::PopupMenu StripComponent::buildOutputDestMenu()
{
    // The legal destinations for THIS strip kind (anti-feedback rules in
    // ChannelStrip.h): the cue strip never offers Cue Mix (disabled item
    // with the reason, per Finding 5d's honesty rule); a bus strip never
    // offers a bus; everyone else offers Master / Virtual 1/2 /
    // Virtual 3/4 / Cue Mix / any added bus.
    juce::PopupMenu menu;
    auto* st = strip(); if (st == nullptr) return menu;
    const auto cur = (StripDest) st->outputDest.load();
    const bool isCue = kind == StripKind::Cue;
    const bool isBus = kind == StripKind::Bus;
    menu.addItem (1, "MASTER", true, cur == StripDest::Master);
    menu.addItem (2, "VIRTUAL 1/2 (TO YOUR DAW)", true, cur == StripDest::Virtual12);
    menu.addItem (3, "VIRTUAL 3/4", true, cur == StripDest::Virtual34);
    if (isCue)
        menu.addItem (4, juce::String::fromUTF8 ("CUE MIX \u2014 CAN'T ROUTE THE CUE MIX TO ITSELF"), false, false);
    else
        menu.addItem (4, "CUE MIX", true, cur == StripDest::CueMix);
    if (isBus)
    {
        menu.addItem (5, juce::String::fromUTF8 ("BUS \u2014 A BUS ROUTES ONWARD TO MASTER, VIRTUAL OR CUE ONLY"), false, false);
    }
    else
    {
        if (svc.engine.getNumBuses() == 0)
            menu.addItem (5, juce::String::fromUTF8 ("BUS \u2014 ADD A BUS FIRST"), false, false);
        for (int b = 0; b < svc.engine.getNumBuses(); ++b)
            if (auto* busStrip = svc.engine.bus (b))
                menu.addItem (100 + b, busStrip->name.toUpperCase(), true,
                              cur == StripDest::Bus && st->outputBus.load() == b);
    }
    return menu;
}

void StripComponent::showRouteMenu()
{
    auto* st = strip(); if (st == nullptr) return;
    auto menu = buildOutputDestMenu();
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (footBtn),
        [this] (int result)
        {
            auto* s2 = strip(); if (s2 == nullptr || result == 0) return;
            if (result == 1)      { s2->outputDest = (int) StripDest::Master;    s2->outputBus = -1; }
            else if (result == 2) { s2->outputDest = (int) StripDest::Virtual12; s2->outputBus = -1; }
            else if (result == 3) { s2->outputDest = (int) StripDest::Virtual34; s2->outputBus = -1; }
            else if (result == 4) { s2->outputDest = (int) StripDest::CueMix;    s2->outputBus = -1; }
            else if (result >= 100) { s2->outputDest = (int) StripDest::Bus; s2->outputBus = result - 100; }
            else return;
            updateFootText();
        });
}

void StripComponent::applyDisabledState()
{
    auto* st = strip(); if (st == nullptr) return;
    const bool off = st->disabled.load() && kind != StripKind::Bus;
    xBtn.setToggleState (off, juce::dontSendNotification);
    // Every control except the X itself goes inactive; the engine already
    // guarantees silence — this is the honest visual half (strip darkens in
    // paint(), name dims, meters read the silence the engine now produces).
    for (auto* c : getChildren())
    {
        if (c == &xBtn) continue;
        c->setEnabled (! off);
    }
    nameLabel.setColour (juce::Label::textColourId,
                         off ? dimText()
                             : ((kind == StripKind::Input && stripId == ConsoleEngine::idxVocal)
                                || kind == StripKind::Virtual || kind == StripKind::Cue
                                    ? juce::Colour (0xff2e2004) : creamText()));

    // Whole-strip OFF read (fix round 2026-12-09, Nia Item 3 + Polish
    // Rule): setEnabled alone does NOT dim custom-drawn or toggle-lit
    // controls, so every element is explicitly restyled to the off
    // palette — selector, buttons (a toggled-on MONO must not stay lit
    // gold), headings, tags, readout — and restored exactly when the
    // strip comes back on. Only the X stays lit gold.
    const juce::Colour offBg (0xff131316), offTxt (0xff5c5c62);
    auto restyleBtn = [&] (juce::TextButton& b, juce::Colour bg, juce::Colour bgOn,
                           juce::Colour tOff, juce::Colour tOn)
    {
        if (off) { stylePlateButton (b, offBg, offTxt, offTxt); }
        else     { stylePlateButton (b, bg, tOff, tOn); b.setColour (juce::TextButton::buttonOnColourId, bgOn); }
        b.repaint();
    };
    restyleBtn (phaseBtn,  juce::Colour (0xff1d1d21), gold(), dimText(), juce::Colour (0xff2a1e05));
    restyleBtn (hpfBtn,    juce::Colour (0xff1d1d21), gold(), dimText(), juce::Colour (0xff2a1e05));
    restyleBtn (monoBtn,   juce::Colour (0xff1d1d21), gold(), dimText(), juce::Colour (0xff2a1e05));
    restyleBtn (stereoBtn, juce::Colour (0xff1d1d21), gold(), dimText(), juce::Colour (0xff2a1e05));
    restyleBtn (muteBtn,   juce::Colour (0xff1d1d21), juce::Colour (0xff8e1f1f), dimText(), creamText());
    restyleBtn (soloBtn,   juce::Colour (0xff1d1d21), amber(), dimText(), juce::Colour (0xff2a1e05));
    restyleBtn (clipBtn,   juce::Colour (0xff1d1d21), ledRed(), juce::Colour (0xff5a2a2a), juce::Colours::white);
    restyleBtn (footBtn,   juce::Colour (0xff141416), juce::Colour (0xff141416), goldText(), goldText());
    restyleBtn (sendADestBtn, juce::Colour (0xff101014), juce::Colour (0xff101014), goldText(), goldText());
    restyleBtn (sendBDestBtn, juce::Colour (0xff101014), juce::Colour (0xff101014), goldText(), goldText());

    // input selector: text + chevron + outline all go off-state
    inputSelector.setColour (juce::ComboBox::backgroundColourId, off ? juce::Colour (0xff101012) : juce::Colour (0xff17171a));
    inputSelector.setColour (juce::ComboBox::textColourId,       off ? offTxt : creamText());
    inputSelector.setColour (juce::ComboBox::outlineColourId,    off ? juce::Colour (0xff2c2c30) : gold().withAlpha (0.45f));
    inputSelector.setColour (juce::ComboBox::arrowColourId,      off ? offTxt : goldText());
    inputSelector.repaint();

    // trim knob's value box follows the strip too
    trimKnob.setColour (juce::Slider::textBoxTextColourId, off ? offTxt : creamText());
    trimKnob.repaint();

    insertsHeading.setColour (juce::Label::textColourId, off ? juce::Colour (0xff6b5c26) : goldText());
    panValueLabel.setColour (juce::Label::textColourId, off ? offTxt : goldText());
    frontEndCaption.setColour (juce::Label::textColourId, off ? juce::Colour (0xff434348) : dimText());
    printOnlyTag.setColour (juce::Label::textColourId, off ? juce::Colour (0xff6e5518) : amber());
    printOnlyTag.setColour (juce::Label::backgroundColourId, off ? juce::Colour (0xff1a1406) : juce::Colour (0xff2a1e08));

    for (auto& btn : slotButtons) btn->setStripDisabled (off);
    if (interfaceCluster != nullptr) interfaceCluster->setStripDisabled (off);
    readout.setOffState (off);

    if (off) { displayPeakL = 0.0f; displayPeakR = 0.0f; }
    repaint();
}

juce::String StripComponent::sendDestText (bool isA) const
{
    auto* st = strip(); if (st == nullptr) return {};
    const juce::String arrow = juce::String::fromUTF8 (" \u2192 ");
    const juce::String head = (isA ? "A" : "B") + arrow;
    const int dest = isA ? st->sendADest.load() : st->sendBDest.load();
    const int busIdx = isA ? st->sendABus.load() : st->sendBBus.load();
    if (dest == (int) SendDest::Virtual) return head + "VIRTUAL";
    if (dest == (int) SendDest::Bus)
    {
        if (auto* b = svc.engine.bus (busIdx)) return head + b->name.toUpperCase();
        return head + "BUS " + juce::String (busIdx + 1);
    }
    return head + "CUE MIX";
}

void StripComponent::refreshSendDestLabels()
{
    sendADestBtn.setButtonText (sendDestText (true));
    sendBDestBtn.setButtonText (sendDestText (false));
}

juce::PopupMenu StripComponent::buildSendDestMenu (bool isA)
{
    // Menu construction split out verbatim (2026-12-09 audit) so the bench
    // can enumerate exactly what a user's click would offer. No behaviour
    // change: showSendDestMenu below shows this same menu.
    juce::PopupMenu menu;
    auto* st = strip(); if (st == nullptr) return menu;
    const int curDest = isA ? st->sendADest.load() : st->sendBDest.load();
    const int curBus  = isA ? st->sendABus.load()  : st->sendBBus.load();
    // The CUE strip cannot send to the cue mix (its input IS the cue sum —
    // that would feed back), and a bus strip cannot send to a bus.
    // Dec 9 pass (Finding 5d): illegal destinations stay VISIBLE but
    // disabled, with the one-line reason — a correct one-item menu must
    // never be indistinguishable from a broken one.
    const bool canCue = kind != StripKind::Cue;
    const bool canBus = kind != StripKind::Bus;
    if (canCue) menu.addItem (1, "CUE MIX", true, curDest == (int) SendDest::Cue);
    else menu.addItem (1, juce::String::fromUTF8 ("CUE MIX \u2014 CAN'T SEND THE CUE MIX TO ITSELF"), false, false);
    menu.addItem (2, "VIRTUAL 1/2 (TO YOUR DAW)", true, curDest == (int) SendDest::Virtual);
    if (! canBus)
        menu.addItem (90, juce::String::fromUTF8 ("BUS \u2014 A BUS CAN'T SEND TO A BUS"), false, false);
    else if (svc.engine.getNumBuses() == 0)
        menu.addItem (90, juce::String::fromUTF8 ("BUS \u2014 ADD A BUS FIRST"), false, false);
    else
        for (int b = 0; b < svc.engine.getNumBuses(); ++b)
            if (auto* busStrip = svc.engine.bus (b))
                menu.addItem (100 + b, busStrip->name.toUpperCase(), true,
                              curDest == (int) SendDest::Bus && curBus == b);
    return menu;
}

void StripComponent::showSendDestMenu (bool isA)
{
    auto* st = strip(); if (st == nullptr) return;
    auto menu = buildSendDestMenu (isA);
    auto& target = isA ? sendADestBtn : sendBDestBtn;
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
        [this, isA] (int result)
        {
            auto* s2 = strip(); if (s2 == nullptr || result == 0) return;
            if (result == 1)      { if (isA) s2->sendADest = (int) SendDest::Cue;     else s2->sendBDest = (int) SendDest::Cue; }
            else if (result == 2) { if (isA) s2->sendADest = (int) SendDest::Virtual; else s2->sendBDest = (int) SendDest::Virtual; }
            else if (result >= 100)
            {
                if (isA) { s2->sendADest = (int) SendDest::Bus; s2->sendABus = result - 100; }
                else     { s2->sendBDest = (int) SendDest::Bus; s2->sendBBus = result - 100; }
            }
            refreshSendDestLabels();
        });
}

void StripComponent::refreshFromEngine()
{
    auto* st = strip(); if (st == nullptr) return;
    nameLabel.setText (st->name, juce::dontSendNotification);
    if (kind == StripKind::Playback)
        inputSelector.setSelectedId (juce::jlimit (0, 3, st->inputChannelA.load() / 2) + 1,
                                     juce::dontSendNotification);
    trimKnob.setValue (st->trimDb.load(), juce::dontSendNotification);
    panKnob.setValue (st->pan.load(), juce::dontSendNotification);
    sendAKnob.setValue (st->sendA.load(), juce::dontSendNotification);
    sendBKnob.setValue (st->sendB.load(), juce::dontSendNotification);
    refreshSendDestLabels();
    fader.setValue (st->getFaderDb(), juce::dontSendNotification);
    for (int i = 0; i < ChannelStrip::numInsertSlots; ++i)
        slotButtons[(size_t) i]->refresh (st->inserts[(size_t) i]);
    syncToggleStates();
    updateFootText();
    readout.refresh();
    applyDisabledState();
    repaint();
}

void StripComponent::timerCallback()
{
    auto* st = strip(); if (st == nullptr) return;
    // meter ballistics: instant attack, smooth release
    displayPeakL = juce::jmax ((float) st->lastPeakL.load(), displayPeakL * 0.86f);
    displayPeakR = juce::jmax ((float) st->lastPeakR.load(), displayPeakR * 0.86f);
    repaint (meterArea); if (st->stereo.load()) repaint (meterAreaR);
    readout.refresh();
    const bool clipped = st->clipFlag.load();
    if (clipBtn.getToggleState() != clipped) clipBtn.setToggleState (clipped, juce::dontSendNotification);
    if ((++slowTick % 5) == 0)   // 6x a second: slot states + print-only flag
    {
        refreshSendDestLabels();
        updateFootText();
        for (int i = 0; i < ChannelStrip::numInsertSlots; ++i)
            slotButtons[(size_t) i]->refresh (st->inserts[(size_t) i]);
        if (stripId >= 0 && stripId < ConsoleEngine::numStrips)
        {
            const bool po = svc.engine.isPrintOnly (stripId);
            if (printOnlyTag.isVisible() != po) { printOnlyTag.setVisible (po); repaint(); }
        }
    }
}

void StripComponent::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    auto* stForPaint = strip();
    const bool off = stForPaint != nullptr && stForPaint->disabled.load() && kind != StripKind::Bus;
    // X-off strip: the whole panel goes dark and desaturated — the board's
    // OFF AIR language. The X button itself stays lit gold (painted as a
    // child, toggled on in applyDisabledState).
    drawBrushedPanel (g, bounds, off ? panelDark().darker (0.5f)
                                     : (isGoldBody() ? goldStrip() : panelDark()), 7.0f);
    drawCornerScrews (g, bounds);
    if (off)
    {
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (bounds, 7.0f);
    }

    // name plate — dimmed like the rest of the strip when X-off (the name
    // itself stays readable-but-dimmed via the label colour in
    // applyDisabledState; the X on the plate stays lit gold as a child).
    auto plate = plateArea.toFloat();
    const bool silverPlate = (kind == StripKind::Input && stripId == ConsoleEngine::idxVocal);
    const bool goldPlate = isGoldBody() || kind == StripKind::Cue;
    juce::Colour plateCol = silverPlate ? plateSilver() : (goldPlate ? gold() : panelLight());
    if (off) plateCol = plateCol.interpolatedWith (juce::Colour (0xff26262a), 0.74f);
    drawMetalPlate (g, plate, plateCol);
    drawScrew (g, plate.getX() + 8.0f, plate.getCentreY(), 3.4f);
    drawScrew (g, plate.getRight() - 8.0f, plate.getCentreY(), 3.4f);
    g.setColour (off ? juce::Colour (0xff8f8a7c)
                     : (silverPlate || goldPlate ? juce::Colour (0xff4a3205) : goldText()));
    g.setFont (boldFont (9.5f));
    g.drawFittedText (chLabel, plateArea.withHeight (16).translated (0, 3), juce::Justification::centred, 1);

    // fader dB scale (+6 / 0 / -5 / -10 / -20 / -40), aligned to the fader's own mapping
    auto faderBounds = fader.getBounds();
    g.setFont (plainFont (9.0f));
    g.setColour (off ? dimText().withAlpha (0.4f)
                     : (isGoldBody() ? creamText().withAlpha (0.85f) : dimText()));
    for (double v : { 6.0, 0.0, -5.0, -10.0, -20.0, -40.0 })
    {
        const double prop = fader.valueToProportionOfLength (v);
        const int y = faderBounds.getBottom() - (int) (prop * faderBounds.getHeight());
        const juce::String txt = (v > 0.0 ? "+" : "") + juce::String ((int) v);
        g.drawFittedText (txt, juce::Rectangle<int> (faderBounds.getX() - 20, y - 6, 16, 12),
                          juce::Justification::centredRight, 1);
        g.drawLine ((float) faderBounds.getX() - 3.0f, (float) y, (float) faderBounds.getX(), (float) y, 1.0f);
    }

    // meters
    auto* st = strip();
    if (st != nullptr)
    {
        drawLedMeter (g, meterArea.toFloat(), peakToDb (displayPeakL));
        if (st->stereo.load()) drawLedMeter (g, meterAreaR.toFloat(), peakToDb (displayPeakR));
    }
}

void StripComponent::resized()
{
    auto area = getLocalBounds().reduced (7, 7);
    const int W = area.getWidth();

    // ---- top block (anchored to the top)
    plateArea = area.removeFromTop (52);
    nameLabel.setBounds (plateArea.withTrimmedTop (15).reduced (14, 1));
    // Channel X: same corner of the name plate on every strip, fixed or bus.
    xBtn.setBounds (plateArea.getRight() - 24, plateArea.getY() + 2, 20, 18);
    if (kind == StripKind::Virtual)
    {
        virtualTag.setBounds (area.removeFromTop (14));
        area.removeFromTop (2);
    }
    inputSelector.setBounds (area.removeFromTop (25));
    area.removeFromTop (5);

    int monoStereoY = 0;   // set below once we know where the top block ends
    juce::Rectangle<int> frontEndArea, monoStereoArea;
    if (interfaceCluster != nullptr)
    {
        interfaceCluster->setBounds (area.removeFromTop (140));
        area.removeFromTop (4);
    }
    if (kind == StripKind::Input)
    {
        frontEndArea = area.removeFromTop (66);
        trimKnob.setBounds (frontEndArea.removeFromLeft (54).withTrimmedBottom (12));
        frontEndCaption.setBounds (trimKnob.getX(), frontEndArea.getY() + 54, 54, 12);
        auto btnCol = frontEndArea.reduced (4, 4);
        phaseBtn.setBounds (btnCol.removeFromTop (26));
        btnCol.removeFromTop (5);
        hpfBtn.setBounds (btnCol.removeFromTop (26));
        area.removeFromTop (3);
    }
    monoStereoArea = area.removeFromTop (22);
    {
        auto seg = monoStereoArea.withSizeKeepingCentre (juce::jmin (W - 8, 148), 22);
        monoBtn.setBounds (seg.removeFromLeft (seg.getWidth() / 2));
        stereoBtn.setBounds (seg);
    }
    monoStereoY = monoStereoArea.getBottom();
    juce::ignoreUnused (monoStereoY);
    area.removeFromTop (5);
    insertsHeading.setBounds (area.removeFromTop (15));
    for (auto& btn : slotButtons)
    {
        btn->setBounds (area.removeFromTop (31));
        area.removeFromTop (4);
    }

    // ---- bottom block (anchored to the bottom so every fader lines up).
    // The fader row takes ALL the height left between the top block and the
    // fixed bottom controls (SB-8 fix round: the old 240 px cap left dead
    // voids on tall strips — worst on non-input strips in the detail view —
    // and starved fader travel; now the fader + meters fill the panel
    // exactly, as in the design detail render, at any strip height).
    const int topBottom = area.getY();
    const int bottomFixed = 21 + 5 + 23 + 4 + 4 + 25 + 6 + 58 + 2 + 76 + 2 + 17;
    const int faderH = juce::jmax (140, (getHeight() - 7) - topBottom - bottomFixed);
    auto bottom = getLocalBounds().reduced (7, 7);
    footBtn.setBounds (bottom.removeFromBottom (21));
    bottom.removeFromBottom (5);
    readout.setBounds (bottom.removeFromBottom (23).withSizeKeepingCentre (76, 23));
    bottom.removeFromBottom (4);
    auto faderRow = bottom.removeFromBottom (faderH);
    // fader centred-left, meter(s) to its right, clip light over the meter
    auto meterX = faderRow.getCentreX() + 26;
    fader.setBounds (juce::Rectangle<int> (faderRow.getCentreX() - 34, faderRow.getY(), 44, faderRow.getHeight()));
    clipBtn.setBounds (meterX, faderRow.getY() - 2, 44, 16);
    meterArea  = juce::Rectangle<int> (meterX, faderRow.getY() + 18, 17, faderRow.getHeight() - 18);
    meterAreaR = juce::Rectangle<int> (meterX + 21, faderRow.getY() + 18, 17, faderRow.getHeight() - 18);
    bottom.removeFromBottom (4);
    auto muteRow = bottom.removeFromBottom (25);
    {
        auto ms = muteRow.withSizeKeepingCentre (juce::jmin (W - 8, 150), 25);
        muteBtn.setBounds (ms.removeFromLeft (ms.getWidth() / 2 - 2));
        ms.removeFromLeft (4);
        soloBtn.setBounds (ms);
    }
    bottom.removeFromBottom (6);
    auto sendRow = bottom.removeFromBottom (58);
    {
        auto half = sendRow.withSizeKeepingCentre (juce::jmin (W - 6, 168), 58);
        auto a = half.removeFromLeft (half.getWidth() / 2);
        sendAKnob.setBounds (a.removeFromTop (40).withSizeKeepingCentre (40, 40));
        a.removeFromTop (2);
        sendADestBtn.setBounds (a.reduced (2, 0));
        sendBKnob.setBounds (half.removeFromTop (40).withSizeKeepingCentre (40, 40));
        half.removeFromTop (2);
        sendBDestBtn.setBounds (half.reduced (2, 0));
    }
    bottom.removeFromBottom (2);
    auto panRow = bottom.removeFromBottom (76);
    // Finding 7a placement fix: the pan knob now sits over the FADER
    // column's centre (fader centre = strip centre - 12 px, meters to its
    // right), so selector -> pan -> fader -> meters read as one straight
    // column instead of the knob floating on the strip's geometric centre.
    {
        const int faderCentreX = faderRow.getCentreX() - 12;
        auto knobArea = panRow.removeFromTop (58);
        panKnob.setBounds (juce::Rectangle<int> (faderCentreX - 29, knobArea.getY(), 58, 58));
        panValueLabel.setBounds (juce::Rectangle<int> (faderCentreX - 60, panRow.getY(), 120, panRow.getHeight()));
    }
    bottom.removeFromBottom (2);
    printOnlyTag.setBounds (bottom.removeFromBottom (17).withSizeKeepingCentre (92, 17));
}

//==============================================================================
MasterComponent::MasterComponent (ConsoleServices& services) : svc (services)
{
    titleSmall.setText ("STEREO BUS", juce::dontSendNotification);
    titleSmall.setFont (boldFont (10.5f));
    titleSmall.setColour (juce::Label::textColourId, juce::Colour (0xff4a3205));
    titleSmall.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleSmall);
    titleBig.setText ("MASTER", juce::dontSendNotification);
    titleBig.setFont (boldFont (21.0f));
    titleBig.setColour (juce::Label::textColourId, juce::Colour (0xff2e2004));
    titleBig.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleBig);

    stylePlateButton (printChipBtn, juce::Colour (0xff1d1d21), creamText(), creamText());
    printChipBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff8e1f1f));
    printChipBtn.onClick = [this] { if (svc.togglePrint) svc.togglePrint(); };
    addAndMakeVisible (printChipBtn);

    monChip.setFont (boldFont (11.5f));
    monChip.setColour (juce::Label::textColourId, creamText());
    monChip.setColour (juce::Label::backgroundColourId, juce::Colour (0xff1d1d21));
    monChip.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (monChip);

    stylePlateButton (monoBtn, juce::Colour (0xff1d1d21), dimText(), juce::Colour (0xff2a1e05));
    monoBtn.setColour (juce::TextButton::buttonOnColourId, gold());
    monoBtn.setClickingTogglesState (true);
    monoBtn.onClick = [this] { svc.engine.monitorMono = monoBtn.getToggleState(); };
    addAndMakeVisible (monoBtn);
    stylePlateButton (dimBtn, juce::Colour (0xff1d1d21), dimText(), juce::Colour (0xff2a1e05));
    dimBtn.setColour (juce::TextButton::buttonOnColourId, gold());
    dimBtn.setClickingTogglesState (true);
    dimBtn.onClick = [this] { svc.engine.monitorDim = dimBtn.getToggleState(); };
    addAndMakeVisible (dimBtn);

    soloCaption.setText ("SOLO MODE", juce::dontSendNotification);
    soloCaption.setFont (boldFont (9.0f));
    soloCaption.setColour (juce::Label::textColourId, juce::Colour (0xff4a3205));
    soloCaption.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (soloCaption);
    for (auto* b : { &sipBtn, &aflBtn, &pflBtn })
    {
        stylePlateButton (*b, juce::Colour (0xff1d1d21), dimText(), juce::Colour (0xff2a1e05));
        b->setColour (juce::TextButton::buttonOnColourId, gold());
        addAndMakeVisible (*b);
    }
    sipBtn.onClick = [this] { svc.engine.soloMode = SoloMode::SoloInPlace; syncToggleStates(); };
    aflBtn.onClick = [this] { svc.engine.soloMode = SoloMode::AFL; syncToggleStates(); };
    pflBtn.onClick = [this] { svc.engine.soloMode = SoloMode::PFL; syncToggleStates(); };

    stylePlateButton (clipBtn, juce::Colour (0xff1d1d21), juce::Colour (0xff7a2a2a), creamText());
    clipBtn.setColour (juce::TextButton::buttonOnColourId, ledRed());
    clipBtn.onClick = [this] { svc.engine.clearClipMemory(); syncToggleStates(); };
    addAndMakeVisible (clipBtn);

    // --- master sends (Dec 9, Sonny: sends on the master too, with visible
    //     destinations). A taps the mix pre-master-fader, B post-fader.
    //     Destinations: CUE MIX or VIRTUAL 1/2 — never a bus (feedback).
    sendCaption.setText ("MASTER SENDS", juce::dontSendNotification);
    sendCaption.setFont (boldFont (9.0f));
    sendCaption.setColour (juce::Label::textColourId, juce::Colour (0xff4a3205));
    sendCaption.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (sendCaption);
    setupKnob (sendAKnob, 0.0, 1.0, 0.01);
    sendAKnob.onValueChange = [this] { svc.engine.masterSendA = sendAKnob.getValue(); };
    addAndMakeVisible (sendAKnob);
    setupKnob (sendBKnob, 0.0, 1.0, 0.01);
    sendBKnob.onValueChange = [this] { svc.engine.masterSendB = sendBKnob.getValue(); };
    addAndMakeVisible (sendBKnob);
    for (auto* btn : { &sendADestBtn, &sendBDestBtn })
    {
        stylePlateButton (*btn, juce::Colour (0xff1d1d21), goldText(), goldText());
        btn->setTooltip ("Choose where this master send goes");
        addAndMakeVisible (*btn);
    }
    sendADestBtn.onClick = [this] { showMasterSendDestMenu (true); };
    sendBDestBtn.onClick = [this] { showMasterSendDestMenu (false); };

    fader.setSliderStyle (juce::Slider::LinearVertical);
    fader.setRange (-60.0, 6.0, 0.1);
    fader.setSkewFactorFromMidPoint (-10.0);
    fader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    fader.setDoubleClickReturnValue (true, 0.0);
    fader.onValueChange = [this] { svc.engine.masterFaderDb = fader.getValue(); readout.refresh(); };
    addAndMakeVisible (fader);

    readout.getDb = [this] { return svc.engine.masterFaderDb.load(); };
    readout.setDb = [this] (double db)
    {
        svc.engine.masterFaderDb = juce::jlimit (-60.0, 6.0, db);
        fader.setValue (db, juce::dontSendNotification);
        readout.refresh();
    };
    addAndMakeVisible (readout);

    outputCaption.setText (juce::String::fromUTF8 ("OUTPUT \u2192 YOUR DAW"), juce::dontSendNotification);
    outputCaption.setFont (boldFont (10.0f));
    outputCaption.setColour (juce::Label::textColourId, juce::Colour (0xff4a3205));
    outputCaption.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (outputCaption);
    outputSelector.addItem ("APOLLO VIRTUAL 1/2", 5);   // pair index 4 (+1 for combo id)
    outputSelector.addItem ("MAIN OUT 1/2", 1);
    outputSelector.addItem ("OUT 3/4", 3);
    outputSelector.addItem ("OUT 7/8", 7);
    outputSelector.onChange = [this]
    {
        svc.engine.masterOutputChannelPair = outputSelector.getSelectedId() - 1;
    };
    addAndMakeVisible (outputSelector);

    takeLogHeading.setFont (boldFont (12.0f));
    takeLogHeading.setColour (juce::Label::textColourId, goldText());
    takeLogHeading.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (takeLogHeading);

    stylePlateButton (talkBtn, gold(), juce::Colour (0xff2a1e05), juce::Colour (0xff2a1e05));
    talkBtn.setColour (juce::TextButton::buttonOnColourId, goldLight());
    talkBtn.onStateChange = [this] { svc.talkbackActive = talkBtn.isDown(); };
    addAndMakeVisible (talkBtn);

    footLabel.setText ("STEREO BUS OUT", juce::dontSendNotification);
    footLabel.setFont (boldFont (10.5f));
    footLabel.setColour (juce::Label::textColourId, juce::Colour (0xff4a3205));
    footLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (footLabel);

    refreshFromEngine();
    startTimerHz (30);
}

MasterComponent::~MasterComponent() { stopTimer(); }

void MasterComponent::syncToggleStates()
{
    monoBtn.setToggleState (svc.engine.monitorMono.load(), juce::dontSendNotification);
    dimBtn.setToggleState (svc.engine.monitorDim.load(), juce::dontSendNotification);
    const auto mode = svc.engine.soloMode.load();
    sipBtn.setToggleState (mode == SoloMode::SoloInPlace, juce::dontSendNotification);
    aflBtn.setToggleState (mode == SoloMode::AFL, juce::dontSendNotification);
    pflBtn.setToggleState (mode == SoloMode::PFL, juce::dontSendNotification);
    const int overs = svc.engine.masterOverCount.load();
    clipBtn.setButtonText (overs > 0 ? juce::String::fromUTF8 ("CLIP \u00D7") + juce::String (overs) + juce::String::fromUTF8 (" \u2014 TAP TO CLEAR") : juce::String::fromUTF8 ("CLIP \u00B7 CLEAR"));
    clipBtn.setToggleState (svc.engine.masterClipFlag.load(), juce::dontSendNotification);
    monChip.setText (svc.fullChainInMonitor ? juce::String::fromUTF8 ("MON \u00B7 FULL CHAIN") : juce::String::fromUTF8 ("MON \u00B7 LIVE CHAIN"),
                     juce::dontSendNotification);
    const bool printing = svc.isPrinting != nullptr && svc.isPrinting();
    printChipBtn.setToggleState (printing, juce::dontSendNotification);
    printChipBtn.setButtonText (printing ? juce::String::fromUTF8 ("PRINTING\u2026 TAP TO STOP") : juce::String::fromUTF8 ("PRINT \u00B7 WET + DRY"));
}

juce::String MasterComponent::masterSendDestText (bool isA) const
{
    const int dest = isA ? svc.engine.masterSendADest.load() : svc.engine.masterSendBDest.load();
    return (isA ? "A" : "B") + juce::String::fromUTF8 (" \u2192 ")
         + (dest == (int) SendDest::Virtual ? "VIRTUAL" : "CUE MIX");
}

void MasterComponent::refreshSendDestLabels()
{
    sendADestBtn.setButtonText (masterSendDestText (true));
    sendBDestBtn.setButtonText (masterSendDestText (false));
}

juce::PopupMenu MasterComponent::buildMasterSendDestMenu (bool isA)
{
    // Menu construction split out verbatim (2026-12-09 audit) so the bench
    // can enumerate exactly what a user's click would offer.
    const int cur = isA ? svc.engine.masterSendADest.load() : svc.engine.masterSendBDest.load();
    juce::PopupMenu menu;
    menu.addItem (1, "CUE MIX", true, cur == (int) SendDest::Cue);
    menu.addItem (2, "VIRTUAL 1/2 (TO YOUR DAW)", true, cur == (int) SendDest::Virtual);
    menu.addItem (90, juce::String::fromUTF8 ("BUS \u2014 THE MASTER FEEDS EVERY BUS, THIS WOULD LOOP"), false, false);
    return menu;
}

void MasterComponent::showMasterSendDestMenu (bool isA)
{
    auto menu = buildMasterSendDestMenu (isA);
    auto& target = isA ? sendADestBtn : sendBDestBtn;
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
        [this, isA] (int result)
        {
            if (result == 1)      { if (isA) svc.engine.masterSendADest = (int) SendDest::Cue;     else svc.engine.masterSendBDest = (int) SendDest::Cue; }
            else if (result == 2) { if (isA) svc.engine.masterSendADest = (int) SendDest::Virtual; else svc.engine.masterSendBDest = (int) SendDest::Virtual; }
            else return;
            refreshSendDestLabels();
        });
}

void MasterComponent::refreshFromEngine()
{
    fader.setValue (svc.engine.masterFaderDb.load(), juce::dontSendNotification);
    sendAKnob.setValue (svc.engine.masterSendA.load(), juce::dontSendNotification);
    sendBKnob.setValue (svc.engine.masterSendB.load(), juce::dontSendNotification);
    refreshSendDestLabels();
    outputSelector.setSelectedId (svc.engine.masterOutputChannelPair.load() + 1, juce::dontSendNotification);
    syncToggleStates();
    readout.refresh();
    repaint();
}

void MasterComponent::timerCallback()
{
    displayPeakL = juce::jmax ((float) svc.engine.masterPeakL.load(), displayPeakL * 0.86f);
    displayPeakR = juce::jmax ((float) svc.engine.masterPeakR.load(), displayPeakR * 0.86f);
    repaint (meterAreaL); repaint (meterAreaR);
    readout.refresh();
    if ((int) svc.printEngine.getTakeLog().size() != lastTakeCount)
    {
        lastTakeCount = (int) svc.printEngine.getTakeLog().size();
        repaint (takeLogArea);
    }
    if ((++slowTick % 5) == 0) syncToggleStates();
}

void MasterComponent::drawTakeLog (juce::Graphics& g)
{
    auto area = takeLogArea;
    g.setColour (juce::Colour (0xff141416));
    g.fillRoundedRectangle (area.toFloat(), 4.0f);
    g.setColour (gold().withAlpha (0.4f));
    g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 4.0f, 1.0f);

    const auto& log = svc.printEngine.getTakeLog();
    auto rows = area.reduced (8, 6);
    if (log.empty())
    {
        g.setColour (dimText());
        g.setFont (plainFont (11.0f));
        g.drawFittedText (juce::String::fromUTF8 ("No takes printed yet \u2014 press PRINT to print a take (wet + dry)."),
                          rows, juce::Justification::centredTop, 3);
    }
    else
    {
        g.setFont (plainFont (10.5f));
        const int maxRows = juce::jmin (6, (int) log.size());
        for (int i = 0; i < maxRows; ++i)
        {
            const auto& rec = log[log.size() - 1 - (size_t) i];
            auto row = rows.removeFromTop (17);
            // timeIso is ISO-8601 ("2026-12-09T10:02:00.000Z"): HH:MM is chars 11..15.
            const juce::String hhmm = rec.timeIso.length() >= 16 ? rec.timeIso.substring (11, 16)
                                                                 : rec.timeIso;
            juce::String line = hhmm + juce::String::fromUTF8 (" \u00B7 ") + rec.wetFileName + juce::String::fromUTF8 (" \u00B7 ")
                                + rec.dryFileName + juce::String::fromUTF8 (" \u00B7 ") + rec.templateName;
            if (rec.overrunBlocks > 0) line += juce::String::fromUTF8 (" \u00B7 OVERRUN \u2014 CHECK TAKE");
            g.setColour (rec.overrunBlocks > 0 ? ledRed() : creamText().withAlpha (0.92f));
            g.drawFittedText (line, row, juce::Justification::centredLeft, 1);
        }
    }
    if (svc.printEngine.hasWarning())
    {
        g.setColour (ledRed());
        g.setFont (boldFont (10.5f));
        g.drawFittedText (juce::String::fromUTF8 ("PRINT WARNING: the disk could not keep up \u2014 see the take log."),
                          area.reduced (8, 4).removeFromBottom (16), juce::Justification::centred, 1);
    }
}

void MasterComponent::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    drawBrushedPanel (g, bounds, goldPanel(), 7.0f);
    drawCornerScrews (g, bounds);

    // L / R captions over the twin meters
    g.setColour (juce::Colour (0xff4a3205));
    g.setFont (boldFont (11.0f));
    g.drawFittedText ("L", meterAreaL.withHeight (14).translated (0, -16), juce::Justification::centred, 1);
    g.drawFittedText ("R", meterAreaR.withHeight (14).translated (0, -16), juce::Justification::centred, 1);

    drawLedMeter (g, meterAreaL.toFloat(), displayPeakL <= 0.000001f ? -60.0f : (float) gainToDb (displayPeakL));
    drawLedMeter (g, meterAreaR.toFloat(), displayPeakR <= 0.000001f ? -60.0f : (float) gainToDb (displayPeakR));

    drawTakeLog (g);
}

void MasterComponent::resized()
{
    auto area = getLocalBounds().reduced (8, 8);
    titleSmall.setBounds (area.removeFromTop (13));
    titleBig.setBounds (area.removeFromTop (26));
    area.removeFromTop (4);
    auto chips = area.removeFromTop (24);
    printChipBtn.setBounds (chips.removeFromLeft (chips.getWidth() / 2 - 2));
    chips.removeFromLeft (4);
    monChip.setBounds (chips);
    area.removeFromTop (5);
    auto md = area.removeFromTop (25);
    monoBtn.setBounds (md.removeFromLeft (md.getWidth() / 2 - 2));
    md.removeFromLeft (4);
    dimBtn.setBounds (md);
    area.removeFromTop (4);
    soloCaption.setBounds (area.removeFromTop (11));
    auto seg = area.removeFromTop (21);
    {
        const int w = seg.getWidth() / 3;
        sipBtn.setBounds (seg.removeFromLeft (w));
        aflBtn.setBounds (seg.removeFromLeft (w));
        pflBtn.setBounds (seg);
    }
    area.removeFromTop (4);
    clipBtn.setBounds (area.removeFromTop (21));
    area.removeFromTop (5);
    sendCaption.setBounds (area.removeFromTop (11));
    {
        auto sends = area.removeFromTop (52);
        auto a = sends.removeFromLeft (sends.getWidth() / 2 - 2);
        sends.removeFromLeft (4);
        sendAKnob.setBounds (a.removeFromTop (36).withSizeKeepingCentre (36, 36));
        a.removeFromTop (2);
        sendADestBtn.setBounds (a);
        sendBKnob.setBounds (sends.removeFromTop (36).withSizeKeepingCentre (36, 36));
        sends.removeFromTop (2);
        sendBDestBtn.setBounds (sends);
    }
    area.removeFromTop (6);

    // bottom block
    auto bottom = getLocalBounds().reduced (8, 8);
    footLabel.setBounds (bottom.removeFromBottom (14));
    bottom.removeFromBottom (3);
    talkBtn.setBounds (bottom.removeFromBottom (32));
    bottom.removeFromBottom (5);
    takeLogArea = bottom.removeFromBottom (118);
    takeLogHeading.setBounds (bottom.removeFromBottom (16));
    bottom.removeFromBottom (2);
    outputSelector.setBounds (bottom.removeFromBottom (24));
    outputCaption.setBounds (bottom.removeFromBottom (13));
    bottom.removeFromBottom (4);
    readout.setBounds (bottom.removeFromBottom (23).withSizeKeepingCentre (84, 23));

    // middle: twin meters either side of the master fader
    auto mid = juce::Rectangle<int> (area.getX(), area.getY() + 16,
                                     area.getWidth(), readout.getY() - (area.getY() + 16) - 4);
    const int centreX = mid.getCentreX();
    fader.setBounds (juce::Rectangle<int> (centreX - 22, mid.getY(), 44, mid.getHeight()));
    meterAreaL = juce::Rectangle<int> (centreX - 62, mid.getY(), 17, mid.getHeight());
    meterAreaR = juce::Rectangle<int> (centreX + 45, mid.getY(), 17, mid.getHeight());
}
