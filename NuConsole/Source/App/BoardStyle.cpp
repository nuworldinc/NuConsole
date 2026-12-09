#include "BoardStyle.h"

namespace ncstyle
{

juce::Font boldFont (float height)
{
    return juce::Font (juce::FontOptions (height, juce::Font::bold));
}
juce::Font plainFont (float height)
{
    return juce::Font (juce::FontOptions (height, juce::Font::plain));
}

float brushHash (int y)
{
    // stable pseudo-random in 0..1 from the row index
    const float s = std::sin ((float) y * 127.1f) * 43758.5453f;
    return s - std::floor (s);
}

void drawBrushedPanel (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour base, float cornerRadius)
{
    juce::ColourGradient grad (base.brighter (0.16f), area.getX(), area.getY(),
                               base.darker (0.28f), area.getX(), area.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (area, cornerRadius);

    // fine horizontal brush lines
    g.saveState();
    juce::Path clip; clip.addRoundedRectangle (area, cornerRadius);
    g.reduceClipRegion (clip);
    for (int y = (int) area.getY(); y < (int) area.getBottom(); y += 2)
    {
        const float h = brushHash (y);
        g.setColour (juce::Colours::white.withAlpha (0.006f + 0.010f * h));
        g.drawHorizontalLine (y, area.getX(), area.getRight());
        if (h > 0.82f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.05f));
            g.drawHorizontalLine (y + 1, area.getX(), area.getRight());
        }
    }
    g.restoreState();

    // seam light on the top edge, shadow on the bottom edge
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawLine (area.getX() + cornerRadius, area.getY() + 0.5f, area.getRight() - cornerRadius, area.getY() + 0.5f, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawRoundedRectangle (area.reduced (0.5f), cornerRadius, 1.0f);
}

void drawChassis (juce::Graphics& g, juce::Rectangle<float> area)
{
    juce::ColourGradient goldGrad (goldLight(), area.getX(), area.getY(),
                                   gold().darker (0.35f), area.getX(), area.getBottom(), false);
    g.setGradientFill (goldGrad);
    g.fillRoundedRectangle (area, 10.0f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawRoundedRectangle (area.reduced (1.0f), 10.0f, 2.0f);
}

void drawScrew (juce::Graphics& g, float cx, float cy, float radius)
{
    juce::ColourGradient grad (juce::Colour (0xffe8c96a), cx - radius, cy - radius,
                               juce::Colour (0xff7d5f16), cx + radius, cy + radius, false);
    g.setGradientFill (grad);
    g.fillEllipse (cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawEllipse (cx - radius, cy - radius, radius * 2.0f, radius * 2.0f, 1.0f);
    // cross slot
    g.setColour (juce::Colours::black.withAlpha (0.65f));
    const float s = radius * 0.62f;
    g.drawLine (cx - s, cy, cx + s, cy, 1.6f);
    g.drawLine (cx, cy - s, cx, cy + s, 1.6f);
}

void drawCornerScrews (juce::Graphics& g, juce::Rectangle<float> area, float inset)
{
    drawScrew (g, area.getX() + inset, area.getY() + inset);
    drawScrew (g, area.getRight() - inset, area.getY() + inset);
    drawScrew (g, area.getX() + inset, area.getBottom() - inset);
    drawScrew (g, area.getRight() - inset, area.getBottom() - inset);
}

void drawMetalPlate (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour base)
{
    juce::ColourGradient grad (base.brighter (0.35f), area.getX(), area.getY(),
                               base.darker (0.30f), area.getX(), area.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (area, 4.0f);
    for (int y = (int) area.getY(); y < (int) area.getBottom(); y += 2)
    {
        g.setColour (juce::Colours::white.withAlpha (0.02f + 0.025f * brushHash (y + 31)));
        g.drawHorizontalLine (y, area.getX(), area.getRight());
    }
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (area.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.18f));
    g.drawLine (area.getX() + 4.0f, area.getY() + 1.0f, area.getRight() - 4.0f, area.getY() + 1.0f, 1.0f);
}

void drawLedMeter (juce::Graphics& g, juce::Rectangle<float> area, float levelDb, int segments)
{
    g.setColour (juce::Colour (0xff0b0d0b));
    g.fillRoundedRectangle (area, 3.0f);
    if (area.getHeight() < 10.0f || segments < 2) return;
    const float segGap = 2.0f;
    const float segH = (area.getHeight() - segGap * (float) (segments - 1)) / (float) segments;
    for (int i = 0; i < segments; ++i)
    {
        // i = 0 at the bottom. Segment thresholds spread -48..0 dB.
        const float segDb = -48.0f + (48.0f * (float) i) / (float) (segments - 1);
        const float y = area.getBottom() - (float) (i + 1) * segH - (float) i * segGap;
        juce::Rectangle<float> seg (area.getX() + 1.5f, y, area.getWidth() - 3.0f, segH);
        juce::Colour c = segDb < -9.0f ? ledGreen() : (segDb < -3.0f ? ledYellow() : ledRed());
        if (levelDb >= segDb)
        {
            g.setColour (c);
            g.fillRoundedRectangle (seg, 1.5f);
            g.setColour (c.brighter (0.6f).withAlpha (0.35f));
            g.fillRoundedRectangle (seg.expanded (1.5f, 1.0f), 2.0f);
        }
        else
        {
            g.setColour (c.withAlpha (0.13f));
            g.fillRoundedRectangle (seg, 1.5f);
        }
    }
}

void drawPadlock (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
{
    g.setColour (colour);
    auto body = area.withSizeKeepingCentre (area.getWidth() * 0.78f, area.getHeight() * 0.52f)
                    .withY (area.getBottom() - area.getHeight() * 0.58f);
    g.fillRoundedRectangle (body, 2.0f);
    auto shackle = juce::Rectangle<float> (area.getCentreX() - area.getWidth() * 0.24f,
                                           area.getY() + area.getHeight() * 0.06f,
                                           area.getWidth() * 0.48f, area.getHeight() * 0.5f);
    g.drawRoundedRectangle (shackle, shackle.getWidth() * 0.5f, 2.2f);
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.fillEllipse (area.getCentreX() - 1.6f, body.getCentreY() - 3.4f, 3.2f, 3.2f);
    g.fillRect (area.getCentreX() - 1.1f, body.getCentreY() - 1.0f, 2.2f, 4.4f);
}

void drawPulseLine (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
{
    juce::Path p;
    const float y = area.getCentreY();
    const float w = area.getWidth();
    p.startNewSubPath (area.getX(), y);
    p.lineTo (area.getX() + w * 0.30f, y);
    p.lineTo (area.getX() + w * 0.40f, y - area.getHeight() * 0.16f);
    p.lineTo (area.getX() + w * 0.50f, y + area.getHeight() * 0.42f);
    p.lineTo (area.getX() + w * 0.60f, y - area.getHeight() * 0.46f);
    p.lineTo (area.getX() + w * 0.68f, y);
    p.lineTo (area.getRight(), y);
    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawArmrest (juce::Graphics& g, juce::Rectangle<float> area)
{
    juce::ColourGradient grad (juce::Colour (0xff2b2b2e), area.getX(), area.getY(),
                               juce::Colour (0xff060607), area.getX(), area.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (area, area.getHeight() * 0.32f);
    g.setColour (juce::Colours::white.withAlpha (0.13f));
    g.drawLine (area.getX() + 10.0f, area.getY() + 2.0f, area.getRight() - 10.0f, area.getY() + 2.0f, 1.5f);
    // stitching
    g.setColour (gold().withAlpha (0.4f));
    const float sy = area.getBottom() - 5.0f;
    for (float x = area.getX() + 14.0f; x < area.getRight() - 14.0f; x += 11.0f)
        g.drawLine (x, sy, x + 5.0f, sy, 1.2f);
}

} // namespace ncstyle

//==============================================================================
BoardLookAndFeel::BoardLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, ncstyle::creamText());
    setColour (juce::Slider::textBoxBackgroundColourId, ncstyle::lcdBg());
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff17171a));
    setColour (juce::ComboBox::textColourId, ncstyle::creamText());
    setColour (juce::ComboBox::outlineColourId, ncstyle::gold().withAlpha (0.45f));
    setColour (juce::ComboBox::arrowColourId, ncstyle::goldText());
    setColour (juce::TextEditor::backgroundColourId, ncstyle::lcdBg());
    setColour (juce::TextEditor::textColourId, ncstyle::creamText());
    setColour (juce::TextEditor::highlightColourId, ncstyle::gold().withAlpha (0.4f));
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1c1c20));
    setColour (juce::PopupMenu::textColourId, ncstyle::creamText());
    setColour (juce::PopupMenu::highlightedBackgroundColourId, ncstyle::gold().withAlpha (0.35f));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
}

void BoardLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                         float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                                         juce::Slider& slider)
{
    const float radius = (float) juce::jmin (width, height) * 0.5f - 2.0f;
    const float cx = (float) x + (float) width * 0.5f;
    const float cy = (float) y + (float) height * 0.5f;
    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

    // A disabled rotary is a LOCKED control (SB-2 fix round): it must read
    // locked, so it is drawn in the same flat greys as the locked +48V disc —
    // never gold showing through a translucent wash, which read as live.
    const bool locked = ! slider.isEnabled();
    const juce::Colour rimHi  = locked ? juce::Colour (0xff8b8b91) : ncstyle::goldLight();
    const juce::Colour rimLo  = locked ? juce::Colour (0xff3c3c41) : ncstyle::gold().darker (0.45f);
    const juce::Colour faceHi = locked ? juce::Colour (0xff7a7a80) : ncstyle::goldLight().brighter (0.25f);
    const juce::Colour faceLo = locked ? juce::Colour (0xff4a4a4f) : ncstyle::gold().darker (0.15f);

    // drop shadow + machined rim
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillEllipse (cx - radius, cy - radius + 2.0f, radius * 2.0f, radius * 2.0f);
    juce::ColourGradient rim (rimHi, cx - radius, cy - radius,
                              rimLo, cx + radius, cy + radius, false);
    g.setGradientFill (rim);
    g.fillEllipse (cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);

    // knurl ticks around the rim
    g.setColour (juce::Colours::black.withAlpha (0.28f));
    for (int i = 0; i < 24; ++i)
    {
        const float a = (float) i / 24.0f * juce::MathConstants<float>::twoPi;
        juce::Line<float> tick (cx + std::cos (a) * (radius - 1.0f), cy + std::sin (a) * (radius - 1.0f),
                                cx + std::cos (a) * (radius - 4.0f), cy + std::sin (a) * (radius - 4.0f));
        g.drawLine (tick, 1.0f);
    }

    // face
    const float fr = radius * 0.78f;
    juce::ColourGradient face (faceHi, cx - fr, cy - fr,
                               faceLo, cx + fr, cy + fr, false);
    g.setGradientFill (face);
    g.fillEllipse (cx - fr, cy - fr, fr * 2.0f, fr * 2.0f);
    g.setColour (juce::Colours::white.withAlpha (locked ? 0.08f : 0.20f));
    g.fillEllipse (cx - fr * 0.62f, cy - fr * 0.72f, fr * 0.9f, fr * 0.5f);

    // pointer
    juce::Path pointer;
    const float pl = fr * 0.92f;
    pointer.addRectangle (-1.8f, -pl, 3.6f, pl * 0.52f);
    g.setColour (locked ? juce::Colour (0xffc9c9ce) : juce::Colour (0xff2a1e05));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (cx, cy));
}

void BoardLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                         float sliderPos, float, float,
                                         juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearVertical)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0, 0, style, slider);
        return;
    }
    // A disabled fader (X-off strip) is drawn IN its off state — same track
    // and cap shapes, off-state colours — never covered by a grey slab
    // (fix round 2026-12-09, Nia Item 3 / Polish Rule).
    const bool enabled = slider.isEnabled();
    // recessed track
    const float trackW = 7.0f;
    const float cx = (float) x + (float) width * 0.5f;
    juce::Rectangle<float> track (cx - trackW * 0.5f, (float) y + 6.0f, trackW, (float) height - 12.0f);
    g.setColour (juce::Colour (0xff0a0a0c));
    g.fillRoundedRectangle (track, 3.0f);
    g.setColour (juce::Colours::white.withAlpha (enabled ? 0.10f : 0.05f));
    g.drawLine (track.getX(), track.getY(), track.getX(), track.getBottom(), 1.0f);
    // centre line glow below the cap
    g.setColour (enabled ? ncstyle::gold().withAlpha (0.25f)
                         : juce::Colour (0xff55555a).withAlpha (0.35f));
    g.fillRect (cx - 0.75f, sliderPos, 1.5f, track.getBottom() - sliderPos);

    // brass cap: chunky, machined, with a white position line. Off state:
    // the same machined cap in the locked-control greys of the rotary knobs.
    const float capW = juce::jmin ((float) width - 2.0f, 46.0f);
    const float capH = 21.0f;
    juce::Rectangle<float> cap (cx - capW * 0.5f, sliderPos - capH * 0.5f, capW, capH);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (cap.translated (0.0f, 2.0f), 3.0f);
    juce::ColourGradient capGrad (enabled ? ncstyle::goldLight() : juce::Colour (0xff7d7d83), cap.getX(), cap.getY(),
                                  enabled ? ncstyle::gold().darker (0.4f) : juce::Colour (0xff35353a),
                                  cap.getX(), cap.getBottom(), false);
    g.setGradientFill (capGrad);
    g.fillRoundedRectangle (cap, 3.0f);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    for (float gy = cap.getY() + 4.0f; gy < cap.getBottom() - 3.0f; gy += 3.5f)
        g.drawLine (cap.getX() + 3.0f, gy, cap.getRight() - 3.0f, gy, 0.8f);
    g.setColour (enabled ? juce::Colours::white : juce::Colour (0xffa9a9ae));
    g.fillRect (cap.getX() + 1.5f, cap.getCentreY() - 1.0f, capW - 3.0f, 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawRoundedRectangle (cap.reduced (0.5f), 3.0f, 1.0f);
}

void BoardLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                             const juce::Colour& backgroundColour,
                                             bool highlighted, bool down)
{
    auto area = button.getLocalBounds().toFloat().reduced (0.5f);
    const float r = 4.0f;
    juce::Colour base = backgroundColour;
    if (down) base = base.darker (0.25f);
    juce::ColourGradient grad (base.brighter (highlighted ? 0.22f : 0.10f), area.getX(), area.getY(),
                               base.darker (0.30f), area.getX(), area.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (area, r);
    g.setColour (juce::Colours::white.withAlpha (0.14f));
    g.drawLine (area.getX() + r, area.getY() + 1.0f, area.getRight() - r, area.getY() + 1.0f, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (area, r, 1.0f);
}

void BoardLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    auto font = getTextButtonFont (button, button.getHeight());
    g.setFont (font);
    g.setColour (button.findColour (button.getToggleState() ? juce::TextButton::textColourOnId
                                                            : juce::TextButton::textColourOffId));
    const int yIndent = juce::jmin (4, button.proportionOfHeight (0.3f));
    const int cornerSize = juce::jmin (button.getHeight(), button.getWidth()) / 2;
    const int fontHeight = juce::roundToInt (font.getHeight() * 0.6f);
    const int leftIndent = juce::jmin (fontHeight, 2 + cornerSize / (button.isConnectedOnLeft() ? 4 : 2));
    const int rightIndent = juce::jmin (fontHeight, 2 + cornerSize / (button.isConnectedOnRight() ? 4 : 2));
    const int textWidth = button.getWidth() - leftIndent - rightIndent;
    if (textWidth > 0)
        g.drawFittedText (button.getButtonText(), leftIndent, yIndent, textWidth,
                          button.getHeight() - yIndent * 2, juce::Justification::centred, 2);
}

juce::Font BoardLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return ncstyle::boldFont (juce::jmin (15.0f, (float) buttonHeight * 0.55f));
}

void BoardLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                                     int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox& box)
{
    // A disabled chooser (X-off strip) draws in off-state colours too, so
    // no selector can stay at live brightness on a dead strip.
    const bool boxEnabled = box.isEnabled();
    auto dimmed = [boxEnabled] (juce::Colour c)
    {
        return boxEnabled ? c : c.interpolatedWith (juce::Colour (0xff232327), 0.72f);
    };
    juce::Rectangle<int> boxBounds (0, 0, width, height);
    g.setColour (dimmed (box.findColour (juce::ComboBox::backgroundColourId)));
    g.fillRoundedRectangle (boxBounds.toFloat(), 4.0f);
    g.setColour (dimmed (box.findColour (juce::ComboBox::outlineColourId)));
    g.drawRoundedRectangle (boxBounds.toFloat().reduced (0.5f), 4.0f, 1.0f);
    juce::Rectangle<int> arrowZone (buttonX, buttonY, buttonW, buttonH);
    juce::Path path;
    path.startNewSubPath ((float) arrowZone.getX() + 3.0f, (float) arrowZone.getCentreY() - 2.0f);
    path.lineTo ((float) arrowZone.getCentreX(), (float) arrowZone.getCentreY() + 3.0f);
    path.lineTo ((float) arrowZone.getRight() - 3.0f, (float) arrowZone.getCentreY() - 2.0f);
    g.setColour (dimmed (box.findColour (juce::ComboBox::arrowColourId)).withAlpha (isButtonDown ? 0.6f : 1.0f));
    g.strokePath (path, juce::PathStrokeType (2.0f));
}

juce::Font BoardLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return ncstyle::boldFont (juce::jmin (14.0f, (float) box.getHeight() * 0.55f));
}

void BoardLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (6, 1, box.getWidth() - 20, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
    label.setJustificationType (juce::Justification::centred);
}

void BoardLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    g.setColour (ncstyle::gold().withAlpha (0.5f));
    g.drawRoundedRectangle (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f, 3.0f, 1.0f);
}

void BoardLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    g.setColour (editor.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (0.0f, 0.0f, (float) width, (float) height, 3.0f);
}
