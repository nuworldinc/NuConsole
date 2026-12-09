#include "MainComponent.h"
#include "AudioDeviceLogic.h"

using namespace ncstyle;

//==============================================================================
// Round header buttons (LIBRARY gold disc, PRINT red disc, power disc).
class MainComponent::RoundButton : public juce::Button
{
public:
    enum Style { GoldDisc, RedDisc, PowerDisc };
    RoundButton (const juce::String& name, Style styleToUse) : juce::Button (name), style (styleToUse) {}
    Style style;
    bool lit = false;
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        auto area = getLocalBounds().toFloat().reduced (1.5f);
        const float d = juce::jmin (area.getWidth(), area.getHeight());
        auto disc = juce::Rectangle<float> (area.getCentreX() - d * 0.5f, area.getCentreY() - d * 0.5f, d, d);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillEllipse (disc.translated (0.0f, 2.0f));
        if (style == RedDisc)
        {
            juce::ColourGradient grad (juce::Colour (0xffe05555), disc.getX(), disc.getY(),
                                       juce::Colour (0xff8e1414), disc.getX(), disc.getBottom(), false);
            g.setGradientFill (grad);
            g.fillEllipse (disc);
            if (lit)
            {
                g.setColour (juce::Colour (0xffff2a2a).withAlpha (0.45f));
                g.fillEllipse (disc.expanded (4.0f));
                g.setColour (juce::Colour (0xffff6a6a));
                g.fillEllipse (disc.withSizeKeepingCentre (10.0f, 10.0f));
            }
        }
        else
        {
            juce::ColourGradient grad (goldLight(), disc.getX(), disc.getY(),
                                       gold().darker (0.4f), disc.getX(), disc.getBottom(), false);
            g.setGradientFill (grad);
            g.fillEllipse (disc);
            g.setColour (juce::Colours::black.withAlpha (0.3f));
            for (int i = 0; i < 16; ++i)
            {
                const float a = (float) i / 16.0f * juce::MathConstants<float>::twoPi;
                g.drawLine (disc.getCentreX() + std::cos (a) * (d * 0.40f), disc.getCentreY() + std::sin (a) * (d * 0.40f),
                            disc.getCentreX() + std::cos (a) * (d * 0.47f), disc.getCentreY() + std::sin (a) * (d * 0.47f), 1.2f);
            }
        }
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawEllipse (disc, 1.2f);
        if (down)
        {
            g.setColour (juce::Colours::black.withAlpha (0.25f));
            g.fillEllipse (disc);
        }
        if (style == PowerDisc)
        {
            // power glyph: open arc + stem
            g.setColour (juce::Colour (0xff3a2a05));
            juce::Path arc;
            arc.addArc (disc.getCentreX() - d * 0.21f, disc.getCentreY() - d * 0.21f, d * 0.42f, d * 0.42f,
                        juce::MathConstants<float>::pi * 0.35f, juce::MathConstants<float>::pi * 1.65f, true);
            g.strokePath (arc, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.drawLine (disc.getCentreX(), disc.getCentreY() - d * 0.30f, disc.getCentreX(), disc.getCentreY() + d * 0.02f, 2.6f);
        }
        else if (style == GoldDisc)
        {
            g.setColour (juce::Colour (0xff3a2a05));
            g.setFont (boldFont (10.5f));
            g.drawFittedText (getName(), disc.toNearestInt(), juce::Justification::centred, 1);
        }
        juce::ignoreUnused (highlighted);
    }
};

//==============================================================================
// Plug-in editor windows
struct MainComponent::EditorWindow : public juce::DocumentWindow
{
    EditorWindow (const juce::String& title, std::function<void()> onCloseToUse)
        : juce::DocumentWindow (title, juce::Colour (0xff1c1c20), juce::DocumentWindow::closeButton),
          onClose (std::move (onCloseToUse))
    {
        setUsingNativeTitleBar (true);
        setResizable (true, false);
    }
    void closeButtonPressed() override { if (onClose) onClose(); }
    std::function<void()> onClose;
};

//==============================================================================
MainComponent::MainComponent (bool live)
    : liveDevice (live)
{
    setLookAndFeel (&boardLnf);
    appDataDir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                     .getChildFile ("NuConsole");
    appDataDir.createDirectory();

    svc = std::make_unique<ConsoleServices> (engine, host, printEngine);
    svc->templatesDir = appDataDir.getChildFile ("Templates");
    svc->takesDir = appDataDir.getChildFile ("Takes");
    svc->templatesDir.createDirectory();
    svc->takesDir.createDirectory();
    printEngine.setTakeLogFile (svc->takesDir.getChildFile ("take-log.txt"));

    svc->requestLibraryFor = [this] (int stripId)
    {
        if (library != nullptr) library->setTargetStrip (stripId);
        showLibraryView();
    };
    svc->requestSlotEditor = [this] (int stripId, int slot) { openSlotEditor (stripId, slot); };
    svc->layoutChanged = [this] { rebuildStrips(); };
    svc->stateRebuilt = [this]
    {
        for (auto& sc : stripComponents) sc->refreshFromEngine();
        if (masterComponent != nullptr) masterComponent->refreshFromEngine();
        presetChip.setButtonText (svc->currentStateName);
        if (library != nullptr) library->refreshLibrary();
    };
    svc->namesChanged = [this]
    {
        if (library != nullptr) library->setTargetStrip (library->getTargetStrip());
    };
    svc->togglePrint = [this] { togglePrint(); };
    svc->isPrinting = [this] { return printEngine.isPrinting(); };
    svc->rescanPlugins = [this] { startPluginScan(); };

    // --- header -------------------------------------------------------------
    wordmark.setText ("NUCONSOLE", juce::dontSendNotification);
    wordmark.setFont (boldFont (30.0f));
    wordmark.setColour (juce::Label::textColourId, goldText());
    addAndMakeVisible (wordmark);
    byline.setText ("BY NU LEGACY", juce::dontSendNotification);
    byline.setFont (boldFont (10.0f));
    byline.setColour (juce::Label::textColourId, dimText());
    addAndMakeVisible (byline);

    for (auto* cap : { &presetCaption, &cpuCaption, &latencyCaption })
    {
        cap->setFont (boldFont (9.0f));
        cap->setColour (juce::Label::textColourId, dimText());
        cap->setJustificationType (juce::Justification::centred);
        addAndMakeVisible (*cap);
    }
    presetCaption.setText ("SESSION PRESET", juce::dontSendNotification);
    cpuCaption.setText ("CPU", juce::dontSendNotification);
    latencyCaption.setText ("ROUND-TRIP LATENCY", juce::dontSendNotification);

    presetChip.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff101014));
    presetChip.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff101014));
    presetChip.setColour (juce::TextButton::textColourOffId, creamText());
    presetChip.setColour (juce::TextButton::textColourOnId, creamText());
    presetChip.setButtonText (svc->currentStateName);
    presetChip.onClick = [this] { showPresetMenu(); };
    addAndMakeVisible (presetChip);

    for (auto* chip : { &cpuChip, &latencyChip })
    {
        chip->setFont (boldFont (15.0f));
        chip->setColour (juce::Label::backgroundColourId, lcdBg());
        chip->setJustificationType (juce::Justification::centred);
        addAndMakeVisible (*chip);
    }
    cpuChip.setColour (juce::Label::textColourId, lcdGreen());
    latencyChip.setColour (juce::Label::textColourId, creamText());

    libraryBtn = std::make_unique<RoundButton> ("LIBRARY", RoundButton::GoldDisc);
    libraryBtn->onClick = [this] { showLibraryView(); };
    addAndMakeVisible (*libraryBtn);
    printBtn = std::make_unique<RoundButton> ("PRINT", RoundButton::RedDisc);
    printBtn->onClick = [this] { togglePrint(); };
    addAndMakeVisible (*printBtn);
    printCaption.setText ("PRINT\nWET + DRY", juce::dontSendNotification);
    printCaption.setFont (boldFont (11.0f));
    printCaption.setColour (juce::Label::textColourId, creamText());
    addAndMakeVisible (printCaption);
    powerBtn = std::make_unique<RoundButton> ("Power", RoundButton::PowerDisc);
    powerBtn->setTooltip (juce::String::fromUTF8 ("Power \u2014 stops and starts the audio engine"));
    powerBtn->onClick = [this]
    {
        powerOn = ! powerOn;
        powerBtn->lit = powerOn;
        updateHeaderChips();
    };
    powerBtn->lit = true;
    addAndMakeVisible (*powerBtn);

    addBusBtn.setColour (juce::TextButton::buttonColourId, gold());
    addBusBtn.setColour (juce::TextButton::buttonOnColourId, goldLight());
    addBusBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff2a1e05));
    addBusBtn.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff2a1e05));
    addBusBtn.onClick = [this]
    {
        const int idx = engine.addBus ("BUS " + juce::String (engine.getNumBuses() + 1));
        if (idx >= 0)
        {
            engine.prepare (svc->sampleRate, svc->maxBlockSize);
            rebuildStrips();
        }
    };
    addAndMakeVisible (addBusBtn);

    soundCheckBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1d1d21));
    soundCheckBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2c2c31));
    soundCheckBtn.setColour (juce::TextButton::textColourOffId, dimText());
    soundCheckBtn.setColour (juce::TextButton::textColourOnId, creamText());
    soundCheckBtn.onClick = [this] { showSoundCheck(); };
    addAndMakeVisible (soundCheckBtn);

    audioSettingsBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1d1d21));
    audioSettingsBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2c2c31));
    audioSettingsBtn.setColour (juce::TextButton::textColourOffId, dimText());
    audioSettingsBtn.setColour (juce::TextButton::textColourOnId, creamText());
    audioSettingsBtn.onClick = [this] { showAudioSettings(); };
    addAndMakeVisible (audioSettingsBtn);

    footerLabel.setText (juce::String::fromUTF8 ("NUWORLD INC \u00B7 WORKING TITLE \u2014 PENDING CLEARANCE \u00B7 INSERTS TAKE ANY PLUG-IN"),
                         juce::dontSendNotification);
    footerLabel.setFont (boldFont (10.5f));
    footerLabel.setColour (juce::Label::textColourId, goldText().withAlpha (0.85f));
    footerLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (footerLabel);

    // --- library view (built once; audio keeps running underneath) ----------
    library = std::make_unique<LibraryComponent> (*svc,
        [this] { showMixerView(); },
        [this] { showTemplateSaveDialog(); });
    addChildComponent (*library);

    rebuildStrips();
    setSize (1920, 1080);
    startTimerHz (2);

    if (liveDevice)
    {
        host.initialise (appDataDir);
        auto vetted = juce::File::getSpecialLocation (juce::File::currentApplicationFile)
                          .getSiblingFile ("vetted-plugins.txt");
        if (vetted.existsAsFile()) host.loadVettedList (vetted);
        loadAudioSettings();
        deviceManager.initialiseWithDefaultDevices (8, 8);
        deviceManager.addAudioCallback (this);
        deviceManager.addChangeListener (this);
        // Sonny's auto-detect rule, applied at startup: if an external
        // interface is connected it becomes the main source on its own —
        // never sit on the laptop's built-in sound while one is plugged in
        // (the run #4 Realtek photo is exactly the failure this prevents).
        applyAutoDevicePreference();
        // Finding 5 fix: the live app now actually SCANS the standard VST3
        // folders (run #4 never called the scanner in the live path, so the
        // library opened empty). Off-thread, after the window exists, so
        // startup is never blocked; a crashing plug-in blacklists via the
        // out-of-process helper, never hangs the app.
        startPluginScan();
        if (! appDataDir.getChildFile ("soundcheck-done").existsAsFile())
            showSoundCheck();
    }
}

MainComponent::~MainComponent()
{
    stopTimer();
    if (liveDevice)
    {
        deviceManager.removeChangeListener (this);
        deviceManager.removeAudioCallback (this);
        // Remember the session for next launch.
        auto data = svc->captureState (svc->currentStateName);
        ConsoleState::saveToFile (data, appDataDir.getChildFile ("last-session.xml"));
    }
    editorWindows.clear();
    host.shutdown();
    setLookAndFeel (nullptr);
}

//==============================================================================
void MainComponent::initialiseOffline (const juce::File& dataDir, const juce::File& vettedFile,
                                       const juce::Array<juce::File>& scanDirs, const juce::File& scannerExe)
{
    appDataDir = dataDir;
    appDataDir.createDirectory();
    svc->templatesDir = appDataDir.getChildFile ("Templates");
    svc->takesDir = appDataDir.getChildFile ("Takes");
    svc->templatesDir.createDirectory();
    svc->takesDir.createDirectory();
    printEngine.setTakeLogFile (svc->takesDir.getChildFile ("take-log.txt"));

    host.initialise (appDataDir);
    if (vettedFile.existsAsFile()) host.loadVettedList (vettedFile);
    for (auto& dir : scanDirs)
        if (dir.isDirectory()) host.scanDirectory (dir, scannerExe);

    engine.prepare (48000.0, 8192);
    printEngine.prepare (48000.0);
    engine.attachPrintEngine (&printEngine);
    engine.bufferSizeSamples = 128;
    engine.deviceInputLatencySamples = 128;
    engine.deviceOutputLatencySamples = 128;
    host.applyCh1Defaults (engine, 48000.0, 8192);
    engine.prepare (48000.0, 8192);
    currentMaxBlock = 8192;
    engineReady = true;
    if (library != nullptr) library->refreshLibrary();
    rebuildStrips();
    updateHeaderChips();
}

void MainComponent::processOffline (juce::AudioBuffer<float>& input, int numSamples)
{
    juce::AudioBuffer<float> out (8, numSamples);
    out.clear();
    const float* inPtrs[8];
    float* outPtrs[8];
    for (int c = 0; c < 8; ++c)
    {
        inPtrs[c] = c < input.getNumChannels() ? input.getReadPointer (c) : nullptr;
        outPtrs[c] = out.getWritePointer (c);
    }
    pumpAudio (inPtrs, input.getNumChannels(), outPtrs, 8, numSamples);
}

//==============================================================================
void MainComponent::rebuildStrips()
{
    stripComponents.clear();
    masterComponent.reset();

    struct Def { int id; StripKind kind; const char* ch; const char* foot; };
    const Def defs[ConsoleEngine::numStrips] = {
        { 0, StripKind::Input,    "CH 1", "PRINT WET+ DRY" },
        { 1, StripKind::Input,    "CH 2", "MONITOR" },
        { 2, StripKind::Playback, "CH 3", "PLAYBACK" },
        { 3, StripKind::Virtual,  "CH 4", "TO YOUR DAW" },
        { 4, StripKind::Virtual,  "CH 5", "DAW RETURN" },
        { 5, StripKind::Cue,      "CH 6", "HP OUT 1/2" },
    };
    for (auto& d : defs)
    {
        auto sc = std::make_unique<StripComponent> (*svc, d.id, d.kind, d.ch, d.foot);
        addAndMakeVisible (*sc);
        stripComponents.push_back (std::move (sc));
    }
    for (int b = 0; b < engine.getNumBuses(); ++b)
    {
        auto sc = std::make_unique<StripComponent> (*svc, ncid::busId (b), StripKind::Bus,
                                                    "BUS " + juce::String (b + 1), juce::String::fromUTF8 ("\u2192 MASTER"));
        addAndMakeVisible (*sc);
        stripComponents.push_back (std::move (sc));
    }
    masterComponent = std::make_unique<MasterComponent> (*svc);
    addAndMakeVisible (*masterComponent);
    if (library != nullptr && library->isVisible()) library->toFront (false);
    layoutBoard();
}

void MainComponent::layoutBoard()
{
    if (boardArea.isEmpty()) return;
    const int n = (int) stripComponents.size();
    if (n == 0 || masterComponent == nullptr) return;
    const int gap = 6;
    const int masterW = 268;
    const int stripW = (boardArea.getWidth() - masterW - gap * n) / n;
    int x = boardArea.getX();
    for (auto& sc : stripComponents)
    {
        sc->setBounds (x, boardArea.getY(), stripW, boardArea.getHeight());
        x += stripW + gap;
    }
    masterComponent->setBounds (x, boardArea.getY(), masterW, boardArea.getHeight());
}

void MainComponent::resized()
{
    auto full = getLocalBounds();
    headerArea = full.removeFromTop (92);
    auto armrest = full.removeFromBottom (34);
    footerLabel.setBounds (armrest.reduced (60, 0).withTrimmedTop (2));
    boardArea = full.reduced (10, 4);

    auto h = headerArea.reduced (16, 0);
    auto left = h.removeFromLeft (300);
    wordmark.setBounds (left.removeFromTop (36).withTrimmedTop (16));
    byline.setBounds (left.removeFromTop (16));
    pulseArea = juce::Rectangle<int> (h.getX(), headerArea.getY() + 26, 74, 30);
    h.removeFromLeft (84);

    auto chipCol = [&] (int w, juce::Label& caption, juce::Component& chip)
    {
        auto col = h.removeFromLeft (w);
        caption.setBounds (col.removeFromTop (26).withTrimmedTop (14));
        chip.setBounds (col.removeFromTop (34));
        h.removeFromLeft (10);
    };
    chipCol (196, presetCaption, presetChip);
    chipCol (104, cpuCaption, cpuChip);
    chipCol (218, latencyCaption, latencyChip);

    // right side, right to left: power, print, add bus / sound check, library
    powerBtn->setBounds (h.removeFromRight (54).withSizeKeepingCentre (50, 50).translated (0, 12));
    auto printCol = h.removeFromRight (118);
    printBtn->setBounds (printCol.removeFromLeft (54).withSizeKeepingCentre (50, 50).translated (0, 12));
    printCaption.setBounds (printCol.withTrimmedTop (26));
    auto stack = h.removeFromRight (118);
    addBusBtn.setBounds (stack.removeFromTop (36).withTrimmedTop (12));
    soundCheckBtn.setBounds (stack.removeFromTop (22));
    stack.removeFromTop (2);
    audioSettingsBtn.setBounds (stack.removeFromTop (22));
    libraryBtn->setBounds (h.removeFromRight (64).withSizeKeepingCentre (58, 58).translated (0, 10));

    layoutBoard();
    if (library != nullptr) library->setBounds (getLocalBounds());
    if (soundCheck != nullptr) soundCheck->setBounds (getLocalBounds());
    if (audioSettings != nullptr) audioSettings->setBounds (getLocalBounds());
    if (templateDialog != nullptr) templateDialog->setBounds (getLocalBounds());
}

void MainComponent::paint (juce::Graphics& g)
{
    // gold chassis, dark board surface, header panel, armrest
    drawChassis (g, getLocalBounds().toFloat());
    auto inner = getLocalBounds().reduced (7).toFloat();
    g.setColour (juce::Colour (0xff17171a));
    g.fillRoundedRectangle (inner, 8.0f);
    drawBrushedPanel (g, headerArea.reduced (8, 6).toFloat(), panelDark(), 6.0f);
    drawPulseLine (g, pulseArea.toFloat(), gold());
    drawArmrest (g, getLocalBounds().removeFromBottom (34).reduced (7, 2).toFloat());
}

//==============================================================================
void MainComponent::showLibraryView()
{
    if (library == nullptr) return;
    library->refreshLibrary();
    library->setBounds (getLocalBounds());
    library->setVisible (true);
    library->toFront (true);
}

void MainComponent::showMixerView()
{
    if (library != nullptr) library->setVisible (false);
}

void MainComponent::showSoundCheck()
{
    soundCheck = std::make_unique<SoundCheckComponent> (*svc,
        [this] { return deviceDescription(); },
        [this] (const juce::String& savedTemplate)
        {
            if (savedTemplate.isNotEmpty())
                appDataDir.getChildFile ("soundcheck-done").create();
            soundCheck->setVisible (false);
            soundCheck.reset();
            if (library != nullptr) library->refreshLibrary();
        },
        // Step 1 is a REAL chooser now (Finding 2): the machine's input
        // devices, the current one, and a live apply — the same device
        // state the Audio Settings page drives.
        [this] { return availableDeviceNames (true); },
        [this] { return currentDeviceName (true); },
        [this] (const juce::String& name) { applyDeviceChoice (name, currentDeviceName (false), 0); });
    addAndMakeVisible (*soundCheck);
    soundCheck->setBounds (getLocalBounds());
    soundCheck->toFront (true);
}

void MainComponent::showTemplateSaveDialog()
{
    templateDialog = std::make_unique<TemplateSaveDialog> (*svc,
        [this]
        {
            templateDialog->setVisible (false);
            templateDialog.reset();
            if (library != nullptr) library->refreshLibrary();
        });
    addAndMakeVisible (*templateDialog);
    templateDialog->setBounds (getLocalBounds());
    templateDialog->toFront (true);
    templateDialog->getNameEditor().grabKeyboardFocus();
}

void MainComponent::showAudioSettings()
{
    audioSettings = std::make_unique<AudioSettingsComponent> (
        [this] (bool input) { return availableDeviceNames (input); },
        [this] (bool input) { return currentDeviceName (input); },
        [this] { return engine.bufferSizeSamples.load(); },
        [this] { return engine.getSampleRate(); },
        [this] (const juce::String& in, const juce::String& out, int buf)
        { return applyDeviceChoice (in, out, buf); },
        [this]
        {
            audioSettings->setVisible (false);
            audioSettings.reset();
        });
    addAndMakeVisible (*audioSettings);
    audioSettings->setBounds (getLocalBounds());
    audioSettings->toFront (true);
}

//==============================================================================
// Audio device management (Dec 9 pass, Finding 2)
//==============================================================================
juce::StringArray MainComponent::availableDeviceNames (bool input) const
{
    juce::StringArray names;
    for (auto* type : const_cast<juce::AudioDeviceManager&> (deviceManager).getAvailableDeviceTypes())
    {
        if (type == nullptr) continue;
        type->scanForDevices();
        for (auto& n : type->getDeviceNames (input))
            names.addIfNotAlreadyThere (n);
    }
    return names;
}

juce::String MainComponent::currentDeviceName (bool input) const
{
    auto setup = const_cast<juce::AudioDeviceManager&> (deviceManager).getAudioDeviceSetup();
    return input ? setup.inputDeviceName : setup.outputDeviceName;
}

void MainComponent::loadAudioSettings()
{
    auto file = appDataDir.getChildFile ("audio-settings.xml");
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr) return;
    savedInputDevice = xml->getStringAttribute ("input");
    savedOutputDevice = xml->getStringAttribute ("output");
    savedBufferSize = xml->getIntAttribute ("buffer", 0);
}

void MainComponent::saveAudioSettings()
{
    juce::XmlElement xml ("AUDIO_SETTINGS");
    xml.setAttribute ("input", savedInputDevice);
    xml.setAttribute ("output", savedOutputDevice);
    xml.setAttribute ("buffer", savedBufferSize);
    xml.writeTo (appDataDir.getChildFile ("audio-settings.xml"));
}

bool MainComponent::applyDeviceChoice (const juce::String& inputName, const juce::String& outputName,
                                       int bufferSize)
{
    if (! liveDevice)
    {
        // Offline/bench: record the choice and mirror the buffer into the
        // engine's session facts so renders and readouts stay honest.
        if (inputName.isNotEmpty()) savedInputDevice = inputName;
        if (outputName.isNotEmpty()) savedOutputDevice = outputName;
        if (bufferSize > 0) { savedBufferSize = bufferSize; engine.bufferSizeSamples = bufferSize; }
        return true;
    }
    applyingDeviceSetup = true;
    // Find the device type that offers the chosen names (prefer the
    // current type) and switch to it first if needed — a name from another
    // type (e.g. an ASIO interface while on Windows Audio) must still work.
    auto* currentType = deviceManager.getCurrentDeviceTypeObject();
    juce::AudioIODeviceType* chosenType = nullptr;
    for (auto* type : deviceManager.getAvailableDeviceTypes())
    {
        if (type == nullptr) continue;
        type->scanForDevices();
        const bool hasIn = inputName.isEmpty() || type->getDeviceNames (true).contains (inputName);
        const bool hasOut = outputName.isEmpty() || type->getDeviceNames (false).contains (outputName);
        if (hasIn && hasOut)
        {
            chosenType = type;
            if (type == currentType) break;
        }
    }
    if (chosenType != nullptr && chosenType != currentType)
        deviceManager.setCurrentAudioDeviceType (chosenType->getTypeName(), true);

    auto setup = deviceManager.getAudioDeviceSetup();
    if (inputName.isNotEmpty()) setup.inputDeviceName = inputName;
    if (outputName.isNotEmpty()) setup.outputDeviceName = outputName;
    if (bufferSize > 0) setup.bufferSize = bufferSize;
    const auto error = deviceManager.setAudioDeviceSetup (setup, true);
    applyingDeviceSetup = false;
    if (error.isNotEmpty())
    {
        // The choice is still saved: the settings page says plainly that a
        // driver refused the live switch and a restart will use the choice.
        savedInputDevice = setup.inputDeviceName;
        savedOutputDevice = setup.outputDeviceName;
        savedBufferSize = setup.bufferSize;
        saveAudioSettings();
        return false;
    }
    savedInputDevice = setup.inputDeviceName;
    savedOutputDevice = setup.outputDeviceName;
    savedBufferSize = setup.bufferSize;
    saveAudioSettings();
    return true;
}

void MainComponent::applyAutoDevicePreference()
{
    if (! liveDevice || applyingDeviceSetup) return;
    auto setup = deviceManager.getAudioDeviceSetup();
    // The "current" passed to the picker is the saved choice when the live
    // setup is a built-in device: a stale saved laptop name must not beat a
    // connected interface, and the picker already prefers any external.
    const auto wantIn = AudioDeviceLogic::pickPreferredDevice (
        availableDeviceNames (true),
        AudioDeviceLogic::isBuiltInDevice (setup.inputDeviceName) && savedInputDevice.isNotEmpty()
            ? savedInputDevice : setup.inputDeviceName);
    const auto wantOut = AudioDeviceLogic::pickPreferredDevice (
        availableDeviceNames (false),
        AudioDeviceLogic::isBuiltInDevice (setup.outputDeviceName) && savedOutputDevice.isNotEmpty()
            ? savedOutputDevice : setup.outputDeviceName);
    const int wantBuf = savedBufferSize > 0 ? savedBufferSize : setup.bufferSize;
    if ((wantIn.isNotEmpty() && wantIn != setup.inputDeviceName)
        || (wantOut.isNotEmpty() && wantOut != setup.outputDeviceName)
        || wantBuf != setup.bufferSize)
        applyDeviceChoice (wantIn.isNotEmpty() ? wantIn : setup.inputDeviceName,
                           wantOut.isNotEmpty() ? wantOut : setup.outputDeviceName,
                           wantBuf);
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // A device arrived or left while the console is open: re-run the
    // auto-detect rule (on the message thread, and never in the middle of
    // one of our own switches).
    if (! liveDevice || applyingDeviceSetup) return;
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::MessageManager::callAsync ([safe]
    {
        if (safe != nullptr) safe->applyAutoDevicePreference();
    });
}

void MainComponent::startPluginScan()
{
    // Off-thread scan of the standard VST3 folders; the out-of-process
    // helper contains any crashing plug-in (it blacklists, never hangs).
    juce::Thread::launch ([this]
    {
        host.scanDefaultFolders();
        juce::MessageManager::callAsync ([this]
        {
            if (library != nullptr) library->refreshLibrary();
        });
    });
}

juce::String MainComponent::deviceDescription() const
{
    if (! liveDevice) return offlineDeviceText;
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        auto typeName = deviceManager.getCurrentDeviceTypeObject() != nullptr
                            ? deviceManager.getCurrentDeviceTypeObject()->getTypeName() : juce::String();
        return device->getName() + (typeName.isNotEmpty() ? juce::String::fromUTF8 (" \u00B7 ") + typeName : juce::String());
    }
    return {};
}

//==============================================================================
void MainComponent::openSlotEditor (int stripId, int slotIndex)
{
    auto* st = svc->stripForId (stripId);
    if (st == nullptr) return;
    auto& slot = st->inserts[(size_t) slotIndex];
    if (slot.state.load() != SlotState::Loaded) return;
    auto* adapter = dynamic_cast<HostedPluginAdapter*> (slot.processor.get());
    if (adapter == nullptr || adapter->getInstance() == nullptr) return;
    auto* instance = adapter->getInstance();
    if (! instance->hasEditor()) return;

    const long long key = ((long long) stripId << 8) | (long long) slotIndex;
    if (auto it = editorWindows.find (key); it != editorWindows.end())
    {
        it->second->toFront (true);
        return;
    }
    auto editor = std::unique_ptr<juce::AudioProcessorEditor> (instance->createEditorIfNeeded());
    if (editor == nullptr) return;
    auto window = std::make_unique<EditorWindow> (slot.pluginName + juce::String::fromUTF8 (" \u2014 ") + st->name,
        [this, key]
        {
            juce::MessageManager::callAsync ([this, key] { editorWindows.erase (key); });
        });
    window->setContentOwned (editor.release(), true);
    window->centreWithSize (window->getWidth(), window->getHeight());
    window->setVisible (true);
    editorWindows[key] = std::move (window);
}

void MainComponent::closeSlotEditor (int stripId, int slotIndex)
{
    editorWindows.erase (((long long) stripId << 8) | (long long) slotIndex);
}

//==============================================================================
void MainComponent::togglePrint()
{
    if (printEngine.isPrinting())
    {
        printEngine.stopTake();
    }
    else
    {
        svc->takesDir.createDirectory();
        ++takeCounter;
        const auto base = "Take " + juce::String (takeCounter).paddedLeft ('0', 2);
        printEngine.startTake (svc->takesDir, base, svc->currentStateName);
    }
    if (masterComponent != nullptr) masterComponent->refreshFromEngine();
    printBtn->lit = printEngine.isPrinting();
}

void MainComponent::showPresetMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, juce::String::fromUTF8 ("TRACKING \u2014 DUKE'S PRESET"));
    menu.addItem (2, juce::String::fromUTF8 ("REVIEW \u2014 DUKE'S PRESET"));
    menu.addSeparator();
    auto files = svc->templatesDir.findChildFiles (juce::File::findFiles, false, "*.xml");
    files.sort();
    int id = 100;
    juce::StringArray names;
    for (auto& f : files) { menu.addItem (id++, f.getFileNameWithoutExtension()); names.add (f.getFileNameWithoutExtension()); }
    if (! files.isEmpty()) menu.addSeparator();
    menu.addItem (3, juce::String::fromUTF8 ("SAVE CURRENT AS TEMPLATE\u2026"));
    menu.addItem (4, juce::String::fromUTF8 ("SOUND CHECK\u2026"));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetChip),
        [this, names] (int result)
        {
            if (result == 1) svc->applyState (ConsoleState::makeTrackingPreset());
            else if (result == 2) svc->applyState (ConsoleState::makeReviewPreset());
            else if (result == 3) showTemplateSaveDialog();
            else if (result == 4) showSoundCheck();
            else if (result >= 100)
            {
                ConsoleStateData data;
                if (ConsoleState::loadFromFile (data, svc->templatesDir.getChildFile (names[result - 100] + ".xml")))
                    svc->applyState (data);
            }
        });
}

void MainComponent::updateHeaderChips()
{
    const double cpu = ncreadout::clampCpuPercent (engine.getCpuLoadPercent());
    cpuChip.setText ("CPU " + juce::String ((int) std::round (cpu)) + "%", juce::dontSendNotification);
    cpuChip.setColour (juce::Label::textColourId, cpu >= 80.0 ? ledRed() : lcdGreen());
    const double ms = engine.getRoundTripLatencyMs();
    const int buf = engine.bufferSizeSamples.load();
    const double sr = engine.getSampleRate();
    latencyChip.setText (powerOn && ms > 0.0
        ? juce::String (ms, 1) + juce::String::fromUTF8 (" ms \u00B7 ") + juce::String (buf) + " @ "
              + juce::String ((int) sr / 1000) + " kHz"
        : juce::String::fromUTF8 ("\u2014"), juce::dontSendNotification);
    latencyChip.setColour (juce::Label::textColourId, ms > 12.0 ? amber() : creamText());
    printBtn->lit = printEngine.isPrinting();
    printBtn->repaint();
}

void MainComponent::timerCallback() { updateHeaderChips(); }

//==============================================================================
// Audio (Stage A pump, plus the cue pair on outputs 3/4 and talkback).
//==============================================================================
void MainComponent::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    if (device == nullptr) return;
    const double sr = device->getCurrentSampleRate();
    const int block = device->getCurrentBufferSizeSamples();
    currentMaxBlock = juce::jmax (block, 8192);
    svc->sampleRate = sr;
    svc->maxBlockSize = currentMaxBlock;
    engine.prepare (sr, currentMaxBlock);
    printEngine.prepare (sr);
    engine.attachPrintEngine (&printEngine);
    engine.bufferSizeSamples = block;
    engine.deviceInputLatencySamples = device->getInputLatencyInSamples();
    engine.deviceOutputLatencySamples = device->getOutputLatencyInSamples();
    host.applyCh1Defaults (engine, sr, currentMaxBlock);
    engine.prepare (sr, currentMaxBlock);
    // Restore the last session, if one was saved.
    auto lastSession = appDataDir.getChildFile ("last-session.xml");
    ConsoleStateData data;
    if (lastSession.existsAsFile() && ConsoleState::loadFromFile (data, lastSession))
        svc->applyState (data);
    engineReady = true;
    updateHeaderChips();
}

void MainComponent::audioDeviceStopped() { engineReady = false; }

void MainComponent::audioDeviceIOCallbackWithContext (
    const float* const* inputChannelData, int numInputChannels,
    float* const* outputChannelData, int numOutputChannels,
    int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    pumpAudio (inputChannelData, numInputChannels, outputChannelData, numOutputChannels, numSamples);
}

void MainComponent::pumpAudio (const float* const* inputChannelData, int numInputChannels,
                               float* const* outputChannelData, int numOutputChannels, int numSamples)
{
    if (! engineReady.load() || ! powerOn)
    {
        for (int c = 0; c < numOutputChannels; ++c)
            if (outputChannelData[c] != nullptr)
                juce::FloatVectorOperations::clear (outputChannelData[c], numSamples);
        return;
    }

    thread_local juce::AudioBuffer<float> inBuf, monBuf, printBuf, cueBuf, talkBuf;
    if (inBuf.getNumSamples() < numSamples)
    {
        inBuf.setSize (8, currentMaxBlock);
        monBuf.setSize (2, currentMaxBlock);
        printBuf.setSize (2, currentMaxBlock);
        cueBuf.setSize (2, currentMaxBlock);
        talkBuf.setSize (1, currentMaxBlock);
    }
    inBuf.clear();
    for (int c = 0; c < juce::jmin (numInputChannels, 8); ++c)
        if (inputChannelData[c] != nullptr)
            inBuf.copyFrom (c, 0, inputChannelData[c], numSamples);

    // Talkback (basic P1): while TALK is held, the flagged talkback input
    // (device input 2) is diverted out of its strip and into the cue feed.
    const bool talk = svc->talkbackActive.load() && numInputChannels > ConsoleServices::talkbackInputChannel;
    if (talk)
    {
        talkBuf.copyFrom (0, 0, inBuf, ConsoleServices::talkbackInputChannel, 0, numSamples);
        inBuf.clear (ConsoleServices::talkbackInputChannel, 0, numSamples);
    }

    juce::AudioBuffer<float> inView (inBuf.getArrayOfWritePointers(), 8, numSamples);
    juce::AudioBuffer<float> monView (monBuf.getArrayOfWritePointers(), 2, numSamples);
    juce::AudioBuffer<float> printView (printBuf.getArrayOfWritePointers(), 2, numSamples);
    juce::AudioBuffer<float> cueView (cueBuf.getArrayOfWritePointers(), 2, numSamples);
    engine.processBlock (inView, monView, printView, cueView);

    if (talk)
        for (int c = 0; c < 2; ++c)
            cueBuf.addFrom (c, 0, talkBuf, 0, 0, numSamples);

    // Monitor -> main pair; cue -> outputs 3/4; print (your-DAW-bound) ->
    // the selected pair (default outputs 5/6, the virtual 1/2 pair).
    // Strips routed straight to Virtual 3/4 land on outputs 7/8, unless the
    // master pair selector is using that pair itself.
    const int pair = engine.masterOutputChannelPair.load();
    const auto& v34 = engine.getVirtual34Tap();
    for (int c = 0; c < numOutputChannels; ++c)
    {
        if (outputChannelData[c] == nullptr) continue;
        if (c < 2)
            juce::FloatVectorOperations::copy (outputChannelData[c], monBuf.getReadPointer (c), numSamples);
        else if (c == pair || c == pair + 1)
            juce::FloatVectorOperations::copy (outputChannelData[c], printBuf.getReadPointer (c - pair), numSamples);
        else if (c == 2 || c == 3)
            juce::FloatVectorOperations::copy (outputChannelData[c], cueBuf.getReadPointer (c - 2), numSamples);
        else if ((c == 6 || c == 7) && pair != 6 && v34.getNumChannels() > (c - 6))
        {
            const auto* src = v34.getReadPointer (c - 6);
            auto* dst = outputChannelData[c];
            for (int i = 0; i < numSamples; ++i) dst[i] = (float) src[i];
        }
        else
            juce::FloatVectorOperations::clear (outputChannelData[c], numSamples);
    }
}
