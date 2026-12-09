#pragma once
#include <JuceHeader.h>
#include "BoardStyle.h"
#include "AppServices.h"

//==============================================================================
// Stage B board components: insert slot, fader readout, the locked interface
// cluster, one channel strip, and the stereo master section. All controls
// are wired straight to the Stage A engine through ConsoleServices.
//==============================================================================

// --- one insert slot plate ---------------------------------------------------
class SlotButton : public juce::Component
{
public:
    std::function<void()> onMainClick;
    std::function<void()> onBypassToggle;

    void refresh (const InsertSlot& slot);
    void setStripDisabled (bool off) { stripOff = off; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    SlotState state = SlotState::Empty;
    bool bypassed = false;
    bool stripOff = false;   // whole-strip X-off: paint in off-state colours
    juce::String title, sub;
    bool showBypassZone() const { return state == SlotState::Loaded; }
};

// --- the Addendum 6 digital fader readout ------------------------------------
class FaderReadout : public juce::Component, private juce::TextEditor::Listener
{
public:
    FaderReadout();
    std::function<double()> getDb;
    std::function<void (double)> setDb;

    void refresh();
    void setOffState (bool off);   // X-off strip: dim LCD text + frame, not bright green
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::Label label;
    bool offState = false;
    std::unique_ptr<juce::TextEditor> editor;
    bool editing = false;
    void beginEdit();
    void endEdit (bool apply);
    void textEditorReturnKeyPressed (juce::TextEditor&) override { endEdit (true); }
    void textEditorEscapeKeyPressed (juce::TextEditor&) override { endEdit (false); }
    void textEditorFocusLost (juce::TextEditor&) override
    {
        // Deleting the editor inside its own focus callback is unsafe;
        // commit on the next message-loop turn instead.
        juce::Component::SafePointer<FaderReadout> safe (this);
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr && safe->editing) safe->endEdit (true); });
    }
};

// --- the interface cluster, LOCKED state (P1: no control door is wired) ------
class InterfaceClusterComponent : public juce::Component
{
public:
    InterfaceClusterComponent();
    void setStripDisabled (bool off) { stripOff = off; repaint(); }
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    juce::Slider gainKnob;   // disabled on purpose: greyed, with padlocks
    bool stripOff = false;   // whole-strip X-off: plate + notes in off-state colours
};

// --- one channel strip ---------------------------------------------------------
enum class StripKind { Input, Playback, Virtual, Cue, Bus };

class StripComponent : public juce::Component, private juce::Timer
{
public:
    StripComponent (ConsoleServices& services, int stripId, StripKind kind,
                    const juce::String& chLabel, const juce::String& defaultFootText);
    ~StripComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void refreshFromEngine();   // re-sync every control from the strip (after recall)
    juce::PopupMenu buildSendDestMenu (bool isA);   // public for the bench: enumerates the real send-destination menu (2026-12-09 audit)
    juce::PopupMenu buildOutputDestMenu();          // public for the bench: enumerates the real strip-output destination menu (Dec 9 pass)

private:
    ConsoleServices& svc;
    const int stripId;
    const StripKind kind;
    const juce::String chLabel, defaultFootText;
    ChannelStrip* strip() const { return svc.stripForId (stripId); }
    bool isGoldBody() const { return kind == StripKind::Virtual; }

    juce::Label nameLabel;
    juce::TextButton xBtn { "X" };   // Channel X: disable on fixed strips, remove on bus strips
    juce::Label virtualTag;
    juce::ComboBox inputSelector;
    std::unique_ptr<InterfaceClusterComponent> interfaceCluster;

    juce::Slider trimKnob;
    juce::TextButton phaseBtn { juce::String::fromUTF8 ("PHASE \u00D8") }, hpfBtn { "80 Hz HPF" };
    juce::Label frontEndCaption;

    juce::TextButton monoBtn { "MONO" }, stereoBtn { "STEREO" };
    juce::Label insertsHeading { {}, "INSERTS" };
    std::array<std::unique_ptr<SlotButton>, ChannelStrip::numInsertSlots> slotButtons;
    juce::Label printOnlyTag;

    juce::Slider panKnob;
    juce::Label panValueLabel;
    juce::Slider sendAKnob, sendBKnob;
    juce::TextButton sendADestBtn, sendBDestBtn;   // destination selector under each send knob

    juce::TextButton muteBtn { "MUTE" }, soloBtn { "SOLO" };
    juce::Slider fader;
    FaderReadout readout;
    juce::TextButton clipBtn { "CLIP" };
    juce::TextButton footBtn;

    juce::Rectangle<int> meterArea, meterAreaR, plateArea;
    float displayPeakL = 0.0f, displayPeakR = 0.0f;
    int slowTick = 4;   // first timer tick runs the slow sync

    void timerCallback() override;
    void syncToggleStates();
    void updateFootText();
    void showRouteMenu();
    void applyDisabledState();   // greys/enables every control from the strip's disabled flag (X button always stays live)
    void showSendDestMenu (bool isA);
    void refreshSendDestLabels();
    juce::String sendDestText (bool isA) const;
    float peakToDb (double peak) const { return peak <= 0.000001 ? -60.0f : (float) gainToDb (peak); }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StripComponent)
};

// --- the stereo master section -------------------------------------------------
class MasterComponent : public juce::Component, private juce::Timer
{
public:
    explicit MasterComponent (ConsoleServices& services);
    ~MasterComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void refreshFromEngine();
    juce::PopupMenu buildMasterSendDestMenu (bool isA);   // public for the bench: enumerates the real master send-destination menu (2026-12-09 audit)

private:
    ConsoleServices& svc;

    juce::Label titleSmall, titleBig;
    juce::TextButton printChipBtn { juce::String::fromUTF8 ("PRINT \u00B7 WET + DRY") };
    juce::Label monChip;
    juce::TextButton monoBtn { "MONO" }, dimBtn { juce::String::fromUTF8 ("DIM \u221220 dB") };
    juce::Label soloCaption;
    juce::TextButton sipBtn { "SIP" }, aflBtn { "AFL" }, pflBtn { "PFL" };
    juce::TextButton clipBtn;
    juce::Label sendCaption;
    juce::Slider sendAKnob, sendBKnob;
    juce::TextButton sendADestBtn, sendBDestBtn;
    juce::Slider fader;
    FaderReadout readout;
    juce::Label outputCaption;
    juce::ComboBox outputSelector;
    juce::Label takeLogHeading { {}, "TAKE LOG" };
    juce::TextButton talkBtn { juce::String::fromUTF8 ("TALK \u2192 CUE") };
    juce::Label footLabel;

    juce::Rectangle<int> meterAreaL, meterAreaR, takeLogArea;
    float displayPeakL = 0.0f, displayPeakR = 0.0f;
    int lastTakeCount = -1, slowTick = 4;

    void timerCallback() override;
    void syncToggleStates();
    void showMasterSendDestMenu (bool isA);
    void refreshSendDestLabels();
    juce::String masterSendDestText (bool isA) const;
    void drawTakeLog (juce::Graphics&);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterComponent)
};
