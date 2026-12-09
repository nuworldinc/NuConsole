#pragma once
#include <JuceHeader.h>
#include "BoardStyle.h"
#include "AppServices.h"

//==============================================================================
// Stage B full-screen views: the plug-in LIBRARY (with templates column),
// the Sound Check first-run panel, and the template save dialog. These are
// views over the running console — switching to them never stops audio.
//==============================================================================

// --- full-screen library -------------------------------------------------------
class LibraryComponent : public juce::Component, private juce::Timer
{
public:
    LibraryComponent (ConsoleServices& services, std::function<void()> onBackToMixer,
                      std::function<void()> onSaveTemplateRequested);
    ~LibraryComponent() override;

    void setTargetStrip (int stripId);
    int  getTargetStrip() const { return targetStripId; }
    void refreshLibrary();      // re-read known list + templates from disk
    juce::String getStatusMessage() const { return statusMessage; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    ConsoleServices& svc;
    std::function<void()> backToMixer, saveTemplateRequested;
    int targetStripId = 0;

    juce::TextButton backBtn { juce::String::fromUTF8 ("\u2190 BACK TO MIXER") };
    juce::Label titleLabel, subTitleLabel, loadingIntoLabel, statusLabel;
    // Console header strip, mirroring the mixer header in the approved
    // library design (wordmark + BY NU LEGACY + pulse line, captioned live
    // chips, red PRINT control) — SB-5 fix round.
    juce::Label wordmarkLabel, bylineLabel, presetChip, cpuChip, latencyChip;
    juce::Label presetCaption, cpuCaption, latencyCaption;
    juce::Rectangle<int> headerArea, pulseArea, colsArea;
    int templateContentHeight = 0;   // set by rebuildTemplateRows (SB-6)
    juce::Rectangle<int> templateArea;   // templates column below SAVE; the
    void layoutTemplateColumn();         // RECALL/DELETE anchor lives here so
                                         // a rebuild (recall/save) re-anchors
    juce::TextButton printBtn { juce::String::fromUTF8 ("PRINT \u00B7 WET + DRY") };
    juce::TextEditor searchBox;
    juce::Label searchHeading { {}, "SEARCH & FILTER" };
    juce::Label typeHeading { {}, "TYPE" }, pluginsHeading, templatesHeading { {}, "TEMPLATES" };
    std::vector<std::unique_ptr<juce::TextButton>> typeButtons;
    juce::String activeType { "ALL PLUGINS" };

    struct PluginRow : public juce::Component
    {
        juce::String name, maker, category, version, note;
        bool missing = false;
        std::unique_ptr<juce::PluginDescription> desc;   // null for missing rows
        std::function<void (PluginRow*)> onClick;
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override { if (onClick) onClick (this); }
    };
    juce::Viewport pluginViewport;
    juce::Component pluginListHolder;
    std::vector<std::unique_ptr<PluginRow>> pluginRows;

    juce::TextButton saveTemplateBtn { "+ SAVE AS TEMPLATE" };
    struct TemplateRow : public juce::Component
    {
        juce::String name, detail;
        int missingCount = 0;
        bool selected = false;
        std::function<void (TemplateRow*)> onClick;
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override { if (onClick) onClick (this); }
    };
    juce::Viewport templateViewport;
    juce::Component templateListHolder;
    std::vector<std::unique_ptr<TemplateRow>> templateRows;
    juce::String selectedTemplateName;
    juce::TextButton recallBtn { "RECALL" }, deleteBtn { "DELETE" };
    juce::Label missingNoteLabel;

    juce::String statusMessage;
    void rebuildPluginRows();
    void rebuildTemplateRows();
    void loadRowIntoTarget (PluginRow* row);
    void setStatus (const juce::String& msg);
    void timerCallback() override
    {
        loadingIntoLabel.setText (loadingIntoText(), juce::dontSendNotification);
        updateHeaderChips();
    }
    void updateHeaderChips();
    juce::String loadingIntoText() const;
    static juce::String categoryFor (const juce::PluginDescription& d);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LibraryComponent)
};

// --- Sound Check (first-run flow) ----------------------------------------------
class SoundCheckComponent : public juce::Component, private juce::Timer
{
public:
    SoundCheckComponent (ConsoleServices& services, std::function<juce::String()> getDeviceDescription,
                         std::function<void (const juce::String&)> onFinished);
    ~SoundCheckComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    ConsoleServices& svc;
    std::function<juce::String()> deviceDescription;
    std::function<void (const juce::String&)> finished;
    juce::TextButton saveBtn { "SAVE AS MY FIRST TEMPLATE" };
    juce::TextButton skipBtn { "SKIP FOR NOW" };
    juce::Rectangle<int> levelBarArea;
    float displayPeak = 0.0f, peakSeen = 0.0f;
    bool deviceOk = false, micOk = false, levelOk = false;
    juce::String deviceText, latencyText;
    void timerCallback() override;
    void drawStep (juce::Graphics&, int x, int y, int width, int number, const juce::String& title, bool done);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoundCheckComponent)
};

// --- template save dialog --------------------------------------------------------
class TemplateSaveDialog : public juce::Component
{
public:
    TemplateSaveDialog (ConsoleServices& services, std::function<void()> onClosed);
    void paint (juce::Graphics&) override;
    void resized() override;
    juce::TextEditor& getNameEditor() { return nameEditor; }

private:
    ConsoleServices& svc;
    std::function<void()> closed;
    juce::Label titleLabel { {}, "SAVE AS TEMPLATE" };
    juce::Label nameCaption { {}, "TEMPLATE NAME" };
    juce::TextEditor nameEditor;
    juce::Label capturedHeading { {}, "WHAT'S CAPTURED" };
    juce::Label capturedLines;
    juce::TextButton saveBtn { "SAVE TEMPLATE" }, cancelBtn { "CANCEL" };
    juce::Label errorLabel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TemplateSaveDialog)
};
