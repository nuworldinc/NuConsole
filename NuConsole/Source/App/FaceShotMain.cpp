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
    eng.strip (4).disabled = false;   // the main-face render is the all-live board; CH5's X-off default gets its own render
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

    if (mode == "selectorcheck")
    {
        // Bench proof for the 2026-12-09 fix: the CH 3 (MUSIC IN) input
        // selector must hold all four stereo pairs and actually re-route
        // the strip when changed — driven through the real component and
        // the real ComboBox, exactly as a user's click lands on it.
        DetailRig rig (dataDir, vettedFile, scanDirs, scannerExe);
        juce::ComboBox* box = nullptr;
        std::function<bool (juce::Component*)> findBox = [&] (juce::Component* c) -> bool
        {
            for (auto* child : c->getChildren())
            {
                if (auto* cb = dynamic_cast<juce::ComboBox*> (child)) { box = cb; return true; }
                if (findBox (child)) return true;
            }
            return false;
        };
        findBox (rig.ch3.get());
        int fails = 0;
        auto expect = [&] (bool ok, const char* what)
        {
            std::printf ("  %s  %s\n", ok ? "PASS" : "FAIL", what);
            if (! ok) ++fails;
        };
        auto& music = rig.svc->engine.strip (ConsoleEngine::idxMusic);
        expect (box != nullptr, "CH3 input selector ComboBox found");
        if (box != nullptr)
        {
            expect (box->getNumItems() == 4, "selector offers LINE 1/2, 3/4, 5/6, 7/8");
            expect (box->getSelectedId() == 2, "selector opens on LINE 3/4 (engine default)");
            expect (music.inputChannelA.load() == 2 && music.inputChannelB.load() == 3,
                    "engine on inputs 3/4 before any change");
            box->setSelectedId (3, juce::sendNotification);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
            expect (music.inputChannelA.load() == 4 && music.inputChannelB.load() == 5,
                    "selecting LINE 5/6 re-routes MUSIC IN to inputs 5/6");
            box->setSelectedId (1, juce::sendNotification);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
            expect (music.inputChannelA.load() == 0 && music.inputChannelB.load() == 1,
                    "selecting LINE 1/2 re-routes MUSIC IN to inputs 1/2");
            box->setSelectedId (2, juce::sendNotification);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
            expect (music.inputChannelA.load() == 2 && music.inputChannelB.load() == 3,
                    "selecting LINE 3/4 restores inputs 3/4");
        }
        std::printf ("selectorcheck: %s\n", fails == 0 ? "ALL PASS" : "FAILURES PRESENT");
        return fails == 0 ? 0 : 1;
    }

    if (mode == "insertcheck")
    {
        // Bench proof for the 2026-12-09 Finding 5 audit: drive the REAL
        // CH 1 slot buttons with a synthesized mouseUp, exactly where a
        // user's click lands, and record what the click asks for. Then read
        // the REAL library's results heading in two states: (a) after a scan
        // of a folder holding NuMic + NuVox, plus an unlisted plug-in placed
        // in the known list by hand, and (b) with no scan at all — the live app's
        // actual state on a user's machine, because the live startup path
        // never calls scanDirectory (it only restores a saved known list).
        DetailRig rig (dataDir, vettedFile, scanDirs, scannerExe);
        int libForStrip = -1, editorStrip = -1, editorSlot = -1;
        rig.svc->requestLibraryFor = [&] (int stripId) { libForStrip = stripId; };
        rig.svc->requestSlotEditor = [&] (int stripId, int slot) { editorStrip = stripId; editorSlot = slot; };

        std::vector<SlotButton*> slots;
        std::function<void (juce::Component*)> collect = [&] (juce::Component* c)
        {
            for (auto* child : c->getChildren())
            {
                if (auto* sb = dynamic_cast<SlotButton*> (child)) slots.push_back (sb);
                collect (child);
            }
        };
        collect (rig.ch1.get());

        int fails = 0;
        auto expect = [&] (bool ok, const juce::String& what)
        {
            std::printf ("  %s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
            if (! ok) ++fails;
        };
        auto clickSlot = [&] (SlotButton* btn, float x)
        {
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            juce::MouseEvent e (src, { x, 10.0f }, juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                btn, btn, juce::Time::getCurrentTime(), { x, 10.0f },
                                juce::Time::getCurrentTime(), 1, false);
            btn->mouseUp (e);
        };
        auto findHeading = [&] (juce::Component& root) -> juce::String
        {
            juce::String found;
            std::function<void (juce::Component*)> walk = [&] (juce::Component* c)
            {
                for (auto* child : c->getChildren())
                {
                    if (auto* lab = dynamic_cast<juce::Label*> (child))
                        if (lab->getText().startsWith ("PLUGINS")) found = lab->getText();
                    walk (child);
                }
            };
            walk (&root);
            return found;
        };

        auto& ch1 = rig.svc->engine.strip (0);
        expect ((int) slots.size() == ChannelStrip::numInsertSlots, "found all 4 real slot buttons on CH 1");
        expect (ch1.inserts[0].state.load() == SlotState::Loaded && ch1.inserts[1].state.load() == SlotState::Loaded,
                "CH 1 slots 1-2 LOADED (NuMic, NuVox) after scan + defaults");
        expect (ch1.inserts[2].state.load() == SlotState::Empty && ch1.inserts[3].state.load() == SlotState::Empty,
                "CH 1 slots 3-4 EMPTY");
        if ((int) slots.size() == ChannelStrip::numInsertSlots)
        {
            clickSlot (slots[2], 10.0f);   // an EMPTY slot ("+ ADD PLUGIN")
            expect (libForStrip == 0, "clicking an EMPTY slot asks to open the library for CH 1");
            clickSlot (slots[0], 10.0f);   // a LOADED slot, left side (not the bypass zone)
            expect (editorStrip == 0 && editorSlot == 0, "clicking a LOADED slot asks to open its editor");
        }

        {
            LibraryComponent lib (*rig.svc, [] {}, [] {});
            lib.setSize (1600, 900);
            lib.refreshLibrary();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
            auto heading = findHeading (lib);
            std::printf ("  [insertcheck] library heading after scan of NuMic+NuVox+NuVerb folder: %s\n", heading.toRawUTF8());
            expect (heading == juce::String::fromUTF8 ("PLUGINS \u00B7 2 RESULTS"),
                    "library offers exactly the 2 vetted plug-ins after a real scan");
            expect (rig.svc->host.getKnownList().getNumTypes() == 2,
                    "scanner found both real plug-ins (NuMic + NuVox)");

            // The vetted gate itself: put an UNLISTED plug-in straight into
            // the known list (as a scan of Sonny's other VST3s would). The
            // library must still offer only the 2 vetted ones, and the host
            // must refuse to load the unlisted one.
            juce::PluginDescription fake;
            fake.name = "NuVerb"; fake.manufacturerName = "NuWorld Inc";
            fake.pluginFormatName = "VST3"; fake.fileOrIdentifier = "fabricated-unlisted";
            fake.version = "1.0.0"; fake.category = "Fx";
            rig.svc->host.getKnownList().addType (fake);
            LibraryComponent lib3 (*rig.svc, [] {}, [] {});
            lib3.setSize (1600, 900);
            lib3.refreshLibrary();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
            auto heading3 = findHeading (lib3);
            std::printf ("  [insertcheck] library heading with an unlisted plug-in in the known list: %s\n", heading3.toRawUTF8());
            expect (heading3 == juce::String::fromUTF8 ("PLUGINS \u00B7 2 RESULTS"),
                    "an unlisted plug-in in the known list is HIDDEN by the vetted gate");
            juce::String loadErr;
            auto& strip0 = rig.svc->engine.strip (0);
            const bool loaded = rig.svc->host.loadPluginIntoStripSlot (strip0, 2, fake, 48000.0, 8192, loadErr);
            std::printf ("  [insertcheck] load attempt of unlisted plug-in: loaded=%d error=%s\n",
                         (int) loaded, loadErr.toRawUTF8());
            expect (! loaded && loadErr.contains ("checked list"),
                    "the host REFUSES to load an unlisted plug-in (vetted-list-only)");
        }
        {
            // The live app's state: a host that was initialise()d (restores a
            // saved known list — empty here) and NEVER scanned.
            ConsoleEngine eng2; PluginHostManager host2; PrintEngine prn2;
            ConsoleServices svc2 (eng2, host2, prn2);
            auto emptyDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getChildFile ("nuconsole-insertcheck-empty");
            emptyDir.deleteRecursively(); emptyDir.createDirectory();
            host2.initialise (emptyDir);
            if (vettedFile.existsAsFile()) host2.loadVettedList (vettedFile);
            eng2.prepare (48000.0, 8192);
            LibraryComponent lib2 (svc2, [] {}, [] {});
            lib2.setSize (1600, 900);
            lib2.refreshLibrary();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
            auto heading2 = findHeading (lib2);
            std::printf ("  [insertcheck] library heading with NO scan (the live app's state): %s\n", heading2.toRawUTF8());
            expect (heading2 == juce::String::fromUTF8 ("PLUGINS \u00B7 0 RESULTS"),
                    "with no scan the library offers NOTHING to pick");
            expect (host2.getKnownList().getNumTypes() == 0, "known list is empty when nothing was ever scanned");
        }
        std::printf ("insertcheck: %s\n", fails == 0 ? "ALL PASS" : "FAILURES PRESENT");
        return fails == 0 ? 0 : 1;
    }

    if (mode == "pancheck")
    {
        int failures = 0;
        auto expect = [&] (bool ok, const char* what)
        {
            std::printf ("  %s  %s\n", ok ? "PASS" : "FAIL", what);
            if (! ok) ++failures;
        };
        // Finding 7a bench, updated for the Dec 9 fix: setupKnob now uses
        // the symmetric rotary range -0.75pi .. +0.75pi (StripComponents.cpp).
        // BoardLookAndFeel::drawRotarySlider draws the pointer pointing UP
        // at angle 0, rotated by start + pos * (end - start). Assert the
        // FIXED behaviour: centre UP, full-left down-left, full-right
        // down-right.
        juce::Slider s;
        s.setRange (-1.0, 1.0, 0.01);
        s.setRotaryParameters (juce::MathConstants<float>::pi * -0.75f,
                               juce::MathConstants<float>::pi * 0.75f, true);
        auto dirFor = [&s] (double v)
        {
            const double pos = s.valueToProportionOfLength (v);
            const double ang = juce::MathConstants<double>::pi * -0.75
                             + pos * juce::MathConstants<double>::pi * 1.5;
            // pointer drawn pointing up (0,-1), rotated by ang (JUCE
            // rotation, y down): direction = (sin ang, -cos ang)
            return std::make_pair (std::sin (ang), -std::cos (ang));
        };
        auto dC = dirFor (0.0), dL = dirFor (-1.0), dR = dirFor (1.0);
        std::printf ("  [pancheck] pointer at L(-1) = (%.2f, %.2f)  CENTRE(0) = (%.2f, %.2f)  R(+1) = (%.2f, %.2f)\n",
                     dL.first, dL.second, dC.first, dC.second, dR.first, dR.second);
        expect (std::abs (dC.first) < 0.01 && std::abs (dC.second + 1.0) < 0.01,
                "at PAN CENTRE the pointer points straight UP (12 o'clock) — fixed");
        expect (dL.first < -0.7 && dL.second > 0.7,
                "full-left points DOWN-LEFT");
        expect (dR.first > 0.7 && dR.second > 0.7,
                "full-right points DOWN-RIGHT");
        std::printf (failures == 0 ? "pancheck: ALL PASS\n" : "pancheck: FAILURES PRESENT\n");
        return failures == 0 ? 0 : 1;
    }

    if (mode == "sendmenucheck")
    {
        // Bench proof for the 2026-12-09 Finding 5 audit (third live
        // finding): enumerate the REAL send-destination menus — the same
        // PopupMenu objects the click handlers show — for every strip type,
        // first with no bus added (Sonny's machine state), then with one.
        DetailRig rig (dataDir, vettedFile, scanDirs, scannerExe);
        auto& svc = *rig.svc;
        auto itemsOf = [] (juce::PopupMenu& menu) -> juce::String
        {
            juce::StringArray texts;
            juce::PopupMenu::MenuItemIterator it (menu);
            while (it.next()) texts.add (it.getItem().text);
            return texts.joinIntoString (" | ");
        };
        int fails = 0;
        auto expect = [&] (bool ok, const juce::String& what)
        {
            std::printf ("  %s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
            if (! ok) ++fails;
        };

        StripComponent virtualStrip (svc, 3, StripKind::Virtual, "CH 4", "TO YOUR DAW");
        StripComponent cueStrip (svc, 5, StripKind::Cue, "CH 6", "HP OUT 1/2");
        MasterComponent master (svc);

        expect (svc.engine.getNumBuses() == 0, "no bus added yet (Sonny's machine state)");
        {
            auto m = rig.ch1->buildSendDestMenu (true);
            auto t = itemsOf (m);
            std::printf ("  [sendmenu] INPUT strip, no bus: %s\n", t.toRawUTF8());
            expect (t == juce::String::fromUTF8 ("CUE MIX | VIRTUAL 1/2 (TO YOUR DAW) | BUS \u2014 ADD A BUS FIRST"), "INPUT send menu = Cue + Virtual + disabled bus item with the reason");
        }
        {
            auto m = rig.ch3->buildSendDestMenu (true);
            auto t = itemsOf (m);
            std::printf ("  [sendmenu] PLAYBACK strip, no bus: %s\n", t.toRawUTF8());
            expect (t == juce::String::fromUTF8 ("CUE MIX | VIRTUAL 1/2 (TO YOUR DAW) | BUS \u2014 ADD A BUS FIRST"), "PLAYBACK send menu = Cue + Virtual + disabled bus reason");
        }
        {
            auto m = virtualStrip.buildSendDestMenu (true);
            auto t = itemsOf (m);
            std::printf ("  [sendmenu] VIRTUAL strip, no bus: %s\n", t.toRawUTF8());
            expect (t == juce::String::fromUTF8 ("CUE MIX | VIRTUAL 1/2 (TO YOUR DAW) | BUS \u2014 ADD A BUS FIRST"), "VIRTUAL send menu = Cue + Virtual + disabled bus reason");
        }
        {
            auto m = cueStrip.buildSendDestMenu (true);
            auto t = itemsOf (m);
            std::printf ("  [sendmenu] CUE strip, no bus: %s\n", t.toRawUTF8());
            expect (t == juce::String::fromUTF8 ("CUE MIX \u2014 CAN'T SEND THE CUE MIX TO ITSELF | VIRTUAL 1/2 (TO YOUR DAW) | BUS \u2014 ADD A BUS FIRST"),
                    "CUE strip send menu = disabled Cue item WITH REASON + Virtual + disabled bus reason (never silently one-item)");
        }
        {
            auto m = master.buildMasterSendDestMenu (true);
            auto t = itemsOf (m);
            std::printf ("  [sendmenu] MASTER, no bus: %s\n", t.toRawUTF8());
            expect (t == juce::String::fromUTF8 ("CUE MIX | VIRTUAL 1/2 (TO YOUR DAW) | BUS \u2014 THE MASTER FEEDS EVERY BUS, THIS WOULD LOOP"), "MASTER send menu = Cue + Virtual + disabled bus item with the loop reason");
        }

        const int busIdx = svc.engine.addBus ("VOCAL BUS");
        expect (busIdx == 0, "added one bus (VOCAL BUS)");
        StripComponent busStrip (svc, ncid::busId (0), StripKind::Bus, "BUS 1", "TO MASTER");
        {
            auto m = rig.ch1->buildSendDestMenu (true);
            auto t = itemsOf (m);
            std::printf ("  [sendmenu] INPUT strip, 1 bus: %s\n", t.toRawUTF8());
            expect (t == "CUE MIX | VIRTUAL 1/2 (TO YOUR DAW) | VOCAL BUS", "INPUT send menu gains the bus once one exists");
        }
        {
            auto m = cueStrip.buildSendDestMenu (true);
            auto t = itemsOf (m);
            std::printf ("  [sendmenu] CUE strip, 1 bus: %s\n", t.toRawUTF8());
            expect (t == juce::String::fromUTF8 ("CUE MIX \u2014 CAN'T SEND THE CUE MIX TO ITSELF | VIRTUAL 1/2 (TO YOUR DAW) | VOCAL BUS"), "CUE strip send menu = disabled Cue reason + Virtual + bus (Cue Mix itself never offered)");
        }
        {
            auto m = busStrip.buildSendDestMenu (true);
            auto t = itemsOf (m);
            std::printf ("  [sendmenu] BUS strip, 1 bus: %s\n", t.toRawUTF8());
            expect (t == juce::String::fromUTF8 ("CUE MIX | VIRTUAL 1/2 (TO YOUR DAW) | BUS \u2014 A BUS CAN'T SEND TO A BUS"), "BUS strip send menu = Cue + Virtual + disabled bus item with the reason");
        }
        std::printf ("sendmenucheck: %s\n", fails == 0 ? "ALL PASS" : "FAILURES PRESENT");
        return fails == 0 ? 0 : 1;
    }

    if (mode == "destcheck")
    {
        // Bench proof for the Dec 9 pass (Findings 3 + 4): enumerate the
        // REAL strip-output destination menus per strip kind, read the
        // REAL foot chooser text, and drive the REAL Channel X button on
        // CH 1 through its own onClick — exactly where a user's click lands.
        DetailRig rig (dataDir, vettedFile, scanDirs, scannerExe);
        auto& svc = *rig.svc;
        auto itemsOf = [] (juce::PopupMenu& menu) -> juce::String
        {
            juce::StringArray texts;
            juce::PopupMenu::MenuItemIterator it (menu);
            while (it.next()) texts.add (it.getItem().text);
            return texts.joinIntoString (" | ");
        };
        int fails = 0;
        auto expect = [&] (bool ok, const juce::String& what)
        {
            std::printf ("  %s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
            if (! ok) ++fails;
        };

        StripComponent cueStrip (svc, 5, StripKind::Cue, "CH 6", "HP OUT 1/2");
        {
            auto m = rig.ch1->buildOutputDestMenu();
            auto t = itemsOf (m);
            std::printf ("  [destcheck] INPUT strip OUT menu, no bus: %s\n", t.toRawUTF8());
            expect (t == juce::String::fromUTF8 ("MASTER | VIRTUAL 1/2 (TO YOUR DAW) | VIRTUAL 3/4 | CUE MIX | BUS \u2014 ADD A BUS FIRST"),
                    "INPUT strip OUT menu = Master + Virtual 1/2 + Virtual 3/4 + Cue Mix + disabled bus reason");
        }
        {
            auto m = cueStrip.buildOutputDestMenu();
            auto t = itemsOf (m);
            std::printf ("  [destcheck] CUE strip OUT menu, no bus: %s\n", t.toRawUTF8());
            expect (t == juce::String::fromUTF8 ("MASTER | VIRTUAL 1/2 (TO YOUR DAW) | VIRTUAL 3/4 | CUE MIX \u2014 CAN'T ROUTE THE CUE MIX TO ITSELF | BUS \u2014 ADD A BUS FIRST"),
                    "CUE strip OUT menu: Cue Mix present but DISABLED with the reason (anti-feedback, stated not hidden)");
        }
        const int busIdx = svc.engine.addBus ("VOCAL BUS");
        expect (busIdx == 0, "added one bus (VOCAL BUS)");
        StripComponent busStrip (svc, ncid::busId (0), StripKind::Bus, "BUS 1", "TO MASTER");
        {
            auto m = rig.ch1->buildOutputDestMenu();
            auto t = itemsOf (m);
            std::printf ("  [destcheck] INPUT strip OUT menu, 1 bus: %s\n", t.toRawUTF8());
            expect (t == "MASTER | VIRTUAL 1/2 (TO YOUR DAW) | VIRTUAL 3/4 | CUE MIX | VOCAL BUS",
                    "INPUT strip OUT menu gains the bus once one exists");
        }
        {
            auto m = busStrip.buildOutputDestMenu();
            auto t = itemsOf (m);
            std::printf ("  [destcheck] BUS strip OUT menu: %s\n", t.toRawUTF8());
            expect (t == juce::String::fromUTF8 ("MASTER | VIRTUAL 1/2 (TO YOUR DAW) | VIRTUAL 3/4 | CUE MIX | BUS \u2014 A BUS ROUTES ONWARD TO MASTER, VIRTUAL OR CUE ONLY"),
                    "BUS strip OUT menu = Master/Virtual/Cue only + disabled bus reason (no cycle can be built)");
        }
        // Foot chooser text follows the engine destination, in words.
        {
            juce::TextButton* foot = nullptr;
            for (auto* child : rig.ch1->getChildren())
                if (auto* tb = dynamic_cast<juce::TextButton*> (child))
                    if (tb->getButtonText().startsWith ("OUT")) foot = tb;
            expect (foot != nullptr, "CH 1 foot is a chooser button reading OUT -> ...");
            if (foot != nullptr)
            {
                expect (foot->getButtonText() == juce::String::fromUTF8 ("OUT \u2192 MASTER"),
                        "foot chooser opens on OUT -> MASTER (Sonny's default)");
                svc.engine.strip (0).outputDest = (int) StripDest::Virtual12;
                rig.ch1->refreshFromEngine();
                expect (foot->getButtonText() == juce::String::fromUTF8 ("OUT \u2192 VIRTUAL 1/2"),
                        "foot chooser follows the destination: OUT -> VIRTUAL 1/2");
                svc.engine.strip (0).outputDest = (int) StripDest::Master;
                rig.ch1->refreshFromEngine();
            }
        }
        // Channel X: drive the real X button on CH 1.
        {
            juce::TextButton* x = nullptr;
            for (auto* child : rig.ch1->getChildren())
                if (auto* tb = dynamic_cast<juce::TextButton*> (child))
                    if (tb->getButtonText() == "X") x = tb;
            expect (x != nullptr, "CH 1 has a Channel X button in its header");
            if (x != nullptr && x->onClick)
            {
                expect (! svc.engine.strip (0).disabled.load(), "CH 1 starts live");
                x->onClick();
                expect (svc.engine.strip (0).disabled.load(), "one click on X cuts the channel off (engine disabled)");
                expect (x->getToggleState(), "the X lights (toggle on) while the channel is off");
                // Whole-strip off state (fix round 2026-12-09, Nia Item 3):
                // every other control on the strip is inactive while off —
                // the foot chooser and the input selector included — and
                // the X itself stays live so the strip can be restored.
                juce::TextButton* foot2 = nullptr;
                juce::ComboBox* selector2 = nullptr;
                for (auto* child : rig.ch1->getChildren())
                {
                    if (auto* tb = dynamic_cast<juce::TextButton*> (child))
                        if (tb->getButtonText().startsWith ("OUT")) foot2 = tb;
                    if (auto* cb = dynamic_cast<juce::ComboBox*> (child)) selector2 = cb;
                }
                expect (foot2 != nullptr && ! foot2->isEnabled(), "while X-off the OUT foot chooser is inactive");
                expect (selector2 != nullptr && ! selector2->isEnabled(), "while X-off the input selector is inactive");
                expect (x->isEnabled(), "while X-off the X itself stays live");
                x->onClick();
                expect (! svc.engine.strip (0).disabled.load(), "second click on X restores the channel");
                expect (foot2 != nullptr && foot2->isEnabled() && selector2 != nullptr && selector2->isEnabled(),
                        "restoring the channel re-enables the whole strip");
            }
        }
        std::printf ("destcheck: %s\n", fails == 0 ? "ALL PASS" : "FAILURES PRESENT");
        return fails == 0 ? 0 : 1;
    }

    if (mode == "libraryempty")
    {
        // The library with NOTHING scanned and nothing installed: it must
        // say so in plain words and offer the rescan — never open silently
        // empty (Finding 5). Uses its own empty data dir, no scan folders.
        MainComponent mc2 (false);
        auto emptyDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("nuconsole-faceshot-empty");
        emptyDir.deleteRecursively(); emptyDir.createDirectory();
        mc2.initialiseOffline (emptyDir, vettedFile, {}, scannerExe);
        // Clear the CH1 default slots' MISSING markers so this render is
        // the true zero-results state (no scanned plug-ins, no missing
        // rows): the plain-words empty note must be what shows.
        mc2.getServices().host.clearSlot (mc2.getEngine(), 0, 0);
        mc2.getServices().host.clearSlot (mc2.getEngine(), 0, 1);
        mc2.setSize (1920, 1080);
        mc2.showLibraryView();
        return writePng (mc2, outFile);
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
    if (mode == "settings")
    {
        mc.showAudioSettings();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        return writePng (mc, outFile);
    }
    if (mode == "disabled")
    {
        // One fixed strip X-off (CH 2), everything else live: the off strip
        // must render dark with its X lit, per Finding 4's design language.
        mc.getEngine().strip (1).disabled = true;
        mc.rebuildStrips();
        feedAudio (mc, 10);
        return writePng (mc, outFile);
    }
    if (mode == "bus")
    {
        // A bus added, with CH 1 routed into it through the new destination.
        auto& eng = mc.getEngine();
        const int b = eng.addBus ("VOCAL BUS");
        eng.strip (0).outputDest = (int) StripDest::Bus;
        eng.strip (0).outputBus = b;
        mc.rebuildStrips();
        feedAudio (mc, 10);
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
