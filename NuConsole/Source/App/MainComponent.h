#pragma once
#include <JuceHeader.h>
#include "BoardStyle.h"
#include "AppServices.h"
#include "StripComponents.h"
#include "LibraryComponents.h"

//==============================================================================
// NuConsole main component (Stage B): owns the Stage A device manager,
// engine, hosting and print engine, and pumps audio device -> engine ->
// device exactly as Stage A did (plus the cue pair on outputs 3/4 and the
// talkback diversion). The face is the approved v5 board: header, six
// strips + added buses + stereo master, full-screen library view, Sound
// Check and template-save overlays. Audio never stops when views switch.
//==============================================================================
class MainComponent : public juce::Component,
                      public juce::AudioIODeviceCallback,
                      public juce::ChangeListener,
                      private juce::Timer
{
public:
    explicit MainComponent (bool liveDevice = true);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    // --- headless / FaceShot support ---------------------------------------
    // Prepares everything without an audio device: scans the given folders
    // for plug-ins with the out-of-process scanner, loads the vetted list,
    // prepares the engine at 48 kHz and applies the CH1 defaults.
    void initialiseOffline (const juce::File& dataDir, const juce::File& vettedFile,
                            const juce::Array<juce::File>& scanDirs, const juce::File& scannerExe);
    void processOffline (juce::AudioBuffer<float>& input, int numSamples);
    void setOfflineDeviceDescription (const juce::String& text) { offlineDeviceText = text; }

    ConsoleServices& getServices() { return *svc; }
    ConsoleEngine& getEngine() { return engine; }
    void showLibraryView();
    void showMixerView();
    void showSoundCheck();
    void showAudioSettings();
    bool isAudioSettingsVisible() const { return audioSettings != nullptr && audioSettings->isVisible(); }

    // --- audio device management (Dec 9 pass, Finding 2) -------------------
    // Device names across every available device type, input or output.
    juce::StringArray availableDeviceNames (bool input) const;
    juce::String currentDeviceName (bool input) const;
    // Applies a device/buffer choice LIVE via setAudioDeviceSetup and
    // persists it. bufferSize <= 0 keeps the current buffer.
    bool applyDeviceChoice (const juce::String& inputName, const juce::String& outputName, int bufferSize);
    // Sonny's auto-detect rule: an external interface, when present, is the
    // main source — applied on startup and on every device-list change.
    void applyAutoDevicePreference();
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    // Scans the standard VST3 folders off-thread and refreshes the library.
    void startPluginScan();
    void showTemplateSaveDialog();
    bool isLibraryVisible() const { return library != nullptr && library->isVisible(); }
    bool isSoundCheckVisible() const { return soundCheck != nullptr && soundCheck->isVisible(); }
    bool isTemplateDialogVisible() const { return templateDialog != nullptr && templateDialog->isVisible(); }
    void rebuildStrips();

private:
    BoardLookAndFeel boardLnf;
    juce::AudioDeviceManager deviceManager;
    ConsoleEngine engine;
    PluginHostManager host;
    PrintEngine printEngine;
    std::unique_ptr<ConsoleServices> svc;
    juce::File appDataDir;
    juce::TooltipWindow tooltipWindow { this, 700 };

    // header
    juce::Label wordmark, byline;
    juce::Label presetCaption, cpuCaption, latencyCaption;
    juce::TextButton presetChip;
    juce::Label cpuChip, latencyChip;
    class RoundButton;
    std::unique_ptr<RoundButton> libraryBtn, printBtn, powerBtn;
    juce::Label printCaption;
    juce::TextButton addBusBtn { "+ ADD BUS" }, soundCheckBtn { "SOUND CHECK" }, audioSettingsBtn { "AUDIO SETTINGS" };
    juce::Label footerLabel;
    juce::Rectangle<int> pulseArea, headerArea;

    // board
    std::vector<std::unique_ptr<StripComponent>> stripComponents;
    std::unique_ptr<MasterComponent> masterComponent;
    juce::Rectangle<int> boardArea;

    // views + overlays
    std::unique_ptr<LibraryComponent> library;
    std::unique_ptr<SoundCheckComponent> soundCheck;
    std::unique_ptr<AudioSettingsComponent> audioSettings;
    std::unique_ptr<TemplateSaveDialog> templateDialog;

    // Saved audio device choice (audio-settings.xml in the app data dir).
    juce::String savedInputDevice, savedOutputDevice;
    int savedBufferSize = 0;
    bool applyingDeviceSetup = false;   // guards the change-listener against our own switches
    void loadAudioSettings();
    void saveAudioSettings();

    struct EditorWindow;
    std::map<long long, std::unique_ptr<EditorWindow>> editorWindows;
    void openSlotEditor (int stripId, int slot);
    void closeSlotEditor (int stripId, int slot);

    std::atomic<bool> engineReady { false };
    bool powerOn = true;
    bool liveDevice = true;
    int currentMaxBlock = 0;
    int takeCounter = 0;
    juce::String offlineDeviceText;

    void pumpAudio (const float* const* inputChannelData, int numInputChannels,
                    float* const* outputChannelData, int numOutputChannels, int numSamples);
    void togglePrint();
    void showPresetMenu();
    void updateHeaderChips();
    void timerCallback() override;
    juce::String deviceDescription() const;
    void layoutBoard();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
