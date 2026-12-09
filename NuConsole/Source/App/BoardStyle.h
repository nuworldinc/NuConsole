#pragma once
#include <JuceHeader.h>

//==============================================================================
// NuConsole board styling (Stage B).
//
// The v5 real-mixer look, drawn in code: brushed dark metal, panel seams,
// corner screws, gold chassis trim, brass hardware, LED meters. Every label
// on the face is real text set by real components — nothing is painted into
// a texture, so no label can go soft or garbled (Victor's verdict, Addendum 5).
//==============================================================================

namespace ncstyle
{
    // --- palette (tints are numbers, set precisely — Addendum 4B nit closed here)
    inline juce::Colour panelDark()    { return juce::Colour (0xff26262b); }
    inline juce::Colour panelMid()     { return juce::Colour (0xff333339); }
    inline juce::Colour panelLight()   { return juce::Colour (0xff45454d); }
    inline juce::Colour plateSilver()  { return juce::Colour (0xff8f9296); }
    inline juce::Colour gold()         { return juce::Colour (0xffc9a227); }
    inline juce::Colour goldLight()    { return juce::Colour (0xfff0d488); }
    inline juce::Colour goldText()     { return juce::Colour (0xffe9c766); }
    inline juce::Colour goldPanel()    { return juce::Colour (0xffa37f35); }  // master module body
    inline juce::Colour goldStrip()    { return juce::Colour (0xff8f6f2e); }  // virtual-pair body tint (CH4+CH5)
    inline juce::Colour creamText()    { return juce::Colour (0xfff5ead0); }
    inline juce::Colour dimText()      { return juce::Colour (0xffb3a888); }
    inline juce::Colour ledGreen()     { return juce::Colour (0xff3dff5e); }
    inline juce::Colour ledYellow()    { return juce::Colour (0xffffd23f); }
    inline juce::Colour ledRed()       { return juce::Colour (0xffff4038); }
    inline juce::Colour amber()        { return juce::Colour (0xffffa726); }
    inline juce::Colour lcdBg()        { return juce::Colour (0xff0a0f0a); }
    inline juce::Colour lcdGreen()     { return juce::Colour (0xff52ff7a); }

    juce::Font boldFont (float height);
    juce::Font plainFont (float height);

    // Deterministic brush-line hash so the brushed metal is stable per paint.
    float brushHash (int y);

    // A brushed-metal panel with a soft top light and a darker foot.
    void drawBrushedPanel (juce::Graphics& g, juce::Rectangle<float> area,
                           juce::Colour base, float cornerRadius = 6.0f);

    // Gold chassis frame around the whole board.
    void drawChassis (juce::Graphics& g, juce::Rectangle<float> area);

    // One corner screw (brass, cross slot) centred at (cx, cy).
    void drawScrew (juce::Graphics& g, float cx, float cy, float radius = 5.0f);
    void drawCornerScrews (juce::Graphics& g, juce::Rectangle<float> area, float inset = 9.0f);

    // Engraved metal name plate (silver or gold fill, dark lettering drawn by caller).
    void drawMetalPlate (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour base);

    // Segmented LED meter, vertical. levelDb in dBFS (<= -60 = dark).
    // Returns nothing; clip segment is the caller's separate light.
    void drawLedMeter (juce::Graphics& g, juce::Rectangle<float> area, float levelDb,
                       int segments = 24);

    // Small padlock glyph (interface locked state), grey.
    void drawPadlock (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour);

    // The gold pulse/heartbeat line used beside the wordmark.
    void drawPulseLine (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour);

    // Padded black armrest bar along the board's bottom edge.
    void drawArmrest (juce::Graphics& g, juce::Rectangle<float> area);
}

//==============================================================================
// Look & feel: machined gold rotary knobs, long-throw faders with brass caps,
// board buttons.
//==============================================================================
class BoardLookAndFeel : public juce::LookAndFeel_V4
{
public:
    BoardLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
};

//==============================================================================
// Small shared text helpers for the fader readout (Addendum 6). Used by the
// UI and by the headless tests, so the typed-value path is test-covered.
//==============================================================================
namespace ncreadout
{
    // "-3.2 dB" / "0.0 dB" / "-inf dB" at the -60 floor.
    inline juce::String formatDb (double db)
    {
        if (db <= -59.95) return "-inf dB";
        return juce::String (db, 1) + " dB";
    }
    // Parse a typed readout value: accepts "-3.2", "-3.2 dB", "3", "+2.5".
    // Returns false when the text is not a number.
    inline bool parseDb (const juce::String& text, double& dbOut)
    {
        auto t = text.trim().removeCharacters ("dB").trim();
        if (t.isEmpty() || ! t.containsOnly ("0123456789.+-")) return false;
        dbOut = juce::jlimit (-60.0, 6.0, t.getDoubleValue());
        return true;
    }
    // CPU chip display value (SB-1 fix round): the engine's load figure is a
    // fraction of the real-time budget, so the DISPLAY saturates at 100%
    // like every real meter — the measurement itself stays real and unscaled
    // (an over-budget engine reads a pinned 100% in the red zone, never a
    // painted low number and never an impossible 285%).
    inline double clampCpuPercent (double percent)
    {
        return percent < 0.0 ? 0.0 : (percent > 100.0 ? 100.0 : percent);
    }
    // Pan/balance readout: "L8" / "R12" / "CENTER" on the 50-step board scale.
    inline juce::String formatPan (double pan)
    {
        const int steps = (int) std::round (std::abs (pan) * 50.0);
        if (steps < 1) return "CENTER";
        return (pan < 0.0 ? "L" : "R") + juce::String (steps);
    }
}
