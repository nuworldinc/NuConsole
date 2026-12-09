//==============================================================================
// NuConsoleFaceShot — renders the running Stage B build offscreen for Nia's
// item-by-item check against the approved design set (same pattern as the
// NuMic/NuVox face shots). Everything in the frame is the real app: real
// components, real engine, real plug-in scan/load, real print takes.
//
// Usage:
//   NuConsoleFaceShot <mode> <out.png> <dataDir> <vettedFile> <scannerExe> [scanDir ...]
// Modes: main | detail | library | soundcheck | dialog | interface
//
// The only simulated facts are the ones a VM cannot have: the offline
// harness names the reference interface for the Sound Check device line
// (set via setOfflineDeviceDescription) and configures the engine's
// device-latency figures (128 + 128 + 128 samples at 48 kHz = a real,
// engine-computed 8.0 ms round trip). Plug-ins, meters, takes and template
// rows all come from the real code paths.
//==============================================================================
#include <JuceHeader.h>
#include "MainComponent.h"
#include "StripComponents.h"

static int writePng (juce::Component& comp, const juce::File& outFile)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
    auto img = comp.createComponentSnapshot (comp.getLocalBounds(), false, 1.0f);
    outFile.deleteFile();
    auto stream = outFile.createOutputStream();
    if (stream == nullptr) { std::printf ("ERROR: cannot write %s\n", outFile.getFullPathName().toRawUTF8()); return 1; }
    juce::PNGImageFormat png;
    png.writeImageToStream (img, *stream);
    stream.reset();
    std::printf ("wrote %s (%d x %d)\n", outFile.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
    return 0;
}

// Feed musical test signals through the offline pump so meters, clip
// memory and the print engine all show their real states.
static void feedAudio (MainComponent& mc, int blocks, double ch1Amp = 0.55)
{
    juce::AudioBuffer<float> in (8, 512);
    double phase = 0.0;
    for (int b = 0; b < blocks; ++b)
    {
        in.clear();
        const double amps[8] = { ch1Amp, 0.30, 0.38, 0.38, 0.32, 0.32, 0.22, 0.22 };
        for (int c = 0; c < 8; ++c)
        {
            auto* d = in.getWritePointer (c);
            const double freq = 110.0 * (c + 1);
            for (int i = 0; i < 512; ++i)
                d[i] = (float) (amps[c] * std::sin (phase + freq * (double) i / 48000.0 * juce::MathConstants<double>::twoPi + c));
        }
        phase += 512.0 * 110.0 / 48000.0 * juce::MathConstants<double>::twoPi;
        mc.processOffline (in, 512);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (6);
    }
}

static void setDemoBoard (MainComponent& mc)
{
    auto& eng = mc.getEngine();
    eng.strip (0).setFaderDb (-3.2); eng.strip (0).pan = -0.16;
    eng.strip (0).sendA = 0.7; eng.strip (0).sendB = 0.3;
    eng.strip (1).setFaderDb (-5.0); eng.strip (1).pan = 0.24;
    eng.strip (2).setFaderDb (-2.0); eng.strip (2).sendA = 0.6;
    eng.strip (3).setFaderDb (0.0);
    eng.strip (4).setFaderDb (-4.0);
    eng.strip (5).setFaderDb (-6.0);
    eng.masterFaderDb = -3.0;
    mc.rebuildStrips();
}

static void printTwoTakes (MainComponent& mc)
{
    auto& svc = mc.getServices();
    for (int t = 1; t <= 2; ++t)
    {
        svc.printEngine.startTake (svc.takesDir, "Take " + juce::String (t).paddedLeft ('0', 2),
                                   svc.currentStateName);
        feedAudio (mc, 8);
        svc.printEngine.stopTake();
    }
}

//==============================================================================
// Detail rig: CH 1 + CH 3 + master enlarged, as in the design detail view.
struct DetailRig : public juce::Component
{
    ConsoleEngine engine;
    PluginHostManager host;
    PrintEngine printEngine;
    std::unique_ptr<ConsoleServices> svc;
    std::unique_ptr<StripComponent> ch1, ch3;
    std::unique_ptr<MasterComponent> master;

    DetailRig (const juce::File& dataDir, const juce::File& vettedFile,
               const juce::Array<juce::File>& scanDirs, const juce::File& scannerExe)
    {
        svc = std::make_unique<ConsoleServices> (engine, host, printEngine);
        svc->templatesDir = dataDir.getChildFile ("Templates");
        svc->takesDir = dataDir.getChildFile ("Takes");
        host.initialise (dataDir);
        if (vettedFile.existsAsFile()) host.loadVettedList (vettedFile);
        for (auto& d : scanDirs) if (d.isDirectory()) host.scanDirectory (d, scannerExe);
        engine.prepare (48000.0, 8192);
        printEngine.prepare (48000.0);
        engine.attachPrintEngine (&printEngine);
        engine.bufferSizeSamples = 128;
        engine.deviceInputLatencySamples = 128;
        engine.deviceOutputLatencySamples = 128;
        host.applyCh1Defaults (engine, 48000.0, 8192);
        engine.prepare (48000.0, 8192);

        engine.strip (0).setFaderDb (-3.2);
        engine.strip (0).pan = -0.16;
        engine.strip (2).setFaderDb (-2.0);

        ch1 = std::make_unique<StripComponent> (*svc, 0, StripKind::Input, "CH 1", "PRINT WET+ DRY");
        ch3 = std::make_unique<StripComponent> (*svc, 2, StripKind::Playback, "CH 3", "PLAYBACK");
        master = std::make_unique<MasterComponent> (*svc);
        addAndMakeVisible (*ch1); addAndMakeVisible (*ch3); addAndMakeVisible (*master);
        setSize (1920, 1080);
    }

    void process (juce::AudioBuffer<float>& in, int n)
    {
        juce::AudioBuffer<float> mon (2, n), prn (2, n), cue (2, n);
        juce::AudioBuffer<float> view (in.getArrayOfWritePointers(), 8, n);
        engine.processBlock (view, mon, prn, cue);
    }

    void paint (juce::Graphics& g) override
    {
        ncstyle::drawBrushedPanel (g, getLocalBounds().toFloat(), ncstyle::panelDark(), 0.0f);
        auto plate = juce::Rectangle<float> (30.0f, 22.0f, (float) getWidth() - 60.0f, 92.0f);
        ncstyle::drawMetalPlate (g, plate, ncstyle::panelMid());
        g.setColour (ncstyle::goldText());
        g.setFont (ncstyle::boldFont (34.0f));
        g.drawFittedText ("NUCONSOLE BY NU LEGACY", plate.toNearestInt().removeFromTop (52),
                          juce::Justification::centred, 1);
        g.setFont (ncstyle::boldFont (17.0f));
        g.drawFittedText (juce::String::fromUTF8 ("\u2014  STRIP AND MASTER DETAIL  \u2014"),
                          plate.toNearestInt().removeFromBottom (34), juce::Justification::centred, 1);
        ncstyle::drawArmrest (g, getLocalBounds().removeFromBottom (40).toFloat());
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (30, 0).withTrimmedTop (126).withTrimmedBottom (46);
        const int gap = 18;
        const int stripW = (area.getWidth() - gap * 2) * 31 / 100;
        ch1->setBounds (area.removeFromLeft (stripW));
        area.removeFromLeft (gap);
        ch3->setBounds (area.removeFromLeft (stripW));
        area.removeFromLeft (gap);
        master->setBounds (area);
    }
};

//==============================================================================
// Interface locked-state rig: the cluster presented on its own panel.
struct InterfaceRig : public juce::Component
{
    InterfaceClusterComponent cluster;
    InterfaceRig()
    {
        addAndMakeVisible (cluster);
        setSize (1600, 1000);
    }
    void paint (juce::Graphics& g) override
    {
        ncstyle::drawChassis (g, getLocalBounds().toFloat());
        ncstyle::drawBrushedPanel (g, getLocalBounds().reduced (7).toFloat(), ncstyle::panelDark(), 8.0f);
        ncstyle::drawCornerScrews (g, getLocalBounds().reduced (7).toFloat(), 22.0f);
        ncstyle::drawArmrest (g, getLocalBounds().removeFromBottom (64).reduced (7, 4).toFloat());
        g.setColour (ncstyle::goldText().withAlpha (0.9f));
        g.setFont (ncstyle::boldFont (13.0f));
        g.drawFittedText (juce::String::fromUTF8 ("NUWORLD INC \u00B7 WORKING TITLE \u2014 PENDING CLEARANCE"),
                          getLocalBounds().removeFromBottom (64), juce::Justification::centred, 1);
    }
    void resized() override
    {
        // SB-7 fix round: the cluster fills its frame at design scale (the
        // design's locked-state screen is one full brushed panel), instead
        // of floating small in the middle of an empty frame.
        cluster.setBounds (getLocalBounds().reduced (26, 22).withTrimmedBottom (70));
    }
};

//==============================================================================
int main (int argc, char* argv[])
{
    if (argc < 6)
    {
        std::printf ("usage: NuConsoleFaceShot <mode> <out.png> <dataDir> <vettedFile> <scannerExe> [scanDir ...]\n");
        return 2;
    }
    const juce::String mode (argv[1]);
    const juce::File outFile { juce::String (argv[2]) };
    const juce::File dataDir { juce::String (argv[3]) };
    const juce::File vettedFile { juce::String (argv[4]) };
    const juce::File scannerExe { juce::String (argv[5]) };
    juce::Array<juce::File> scanDirs;
    for (int i = 6; i < argc; ++i) scanDirs.add (juce::File (juce::String (argv[i])));

    juce::ScopedJuceInitialiser_GUI init;
    BoardLookAndFeel boardLnf;
    juce::LookAndFeel::setDefaultLookAndFeel (&boardLnf);

    if (mode == "interface")
    {
        InterfaceRig rig;
        return writePng (rig, outFile);
    }

    if (mode == "detail")
    {
        DetailRig rig (dataDir, vettedFile, scanDirs, scannerExe);
        juce::AudioBuffer<float> in (8, 512);
        double phase = 0.0;
        auto feedBlocks = [&] (int blocks, double ch1Amp)
        {
            for (int b = 0; b < blocks; ++b)
            {
                in.clear();
                const double amps[8] = { ch1Amp, 0.3, 0.38, 0.38, 0.32, 0.32, 0.22, 0.22 };
                for (int c = 0; c < 8; ++c)
                {
                    auto* d = in.getWritePointer (c);
                    for (int i = 0; i < 512; ++i)
                        d[i] = (float) (amps[c] * std::sin (phase + (110.0 * (c + 1)) * (double) i / 48000.0
                                                           * juce::MathConstants<double>::twoPi + c));
                }
                phase += 512.0 * 110.0 / 48000.0 * juce::MathConstants<double>::twoPi;
                rig.process (in, 512);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (6);
            }
        };
        // CH 1's clip memory, set the honest way: both inserts bypassed
        // (the chain's limiter would otherwise tame the moment), a hot
        // take with the fader up, then bypass off and the fader back to
        // its working level — clip memory is sticky, like a real board.
        auto& ch1Strip = rig.svc->engine.strip (0);
        ch1Strip.inserts[0].bypassed.store (true);
        ch1Strip.inserts[1].bypassed.store (true);
        ch1Strip.faderDb.store (6.0);
        feedBlocks (4, 2.0);
        ch1Strip.inserts[0].bypassed.store (false);
        ch1Strip.inserts[1].bypassed.store (false);
        ch1Strip.faderDb.store (-3.2);
        feedBlocks (5, 2.0);    // the summed strips also set the master over-count
        // two real printed takes for the master take log
        rig.svc->takesDir.createDirectory();
        for (int t = 1; t <= 2; ++t)
        {
            rig.printEngine.startTake (rig.svc->takesDir, "Take " + juce::String (t).paddedLeft ('0', 2),
                                       rig.svc->currentStateName);
            feedBlocks (8, 0.55);
            rig.printEngine.stopTake();
        }
        feedBlocks (10, 0.55);
        rig.ch1->refreshFromEngine();
        rig.master->refreshFromEngine();
        return writePng (rig, outFile);
    }

    MainComponent mc (false);
    mc.setOfflineDeviceDescription (juce::String::fromUTF8 ("Apollo Twin \u00B7 USB"));
    mc.initialiseOffline (dataDir, vettedFile, scanDirs, scannerExe);
    {
        auto& svc = mc.getServices();
        std::printf ("[faceshot] known types: %d, vetted: %d\n",
                     svc.host.getKnownList().getNumTypes(), svc.host.getVettedCount());
        for (int s = 0; s < 2; ++s)
        {
            auto& slot = mc.getEngine().strip (0).inserts[(size_t) s];
            std::printf ("[faceshot] CH1 slot %d: state=%s name=%s reason=%s\n", s + 1,
                         slot.getDisplayState().toRawUTF8(), slot.pluginName.toRawUTF8(),
                         slot.failureReason.toRawUTF8());
        }
    }
    mc.setSize (1920, 1080);
    setDemoBoard (mc);

    if (mode == "main")
    {
        // SB-4 fix round: the main-face master clip bar must show its live
        // over-count ("CLIP ×N — TAP TO CLEAR"), so the snapshot needs real
        // overs on the master. Set them the honest way, exactly as the
        // detail rig does: CH 1's inserts bypassed (the chain's limiter
        // would otherwise tame the moment), a hot take with the fader up,
        // then bypass off and the fader back to its working level — clip
        // memory and the over-count are sticky, like a real board.
        auto& ch1Strip = mc.getEngine().strip (0);
        ch1Strip.inserts[0].bypassed.store (true);
        ch1Strip.inserts[1].bypassed.store (true);
        ch1Strip.faderDb.store (6.0);
        feedAudio (mc, 5, 2.0);
        ch1Strip.inserts[0].bypassed.store (false);
        ch1Strip.inserts[1].bypassed.store (false);
        ch1Strip.faderDb.store (-3.2);
        feedAudio (mc, 21);
        printTwoTakes (mc);
        feedAudio (mc, 10);
        return writePng (mc, outFile);
    }
    if (mode == "missing")
    {
        // Re-check item (Nia): seed the same two real templates as the
        // library render, then RECALL "Sonny Lead Vocal" through the real
        // state path — its CH 3 slot references H-Delay, which is not
        // installed, so the slot lands MISSING and the library's plug-in
        // list shows the MISSING row over the recalled board.
        auto& svc = mc.getServices();
        auto t1 = svc.captureState ("Vocal Tracking");
        ConsoleState::saveToFile (t1, svc.templatesDir.getChildFile ("Vocal Tracking.xml"));
        auto t2 = svc.captureState ("Sonny Lead Vocal");
        t2.strips[2].slots[0].wantedState = SlotState::Loaded;
        t2.strips[2].slots[0].pluginName = "H-Delay";
        t2.strips[2].slots[0].pluginMaker = "Waves";
        t2.strips[2].slots[0].pluginVersion = "14.0";
        ConsoleState::saveToFile (t2, svc.templatesDir.getChildFile ("Sonny Lead Vocal.xml"));
        ConsoleStateData recall;
        if (! ConsoleState::loadFromFile (recall, svc.templatesDir.getChildFile ("Sonny Lead Vocal.xml")))
        { std::printf ("ERROR: recall load failed\n"); return 1; }
        auto missing = svc.applyState (recall);
        std::printf ("[faceshot] recalled 'Sonny Lead Vocal'; missing: %s\n",
                     missing.isEmpty() ? "(none)" : missing.joinIntoString (", ").toRawUTF8());
        feedAudio (mc, 6);
        mc.showLibraryView();   // refreshLibrary rebuilds rows incl. the MISSING row
        return writePng (mc, outFile);
    }
    if (mode == "library" || mode == "dialog")
    {
        // Two real templates through the real save path. The second carries a
        // reference to a plug-in that is not installed, so the library's
        // missing-plugin states show exactly as designed.
        auto& svc = mc.getServices();
        auto t1 = svc.captureState ("Vocal Tracking");
        ConsoleState::saveToFile (t1, svc.templatesDir.getChildFile ("Vocal Tracking.xml"));
        auto t2 = svc.captureState ("Sonny Lead Vocal");
        t2.strips[2].slots[0].wantedState = SlotState::Loaded;
        t2.strips[2].slots[0].pluginName = "H-Delay";
        t2.strips[2].slots[0].pluginMaker = "Waves";
        t2.strips[2].slots[0].pluginVersion = "14.0";
        ConsoleState::saveToFile (t2, svc.templatesDir.getChildFile ("Sonny Lead Vocal.xml"));
        feedAudio (mc, 10);
        mc.showLibraryView();
        if (mode == "dialog") mc.showTemplateSaveDialog();
        return writePng (mc, outFile);
    }
    if (mode == "soundcheck")
    {
        mc.showSoundCheck();
        feedAudio (mc, 30, 0.55);   // live signal while the check is open, so
                                    // the mic + level steps see it for real
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        return writePng (mc, outFile);
    }

    std::printf ("ERROR: unknown mode %s\n", mode.toRawUTF8());
    return 2;
}
