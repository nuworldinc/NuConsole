//==============================================================================
// NuConsoleTest — headless verification harness for Stage A (same pattern
// as NuMicTest). Proves, on the real engine:
//  (a) silence in -> silence out
//  (b) known signal through an empty strip chain is bit-exact at unity
//      (the internal half of Duke's null test; the vs-DAW half is Stage C)
//  (c) fader dB law exact via the readout value path (-3.2 dB)
//  (d) print engine writes both WAVs, correct lengths, DRY = pre-insert,
//      WET = print-path render
//  (e) template save -> mutate -> recall restores state; recall with a
//      missing plug-in yields a MISSING slot passing dry audio, no crash
//  (f) mono->stereo split + pan placement math
//  (g) solo-safe behaviour: soloing CH1 does not mute the cue feed
//  (h) PRINT-ONLY flag over the singable latency threshold: strip leaves
//      the monitor path, stays in the print path
//==============================================================================
#include <JuceHeader.h>
#include "../Source/Engine/ConsoleEngine.h"
#include "../Source/Engine/ConsoleState.h"
#include "../Source/Hosting/PluginHost.h"
#include "../Source/Print/PrintEngine.h"
#include "../Source/App/BoardStyle.h"   // ncreadout helpers (Stage B typed-value path)
#include <cmath>
#include <iostream>

static int failures = 0, checks = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks;
    std::cout << (ok ? "  PASS  " : "  FAIL  ") << what << "\n";
    if (! ok) ++failures;
}

class GainProcessor : public IInsertProcessor
{
public:
    explicit GainProcessor (double g) : gain (g) {}
    void prepare (double, int) override {}
    void processBlock (juce::AudioBuffer<double>& b) override
    {
        for (int c = 0; c < b.getNumChannels(); ++c)
        {
            auto* d = b.getWritePointer (c);
            for (int i = 0; i < b.getNumSamples(); ++i) d[i] *= gain;
        }
    }
    int getLatencySamples() const override { return 0; }
    juce::String getName() const override { return "TestGain"; }
private:
    double gain;
};

class LatencyProcessor : public IInsertProcessor
{
public:
    explicit LatencyProcessor (int lat) : latency (lat) {}
    void prepare (double, int) override {}
    void processBlock (juce::AudioBuffer<double>&) override {} // reports latency, passes audio
    int getLatencySamples() const override { return latency; }
    juce::String getName() const override { return "TestLatency"; }
private:
    int latency;
};

static constexpr double SR = 48000.0;
static constexpr int BLK = 512;

struct Rig
{
    ConsoleEngine engine;
    juce::AudioBuffer<float> in, mon, prn, cue;
    Rig()
    {
        in.setSize (8, BLK); mon.setSize (2, BLK); prn.setSize (2, BLK); cue.setSize (2, BLK);
        engine.prepare (SR, BLK);
    }
    void run() { engine.processBlock (in, mon, prn, cue); }
    void fillSine (int ch, double amp, double phase0 = 0.0)
    {
        auto* d = in.getWritePointer (ch);
        for (int i = 0; i < BLK; ++i)
            d[i] = (float) (amp * std::sin (phase0 + i * 0.05));
    }
};

static double maxAbs (const juce::AudioBuffer<float>& b, int ch)
{
    double m = 0; const auto* d = b.getReadPointer (ch);
    for (int i = 0; i < b.getNumSamples(); ++i) m = juce::jmax (m, (double) std::abs (d[i]));
    return m;
}
static bool allZero (const juce::AudioBuffer<float>& b)
{
    for (int c = 0; c < b.getNumChannels(); ++c) if (maxAbs (b, c) != 0.0) return false;
    return true;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    std::cout << "NuConsoleTest — Stage A engine/hosting/print checks\n";

    // (a) silence ------------------------------------------------------------
    {
        Rig r;
        r.in.clear(); r.run();
        check (allZero (r.mon) && allZero (r.prn) && allZero (r.cue), "(a) silence in -> silence out on monitor, print and cue");
    }

    // (b) bit-exact at unity ---------------------------------------------------
    {
        Rig r;
        r.in.clear();
        r.fillSine (2, 0.7); r.fillSine (3, 0.5, 1.0);
        juce::AudioBuffer<float> expected (2, BLK);
        expected.copyFrom (0, 0, r.in, 2, 0, BLK);
        expected.copyFrom (1, 0, r.in, 3, 0, BLK);
        r.run();
        bool exact = true;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < BLK; ++i)
                if (r.prn.getReadPointer (c)[i] != expected.getReadPointer (c)[i]) exact = false;
        check (exact, "(b) empty stereo strip at unity is bit-exact (internal null)");
    }

    // (c) fader dB law -----------------------------------------------------------
    {
        Rig r;
        r.in.clear();
        for (int c : { 2, 3 })
        {
            auto* d = r.in.getWritePointer (c);
            for (int i = 0; i < BLK; ++i) d[i] = 0.5f;
        }
        r.engine.strip (ConsoleEngine::idxMusic).setFaderDb (-3.2); // readout value path
        r.run();
        const double expected = 0.5 * std::pow (10.0, -3.2 / 20.0);
        const double got = r.prn.getReadPointer (0)[100];
        check (std::abs (got - expected) < 1e-6,
               "(c) fader -3.2 dB law exact (expected " + juce::String (expected, 6)
               + ", got " + juce::String (got, 6) + ")");
        check (std::abs (r.engine.strip (ConsoleEngine::idxMusic).getFaderDb() - (-3.2)) < 1e-12,
               "(c) readout value round-trips exactly");
    }

    // (f) mono->stereo + pan -------------------------------------------------------
    {
        Rig r;
        r.in.clear(); r.fillSine (0, 0.8);
        auto& ch1 = r.engine.strip (ConsoleEngine::idxVocal);
        ch1.pan = -1.0; r.run();
        check (maxAbs (r.prn, 1) == 0.0 && maxAbs (r.prn, 0) > 0.5, "(f) mono pan hard-left: right is silent, left carries");
        ch1.pan = 1.0; r.run();
        check (maxAbs (r.prn, 0) == 0.0 && maxAbs (r.prn, 1) > 0.5, "(f) mono pan hard-right: left is silent, right carries");
        ch1.pan = 0.0; r.run();
        bool equal = true;
        for (int i = 0; i < BLK; ++i)
            if (r.prn.getReadPointer (0)[i] != r.prn.getReadPointer (1)[i]) equal = false;
        check (equal, "(f) mono pan centre: identical split to both sides");
    }

    // (g) solo-safe cue --------------------------------------------------------------
    {
        Rig r;
        r.in.clear();
        r.fillSine (2, 0.6); r.fillSine (3, 0.6, 0.7);
        auto& music = r.engine.strip (ConsoleEngine::idxMusic);
        music.sendA = 1.0;
        r.engine.strip (ConsoleEngine::idxVocal).solo = true;   // solo an unrelated, silent strip
        r.run();
        check (maxAbs (r.cue, 0) > 0.4, "(g) cue feed still carries CH3 send while CH1 is soloed");
        check (allZero (r.mon), "(g) solo-in-place: monitor hears only the soloed (silent) strip");
        bool cueMatches = true;
        for (int i = 0; i < BLK; ++i)
            if (std::abs (r.cue.getReadPointer (0)[i] - r.in.getReadPointer (2)[i]) > 1e-6) cueMatches = false;
        check (cueMatches, "(g) cue content equals the pre-fader send at unity");
    }

    // (h) PRINT-ONLY ------------------------------------------------------------------
    {
        Rig r;
        auto& ch1 = r.engine.strip (ConsoleEngine::idxVocal);
        auto& slot = ch1.inserts[0];
        slot.processor = std::make_unique<LatencyProcessor> (600); // 12.5 ms @ 48k
        slot.state = SlotState::Loaded; slot.pluginName = "TestLatency";
        r.engine.prepare (SR, BLK);
        check (r.engine.isPrintOnly (ConsoleEngine::idxVocal), "(h) 12.5 ms insert latency flags the strip PRINT-ONLY (>10 ms)");
        r.in.clear(); r.fillSine (0, 0.8);
        r.run();
        check (maxAbs (r.prn, 0) > 0.3, "(h) PRINT-ONLY strip still prints");
        check (allZero (r.mon), "(h) PRINT-ONLY strip is out of the monitor path");
        slot.processor = std::make_unique<LatencyProcessor> (100); // 2.08 ms
        r.engine.prepare (SR, BLK);
        check (! r.engine.isPrintOnly (ConsoleEngine::idxVocal), "(h) 2.08 ms insert latency stays live-safe");
    }

    // (d) print engine -------------------------------------------------------------------
    {
        Rig r;
        auto& music = r.engine.strip (ConsoleEngine::idxMusic);
        auto& slot = music.inserts[0];
        slot.processor = std::make_unique<GainProcessor> (0.5);
        slot.state = SlotState::Loaded; slot.pluginName = "TestGain";
        r.engine.prepare (SR, BLK);
        r.engine.setPrintStripIndex (ConsoleEngine::idxMusic);

        PrintEngine pe;
        pe.prepare (SR);
        r.engine.attachPrintEngine (&pe);
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile ("nuconsole-test-takes");
        dir.deleteRecursively(); dir.createDirectory();
        check (pe.startTake (dir, "take1", "Tracking"), "(d) print take starts");
        const int blocks = 10;
        for (int b = 0; b < blocks; ++b)
        {
            r.in.clear(); r.fillSine (2, 0.6, b * 0.3); r.fillSine (3, 0.4, b * 0.5);
            r.run();
        }
        pe.stopTake();
        check (pe.getOverrunBlocks() == 0, "(d) no writer overruns on this machine");

        juce::AudioFormatManager fm; fm.registerBasicFormats();
        auto readFile = [&] (const juce::String& name, juce::AudioBuffer<float>& dest) -> int64_t
        {
            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (dir.getChildFile (name)));
            if (reader == nullptr) return -1;
            dest.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&dest, 0, (int) reader->lengthInSamples, 0, true, true);
            return reader->lengthInSamples;
        };
        juce::AudioBuffer<float> wet, dry;
        const auto wetLen = readFile ("take1_WET.wav", wet);
        const auto dryLen = readFile ("take1_DRY.wav", dry);
        check (wetLen == blocks * BLK && dryLen == blocks * BLK,
               "(d) both WAVs written with correct length (" + juce::String (wetLen) + " frames)");
        // Rebuild the expected source (block b phase offsets as fed above)
        bool dryOk = wetLen > 0, wetOk = wetLen > 0;
        for (int i = 0; i < (int) wetLen && dryOk && wetOk; ++i)
        {
            const int b = i / BLK, k = i % BLK;
            const double src = 0.6 * std::sin (b * 0.3 + k * 0.05);
            if (std::abs (dry.getReadPointer (0)[i] - src) > 1e-4) dryOk = false;
            if (std::abs (wet.getReadPointer (0)[i] - src * 0.5) > 1e-4) wetOk = false;
        }
        check (dryOk, "(d) DRY file equals the pre-insert signal");
        check (wetOk, "(d) WET file equals the print-path render (x0.5 insert)");
        check (pe.getTakeLog().size() == 1 && pe.getTakeLog()[0].wetFileName == "take1_WET.wav"
               && pe.getTakeLog()[0].templateName == "Tracking",
               "(d) take log records time, both file names and template");
        r.engine.attachPrintEngine (nullptr);
    }

    // (d2) mono print regression (Duke Stage C §3 defect) --------------------------------
    // A MONO print strip (CH1, the default vocal strip) must print its DRY
    // safety file stereo-carried: DRY L == DRY R == the pre-insert mono
    // signal. Before the fix, DRY R was digital silence on every frame.
    {
        Rig r;
        auto& ch1 = r.engine.strip (ConsoleEngine::idxVocal); // mono by default
        auto& slot = ch1.inserts[0];
        slot.processor = std::make_unique<GainProcessor> (0.5);
        slot.state = SlotState::Loaded; slot.pluginName = "TestGain";
        ch1.pan = 0.0; // centre: WET pan law splits the mono source equally
        r.engine.prepare (SR, BLK);
        r.engine.setPrintStripIndex (ConsoleEngine::idxVocal);
        check (! ch1.stereo.load(), "(d2) print strip under test is mono (CH1)");

        PrintEngine pe;
        pe.prepare (SR);
        r.engine.attachPrintEngine (&pe);
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile ("nuconsole-test-takes-mono");
        dir.deleteRecursively(); dir.createDirectory();
        check (pe.startTake (dir, "mono1", "Tracking"), "(d2) mono print take starts");
        const int blocks = 10;
        for (int b = 0; b < blocks; ++b)
        {
            r.in.clear(); r.fillSine (0, 0.6, b * 0.3);
            r.run();
        }
        pe.stopTake();
        check (pe.getOverrunBlocks() == 0, "(d2) no writer overruns on the mono take");

        juce::AudioFormatManager fm; fm.registerBasicFormats();
        auto readFile = [&] (const juce::String& name, juce::AudioBuffer<float>& dest) -> int64_t
        {
            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (dir.getChildFile (name)));
            if (reader == nullptr) return -1;
            dest.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&dest, 0, (int) reader->lengthInSamples, 0, true, true);
            return reader->lengthInSamples;
        };
        juce::AudioBuffer<float> wet, dry;
        const auto wetLen = readFile ("mono1_WET.wav", wet);
        const auto dryLen = readFile ("mono1_DRY.wav", dry);
        check (wetLen == blocks * BLK && dryLen == wetLen,
               "(d2) mono WET and DRY WAVs have identical lengths (" + juce::String (dryLen) + " frames)");
        bool dryMirror = dryLen > 0, dryOk = dryLen > 0, wetOk = wetLen > 0;
        const double centrePan = std::cos (juce::MathConstants<double>::pi * 0.25); // 0.7071
        for (int i = 0; i < (int) dryLen && (dryMirror || dryOk || wetOk); ++i)
        {
            const int b = i / BLK, k = i % BLK;
            const double src = 0.6 * std::sin (b * 0.3 + k * 0.05); // pre-insert mono signal
            if (dry.getReadPointer (0)[i] != dry.getReadPointer (1)[i]) dryMirror = false;
            if (std::abs (dry.getReadPointer (0)[i] - src) > 1e-4
                || std::abs (dry.getReadPointer (1)[i] - src) > 1e-4) dryOk = false;
            if (std::abs (wet.getReadPointer (0)[i] - src * 0.5 * centrePan) > 1e-4
                || std::abs (wet.getReadPointer (1)[i] - src * 0.5 * centrePan) > 1e-4) wetOk = false;
        }
        check (dryMirror, "(d2) DRY L == DRY R on every frame (mono dry mirrored, no silent right channel)");
        check (dryOk, "(d2) DRY L and R both equal the pre-insert mono signal");
        check (wetOk, "(d2) WET L/R both carry the print render (x0.5 insert, centre-pan law)");
        r.engine.attachPrintEngine (nullptr);
    }

    // (e) template save / recall / missing -------------------------------------------------
    {
        Rig r;
        PluginHostManager host;
        auto dataDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                           .getChildFile ("nuconsole-test-hostdata");
        dataDir.deleteRecursively();
        host.initialise (dataDir);
        auto vettedFile = dataDir.getChildFile ("vetted.txt");
        vettedFile.replaceWithText ("NuMic | NuWorld Inc\nNuVox | NuWorld Inc\n");
        host.loadVettedList (vettedFile);

        ConsoleStateData data;
        data.stateName = "Test Template";
        for (int i = 0; i < ConsoleEngine::numStrips; ++i)
        {
            data.strips[(size_t) i].name = r.engine.strip (i).defaultName;
            data.strips[(size_t) i].stereo = r.engine.strip (i).stereo.load();
            data.strips[(size_t) i].inputChannelA = r.engine.strip (i).inputChannelA.load();
            data.strips[(size_t) i].inputChannelB = r.engine.strip (i).inputChannelB.load();
        }
        data.strips[ConsoleEngine::idxMusic].name = "Keys";
        data.strips[ConsoleEngine::idxMusic].faderDb = -7.5;
        data.strips[ConsoleEngine::idxVocal].slots[0].wantedState = SlotState::Loaded;
        data.strips[ConsoleEngine::idxVocal].slots[0].pluginName = "NoSuchPlugin XYZ";
        data.strips[ConsoleEngine::idxVocal].slots[0].pluginMaker = "Nobody";

        auto file = dataDir.getChildFile ("template.xml");
        check (ConsoleState::saveToFile (data, file), "(e) template saves to file");
        ConsoleStateData loaded;
        check (ConsoleState::loadFromFile (loaded, file)
               && loaded.strips[ConsoleEngine::idxMusic].faderDb == -7.5,
               "(e) template loads back with fader value intact");

        // Mutate the engine, then recall.
        r.engine.strip (ConsoleEngine::idxMusic).setFaderDb (0.0);
        r.engine.strip (ConsoleEngine::idxMusic).name = "MUTATED";
        ConsoleState::applyNonPluginState (r.engine, loaded);
        auto missing = host.resolveSlotsFromState (r.engine, loaded, SR, BLK);
        check (std::abs (r.engine.strip (ConsoleEngine::idxMusic).getFaderDb() - (-7.5)) < 1e-12
               && r.engine.strip (ConsoleEngine::idxMusic).name == "Keys",
               "(e) recall restores fader dB and track name plate");
        auto& slot0 = r.engine.strip (ConsoleEngine::idxVocal).inserts[0];
        check (slot0.state.load() == SlotState::Missing
               && slot0.getDisplayState().contains ("MISSING"),
               "(e) uninstalled plug-in recalls as MISSING slot (" + slot0.getDisplayState() + ")");
        check (missing.contains ("NoSuchPlugin XYZ"), "(e) recall reports the missing plug-in by name");

        // Missing slot passes dry audio, no crash:
        r.in.clear(); r.fillSine (0, 0.8);
        r.run();
        check (maxAbs (r.prn, 0) > 0.3, "(e) MISSING slot passes dry audio");

        // CH1 defaults with nothing installed: MISSING, never crash.
        host.applyCh1Defaults (r.engine, SR, BLK);
        check (r.engine.strip (ConsoleEngine::idxVocal).inserts[0].state.load() == SlotState::Missing
               && r.engine.strip (ConsoleEngine::idxVocal).inserts[1].state.load() == SlotState::Missing,
               "(e) CH1 defaults come up MISSING when our plug-ins are absent");
        host.shutdown();
    }

    // Presets + exposure sanity ----------------------------------------------------------------
    {
        auto tracking = ConsoleState::makeTrackingPreset();
        auto review = ConsoleState::makeReviewPreset();
        check (tracking.preferredBufferSize == 128 && ! tracking.fullChainInMonitor
               && review.preferredBufferSize >= 512 && review.fullChainInMonitor,
               "presets: Tracking (128, live chain) and Review (512-1024, full chain) ship as data");
        Rig r;
        r.engine.deviceInputLatencySamples = 128;
        r.engine.deviceOutputLatencySamples = 128;
        r.engine.bufferSizeSamples = 128;
        check (std::abs (r.engine.getRoundTripLatencyMs() - 8.0) < 0.01,
               "latency readout math: (128+128+128) @ 48k = 8.0 ms");
        r.in.clear(); r.run();
        check (r.engine.getCpuLoadPercent() >= 0.0, "CPU load measurement exposed");
        check (r.engine.masterOutputChannelPair.load() == 4,
               "master output pair defaults to outputs 5/6 (virtual 1/2 pair)");
    }

    // (i) Stage B UI-bound state paths: the exact values the face edits —
    //     fader readouts (Addendum 6), name plates, mono/stereo, sends,
    //     added buses, master readout — must round-trip through the one
    //     state format the UI captures and applies.
    {
        // Readout text helpers the face uses (typed-value path).
        check (ncreadout::formatDb (-3.2) == "-3.2 dB", "(i) readout formats -3.2 dB");
        check (ncreadout::formatDb (-60.0) == "-inf dB", "(i) readout formats the -60 floor as -inf");
        double parsed = 0.0;
        check (ncreadout::parseDb ("-7.5 dB", parsed) && std::abs (parsed - (-7.5)) < 1e-9,
               "(i) typed readout '-7.5 dB' parses to -7.5");
        check (ncreadout::parseDb ("2.5", parsed) && std::abs (parsed - 2.5) < 1e-9,
               "(i) typed readout '2.5' parses to +2.5");
        check (! ncreadout::parseDb ("loud", parsed), "(i) typed readout rejects non-numbers");
        check (ncreadout::parseDb ("-99", parsed) && parsed == -60.0,
               "(i) typed readout clamps to the -60 floor");
        check (ncreadout::formatPan (-0.16) == "L8" && ncreadout::formatPan (0.24) == "R12"
               && ncreadout::formatPan (0.0) == "CENTER",
               "(i) pan readout uses the board scale (L8 / R12 / CENTER)");

        Rig r;
        auto& eng = r.engine;
        eng.strip (ConsoleEngine::idxVocal).name = "LEAD VOX";
        eng.strip (ConsoleEngine::idxVocal).setFaderDb (-3.2);       // typed readout value
        eng.strip (ConsoleEngine::idxVocal).pan = -0.16;
        eng.strip (ConsoleEngine::idxVocal).sendA = 0.7;
        eng.strip (ConsoleEngine::idxVocal).sendB = 0.25;
        eng.strip (ConsoleEngine::idxMusic).stereo = true;
        eng.strip (ConsoleEngine::idxMusic).setFaderDb (-7.5);
        const int busIdx = eng.addBus ("VOCAL BUS");
        check (busIdx == 0, "(i) UI add-bus creates bus 0");
        eng.bus (busIdx)->setFaderDb (-1.5);
        eng.strip (ConsoleEngine::idxVocal).outputBus = busIdx;      // strip routed into the bus
        eng.masterFaderDb = -4.5;                                    // master readout value
        eng.masterOutputChannelPair = 4;

        auto data = ConsoleState::capture (eng, "UI Round Trip",
                                           [] (int, int) { return juce::String(); });
        auto file = juce::File::getCurrentWorkingDirectory().getChildFile ("nctest-ui-roundtrip.xml");
        check (ConsoleState::saveToFile (data, file), "(i) UI state saves to file");
        ConsoleStateData loaded;
        check (ConsoleState::loadFromFile (loaded, file), "(i) UI state loads back");
        file.deleteFile();

        Rig r2;
        ConsoleState::applyNonPluginState (r2.engine, loaded);
        check (r2.engine.strip (ConsoleEngine::idxVocal).name == "LEAD VOX",
               "(i) name plate round-trips through the UI state path");
        check (std::abs (r2.engine.strip (ConsoleEngine::idxVocal).getFaderDb() - (-3.2)) < 1e-12,
               "(i) strip fader readout value round-trips exactly (-3.2 dB)");
        check (std::abs (r2.engine.strip (ConsoleEngine::idxMusic).getFaderDb() - (-7.5)) < 1e-12
               && r2.engine.strip (ConsoleEngine::idxMusic).stereo.load(),
               "(i) stereo strip fader + mono/stereo switch round-trip");
        check (std::abs (r2.engine.strip (ConsoleEngine::idxVocal).sendA.load() - 0.7) < 1e-12
               && std::abs (r2.engine.strip (ConsoleEngine::idxVocal).sendB.load() - 0.25) < 1e-12,
               "(i) SEND A / SEND B values round-trip");
        check (r2.engine.getNumBuses() == 1 && r2.engine.bus (0) != nullptr
               && r2.engine.bus (0)->name == "VOCAL BUS"
               && std::abs (r2.engine.bus (0)->getFaderDb() - (-1.5)) < 1e-12
               && r2.engine.strip (ConsoleEngine::idxVocal).outputBus.load() == 0,
               "(i) added bus, its readout value and strip routing round-trip");
        check (std::abs (r2.engine.masterFaderDb.load() - (-4.5)) < 1e-12,
               "(i) master fader readout value round-trips exactly (-4.5 dB)");

        // Master meter peaks (Stage B additive) move with real audio.
        Rig r3;
        r3.fillSine (2, 0.5);
        r3.fillSine (3, 0.5);
        r3.run();
        check (r3.engine.masterPeakL.load() > 0.1 && r3.engine.masterPeakR.load() > 0.1,
               "(i) master peak meters are fed by the print bus");
        // Bus-strip slot load path (Stage B additive host overload).
        PluginHostManager host2;
        host2.initialise (juce::File::getCurrentWorkingDirectory().getChildFile ("nctest-host2"));
        for (auto candidate : { juce::String ("Data/vetted-plugins.txt"),
                                juce::String ("../Data/vetted-plugins.txt"),
                                juce::String ("../../Data/vetted-plugins.txt") })
        {
            auto vf = juce::File::getCurrentWorkingDirectory().getChildFile (candidate);
            if (vf.existsAsFile()) { host2.loadVettedList (vf); break; }
        }
        check (host2.getVettedCount() >= 2, "(i) vetted list loads for the bus-slot load test");
        juce::String loadErr;
        juce::PluginDescription fakeDesc;
        fakeDesc.name = "NuMic"; fakeDesc.manufacturerName = "NuWorld Inc";
        fakeDesc.fileOrIdentifier = "/nonexistent/NuMic.vst3";
        const int b2 = r3.engine.addBus ("LOAD BUS");
        check (! host2.loadPluginIntoStripSlot (*r3.engine.bus (b2), 0, fakeDesc, SR, BLK, loadErr)
               && r3.engine.bus (b2)->inserts[0].state.load() == SlotState::FailedBypassed,
               "(i) bus slot load of a broken file lands FAILED - BYPASSED, never a crash");
        host2.shutdown();
    }

    std::cout << "\n" << (checks - failures) << "/" << checks << " checks passed"
              << (failures == 0 ? " — ALL PASS\n" : " — FAILURES PRESENT\n");
    return failures == 0 ? 0 : 1;
}
