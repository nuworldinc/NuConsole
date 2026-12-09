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
#include "../Source/App/AudioDeviceLogic.h"   // device preference pure logic (Dec 9 pass)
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

class CountingProcessor : public IInsertProcessor
{
public:
    void prepare (double, int) override {}
    void processBlock (juce::AudioBuffer<double>&) override { ++calls; }
    int getLatencySamples() const override { return 0; }
    juce::String getName() const override { return "TestCounting"; }
    int calls = 0;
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

    // (i) MUSIC IN source selection (fix pass 2026-12-09) ------------------------------
    // The CH 3 input selector writes strip inputChannelA/B; prove the engine
    // actually follows those fields, so a changed selector changes the source.
    {
        Rig r;
        auto& music = r.engine.strip (ConsoleEngine::idxMusic);
        // Isolate MUSIC IN on the monitor bus: every other strip muted, so
        // whatever the monitor carries can only have come through CH 3.
        // (The print bus hears the whole board — VIRTUAL 1/2 legitimately
        // carries inputs 5/6 itself — so print cannot isolate CH 3 here.)
        for (int i = 0; i < ConsoleEngine::numStrips; ++i)
            if (i != ConsoleEngine::idxMusic) r.engine.strip (i).mute = true;
        check (music.inputChannelA.load() == 2 && music.inputChannelB.load() == 3,
               "(i) MUSIC IN defaults to LINE 3/4 (device inputs 3/4)");
        // Selector picks LINE 5/6: signal lives ONLY on device inputs 5/6.
        music.inputChannelA = 4; music.inputChannelB = 5;
        r.in.clear(); r.fillSine (4, 0.7); r.fillSine (5, 0.5, 1.0);
        r.run();
        check (maxAbs (r.mon, 0) > 0.5 && maxAbs (r.mon, 1) > 0.3,
               "(i) after selector change to LINE 5/6, MUSIC IN carries inputs 5/6");
        // Selector back on LINE 3/4: the same 5/6 signal must NOT appear.
        music.inputChannelA = 2; music.inputChannelB = 3;
        r.run();
        check (allZero (r.mon),
               "(i) selector on LINE 3/4: inputs 5/6 signal is not heard (source truly switched)");
        r.in.clear(); r.fillSine (2, 0.7); r.fillSine (3, 0.5, 1.0);
        r.run();
        check (maxAbs (r.mon, 0) > 0.5, "(i) selector on LINE 3/4 carries inputs 3/4 again");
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
        eng.strip (ConsoleEngine::idxVocal).outputDest = (int) StripDest::Bus;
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
               && r2.engine.strip (ConsoleEngine::idxVocal).outputBus.load() == 0
               && r2.engine.strip (ConsoleEngine::idxVocal).outputDest.load() == (int) StripDest::Bus,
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

    // (j) FULL CONTROL SURFACE (Dec 9, Sonny's live test + direction):
    //     every fader, knob and button on every strip, measured — a
    //     control that draws but does nothing FAILS here. UI sliders and
    //     buttons write these exact engine atomics (one-line assignments
    //     in StripComponents.cpp), so measuring the atomics measures the
    //     controls.
    {
        const int stripInputs[5][2] = { {0,-1}, {1,-1}, {2,3}, {4,5}, {6,7} };
        // --- faders + mute + SEND A on EVERY strip (0..4)
        for (int sIdx = 0; sIdx < 5; ++sIdx)
        {
            const juce::String tag = "(j) strip " + juce::String (sIdx + 1) + " ";
            Rig r;
            auto& s = r.engine.strip (sIdx);
            s.disabled = false;   // CH5 starts X-off by design (Dec 9); this sweep tests live strips
            r.in.clear();
            r.fillSine (stripInputs[sIdx][0], 0.6);
            if (stripInputs[sIdx][1] >= 0) r.fillSine (stripInputs[sIdx][1], 0.6, 0.7);

            s.setFaderDb (-60.0); r.run();
            check (allZero (r.mon) && allZero (r.prn), tag + "fader at bottom (-60) = silence on monitor and print");
            s.setFaderDb (0.0); s.mute = true; r.run();
            check (allZero (r.mon) && allZero (r.prn), tag + "MUTE silences monitor and print");
            s.mute = false; r.run();
            check (maxAbs (r.prn, 0) > 0.3, tag + "unmute restores the strip");
            // SEND A -> Cue (default destination): pre-fader, so it feeds
            // the cue even with the fader at the bottom.
            s.setFaderDb (-60.0); s.sendA = 1.0; r.run();
            check (maxAbs (r.cue, 0) > 0.4, tag + "SEND A feeds the cue mix at its chosen destination (pre-fader)");
            s.sendA = 0.0;
            // balance / pan on every strip
            s.setFaderDb (0.0);
            const bool stereoStrip = s.stereo.load();
            r.in.clear();
            r.fillSine (stripInputs[sIdx][0], 0.6);   // left / mono source only
            s.pan = 1.0; r.run();
            if (stereoStrip)
                check (allZero (r.prn), tag + "BALANCE hard right kills the left-only signal (balance law)");
            else
                check (maxAbs (r.prn, 1) > 0.4 && maxAbs (r.prn, 0) == 0.0, tag + "PAN hard right: right carries, left silent");
            s.pan = -1.0; r.run();
            check (maxAbs (r.prn, 0) > 0.4 && maxAbs (r.prn, 1) == 0.0, tag + "PAN/BALANCE hard left: left carries, right silent");
            s.pan = 0.0;
        }

        // --- fader law extremes + master fader (the fader-noise path)
        {
            Rig r;
            r.in.clear(); r.fillSine (2, 0.5); r.fillSine (3, 0.5, 1.0);
            auto& music = r.engine.strip (ConsoleEngine::idxMusic);
            music.setFaderDb (6.0); r.run();
            check (std::abs (r.prn.getReadPointer (0)[100] - 0.5 * std::pow (10.0, 6.0 / 20.0) * std::sin (100 * 0.05)) < 1e-4,
                   "(j) strip fader at top (+6 dB) tracks exactly");
            music.setFaderDb (0.0);
            r.engine.masterFaderDb = -20.0; r.run();
            check (std::abs (maxAbs (r.prn, 0) - 0.05) < 0.004, "(j) master fader -20 dB scales the print bus x0.1");
            r.engine.masterFaderDb = -60.0; r.run();
            check (allZero (r.mon) && allZero (r.prn), "(j) MASTER fader at bottom = silence on monitor and print");
            r.engine.masterFaderDb = 0.0;
        }

        // --- solo modes, measured
        {
            Rig r;
            r.in.clear(); r.fillSine (0, 0.8); r.fillSine (2, 0.6); r.fillSine (3, 0.6, 0.7);
            auto& vocal = r.engine.strip (ConsoleEngine::idxVocal);
            const double centre = std::cos (juce::MathConstants<double>::pi * 0.25);
            vocal.solo = true;   // SIP is the default mode
            r.run();
            check (std::abs (r.mon.getReadPointer (0)[100] - 0.8 * centre * std::sin (100 * 0.05)) < 1e-5,
                   "(j) SOLO in place: monitor hears the soloed strip only, exactly");
            check (std::abs (r.prn.getReadPointer (0)[100] - (0.8 * centre * std::sin (100 * 0.05) + 0.6 * std::sin (100 * 0.05))) < 1e-5,
                   "(j) print bus ignores solo (both strips still print)");
            r.engine.soloMode = SoloMode::AFL;
            vocal.setFaderDb (-20.0); r.run();
            check (std::abs (r.mon.getReadPointer (0)[100] - 0.8 * centre * 0.1 * std::sin (100 * 0.05)) < 1e-5,
                   "(j) AFL: soloed strip heard post-fader (fader -20 tracks in solo)");
            r.engine.soloMode = SoloMode::PFL;
            vocal.setFaderDb (-60.0); r.run();
            check (std::abs (r.mon.getReadPointer (0)[100] - 0.8 * std::sin (100 * 0.05)) < 1e-5,
                   "(j) PFL: soloed strip heard PRE-fader by design (fader does not gate a PFL listen)");
            vocal.setFaderDb (0.0); vocal.solo = false;
            r.engine.soloMode = SoloMode::SoloInPlace;
            // solo-safe: DAW return stays audible under someone else's solo
            Rig r2;
            r2.in.clear(); r2.fillSine (0, 0.8); r2.fillSine (6, 0.5); r2.fillSine (7, 0.5, 0.3);
            r2.engine.strip (ConsoleEngine::idxVocal).solo = true;
            r2.engine.strip (ConsoleEngine::idxDawReturn).disabled = false;   // CH5 starts X-off; this check needs it live
            r2.run();
            check (std::abs (r2.mon.getReadPointer (0)[100]
                             - (0.8 * centre * std::sin (100 * 0.05) + 0.5 * std::sin (100 * 0.05))) < 1e-5,
                   "(j) solo-safe DAW return remains in the monitor under a solo");
        }

        // --- front end: TRIM / PHASE / HPF (input strips)
        {
            Rig r;
            r.in.clear(); r.fillSine (0, 0.5);
            auto& vocal = r.engine.strip (ConsoleEngine::idxVocal);
            const double centre = std::cos (juce::MathConstants<double>::pi * 0.25);
            vocal.phaseInvert = true; r.run();
            check (std::abs (r.prn.getReadPointer (0)[100] - (-0.5 * centre * std::sin (100 * 0.05))) < 1e-5,
                   "(j) PHASE inverts the strip sample-exactly");
            vocal.phaseInvert = false;
            vocal.trimDb = 6.0; r.run();
            check (std::abs (r.prn.getReadPointer (0)[100] - 0.5 * centre * std::pow (10.0, 6.0 / 20.0) * std::sin (100 * 0.05)) < 1e-4,
                   "(j) TRIM +6 dB tracks exactly");
            vocal.trimDb = 0.0;
            // HPF: a DC (0 Hz) input must die with the filter on, pass with it off
            Rig rDc;
            auto& v2 = rDc.engine.strip (ConsoleEngine::idxVocal);
            for (int b = 0; b < 80; ++b)
            {
                rDc.in.clear();
                auto* d = rDc.in.getWritePointer (0);
                for (int i = 0; i < BLK; ++i) d[i] = 0.5f;
                rDc.run();
            }
            check (maxAbs (rDc.prn, 0) > 0.3, "(j) HPF off: low-end (DC) passes");
            v2.hpfEnabled = true;
            for (int b = 0; b < 80; ++b)
            {
                rDc.in.clear();
                auto* d = rDc.in.getWritePointer (0);
                for (int i = 0; i < BLK; ++i) d[i] = 0.5f;
                rDc.run();
            }
            check (maxAbs (rDc.prn, 0) < 0.02, "(j) 80 Hz HPF removes the low end (DC dies away)");
            rDc.in.clear(); rDc.fillSine (0, 0.6); rDc.run();
            check (maxAbs (rDc.prn, 0) > 0.3, "(j) HPF on: voice-band signal still passes");
        }

        // --- mono/stereo switch + insert bypass
        {
            Rig r;
            auto& music = r.engine.strip (ConsoleEngine::idxMusic);
            music.stereo = false;
            r.in.clear(); r.fillSine (3, 0.7); r.run();
            check (allZero (r.prn), "(j) MONO switch: the right input is no longer read");
            r.in.clear(); r.fillSine (2, 0.7); r.run();
            check (maxAbs (r.prn, 0) > 0.4, "(j) MONO switch: the left input carries the strip");
            music.stereo = true;
            auto& slot = music.inserts[0];
            slot.processor = std::make_unique<GainProcessor> (0.5);
            slot.state = SlotState::Loaded; slot.pluginName = "TestGain";
            r.engine.prepare (SR, BLK);
            r.in.clear(); r.fillSine (2, 0.6); r.run();
            const double active = r.prn.getReadPointer (0)[100];
            slot.bypassed = true; r.run();
            const double bypassed = r.prn.getReadPointer (0)[100];
            check (std::abs (active - 0.6 * 0.5 * std::sin (100 * 0.05)) < 1e-5
                   && std::abs (bypassed - 0.6 * std::sin (100 * 0.05)) < 1e-5,
                   "(j) insert BYPASS toggles the processor in and out (x0.5 vs dry)");
        }

        // --- SEND B + send DESTINATIONS route for real
        {
            Rig r;
            auto& music = r.engine.strip (ConsoleEngine::idxMusic);
            r.in.clear(); r.fillSine (2, 0.6); r.fillSine (3, 0.6, 0.7);
            music.sendB = 0.5; r.run();   // default destination: Virtual
            check (std::abs (r.prn.getReadPointer (0)[100] - 1.5 * 0.6 * std::sin (100 * 0.05)) < 1e-5,
                   "(j) SEND B -> Virtual (default) adds its post-fader tap to the print pair (x1.5 total)");
            music.setFaderDb (-60.0); r.run();
            check (allZero (r.prn), "(j) SEND B is post-fader: fader at bottom kills the send too");
            music.setFaderDb (0.0);
            music.sendBDest = (int) SendDest::Cue; r.run();
            check (maxAbs (r.cue, 0) > 0.2 && std::abs (r.prn.getReadPointer (0)[100] - 0.6 * std::sin (100 * 0.05)) < 1e-5,
                   "(j) SEND B re-routed to CUE MIX: cue carries it, print pair no longer does");
            music.sendB = 0.0; music.sendBDest = (int) SendDest::Virtual;
            // SEND A -> Virtual: pre-fader tap, survives fader bottom + mute
            music.setFaderDb (-60.0); music.mute = true; music.sendA = 1.0;
            music.sendADest = (int) SendDest::Virtual; r.run();
            check (std::abs (r.prn.getReadPointer (0)[100] - 0.6 * std::sin (100 * 0.05)) < 1e-5 && allZero (r.cue),
                   "(j) SEND A -> Virtual routes the pre-fader tap to the print pair only");
            // SEND A -> Bus: lands in the bus, bus fader governs it
            const int b = r.engine.addBus ("SEND BUS");
            music.mute = false; music.sendADest = (int) SendDest::Bus; music.sendABus = b; r.run();
            check (maxAbs (r.prn, 0) > 0.4, "(j) SEND A -> Bus feeds the bus, which feeds the print pair");
            r.engine.bus (b)->setFaderDb (-60.0); r.run();
            check (allZero (r.prn), "(j) bus fader at bottom silences send-fed signal");
            r.engine.bus (b)->setFaderDb (0.0);
            music.sendA = 0.0; music.sendADest = (int) SendDest::Cue;
        }

        // --- CUE strip: fader, MUTE (the dead button this pass fixes), sends
        {
            Rig r;
            auto& music = r.engine.strip (ConsoleEngine::idxMusic);
            auto& cue = r.engine.strip (ConsoleEngine::idxCue);
            r.in.clear(); r.fillSine (2, 0.6); r.fillSine (3, 0.6, 0.7);
            music.sendA = 1.0;
            r.run();
            check (maxAbs (r.cue, 0) > 0.4, "(j) cue strip passes the cue mix at unity");
            cue.setFaderDb (-20.0); r.run();
            check (std::abs (maxAbs (r.cue, 0) - 0.06) < 0.01, "(j) CUE fader tracks (-20 dB = x0.1 on the cue out)");
            cue.setFaderDb (0.0); cue.mute = true; r.run();
            check (allZero (r.cue), "(j) CUE MUTE silences the cue output (was a no-op before this pass)");
            cue.mute = false; r.run();
            check (maxAbs (r.cue, 0) > 0.4, "(j) CUE unmute restores the cue output");
            // cue strip's own SEND B -> Virtual: the cue mix lands on the print pair
            music.setFaderDb (-60.0); music.mute = true;   // direct path dead; send A still feeds the cue sum (pre-mute)
            cue.sendB = 1.0; cue.sendBDest = (int) SendDest::Virtual; r.run();
            check (std::abs (r.prn.getReadPointer (0)[100] - 0.6 * std::sin (100 * 0.05)) < 1e-5,
                   "(j) CUE strip SEND B -> Virtual feeds the print pair");
        }

        // --- bus strip controls: fader, mute, its own SEND A
        {
            Rig r;
            auto& vocal = r.engine.strip (ConsoleEngine::idxVocal);
            const int b = r.engine.addBus ("VOX BUS");
            vocal.outputDest = (int) StripDest::Bus; vocal.outputBus = b;
            r.in.clear(); r.fillSine (0, 0.7);
            r.run();
            check (maxAbs (r.prn, 0) > 0.3, "(j) routed strip reaches print through its bus");
            r.engine.bus (b)->mute = true; r.run();
            check (allZero (r.prn), "(j) BUS MUTE silences the bus feed");
            r.engine.bus (b)->mute = false;
            r.engine.bus (b)->sendA = 1.0; r.run();   // bus send A -> Cue (default)
            check (maxAbs (r.cue, 0) > 0.3, "(j) BUS SEND A feeds the cue mix (bus sends were dead before this pass)");
        }

        // --- master MONO / DIM (monitor only) + clip memory
        {
            Rig r;
            r.in.clear(); r.fillSine (2, 0.6);
            auto& music = r.engine.strip (ConsoleEngine::idxMusic);
            r.engine.monitorMono = true; r.run();
            bool monoOk = true;
            for (int i = 0; i < BLK; ++i)
                if (std::abs (r.mon.getReadPointer (0)[i] - r.mon.getReadPointer (1)[i]) > 1e-7
                    || std::abs (r.mon.getReadPointer (0)[i] - 0.3 * std::sin (i * 0.05)) > 1e-5) monoOk = false;
            check (monoOk && maxAbs (r.prn, 1) == 0.0, "(j) master MONO folds the monitor to L+R/2, print pair untouched");
            r.engine.monitorMono = false;
            r.engine.monitorDim = true; r.run();
            check (std::abs (maxAbs (r.mon, 0) - 0.06) < 0.01 && std::abs (maxAbs (r.prn, 0) - 0.6) < 0.01,
                   "(j) master DIM drops the monitor -20 dB, print pair untouched");
            r.engine.monitorDim = false;
            // clip memory
            Rig r2;
            r2.in.clear(); r2.fillSine (0, 1.5);
            r2.run();
            check (r2.engine.strip (ConsoleEngine::idxVocal).clipFlag.load()
                   && r2.engine.masterClipFlag.load() && r2.engine.masterOverCount.load() >= 1,
                   "(j) CLIP lights latch on a hot signal (strip + master, with over count)");
            r2.engine.strip (ConsoleEngine::idxVocal).clearClip();
            check (! r2.engine.strip (ConsoleEngine::idxVocal).clipFlag.load(), "(j) strip CLIP tap-to-clear works");
            r2.engine.clearClipMemory();
            check (! r2.engine.masterClipFlag.load() && r2.engine.masterOverCount.load() == 0,
                   "(j) master CLIP clear resets flag and count");
            juce::ignoreUnused (music);
        }

        // --- send destinations + master sends survive a template round-trip
        {
            Rig r;
            auto& vocal = r.engine.strip (ConsoleEngine::idxVocal);
            const int b = r.engine.addBus ("DEST BUS");
            vocal.sendADest = (int) SendDest::Bus; vocal.sendABus = b;
            vocal.sendBDest = (int) SendDest::Cue;
            r.engine.masterSendA = 0.4; r.engine.masterSendADest = (int) SendDest::Virtual;
            r.engine.masterSendB = 0.3; r.engine.masterSendBDest = (int) SendDest::Cue;
            auto data = ConsoleState::capture (r.engine, "Dest Round Trip",
                                               [] (int, int) { return juce::String(); });
            Rig r2;
            ConsoleState::applyNonPluginState (r2.engine, data);
            auto& v2 = r2.engine.strip (ConsoleEngine::idxVocal);
            check (v2.sendADest.load() == (int) SendDest::Bus && v2.sendABus.load() == 0
                   && v2.sendBDest.load() == (int) SendDest::Cue,
                   "(j) send destinations round-trip through templates/sessions");
            check (std::abs (r2.engine.masterSendA.load() - 0.4) < 1e-12
                   && r2.engine.masterSendADest.load() == (int) SendDest::Virtual
                   && std::abs (r2.engine.masterSendB.load() - 0.3) < 1e-12
                   && r2.engine.masterSendBDest.load() == (int) SendDest::Cue,
                   "(j) master sends + destinations round-trip");
            juce::ignoreUnused (b);
        }
    }

    // (k) MASTER SENDS (Dec 9): A = pre-master-fader tap, B = post-fader.
    {
        Rig r;
        auto& music = r.engine.strip (ConsoleEngine::idxMusic);
        r.in.clear(); r.fillSine (2, 0.6); r.fillSine (3, 0.6, 0.7);
        // A -> Cue at unity, master fader at the bottom: cue still hears
        // the mix (pre-fader tap), print pair is silent (fader bottom).
        r.engine.masterSendA = 1.0; r.engine.masterSendADest = (int) SendDest::Cue;
        r.engine.masterFaderDb = -60.0; r.run();
        check (maxAbs (r.cue, 0) > 0.4 && allZero (r.prn),
               "(k) MASTER SEND A -> Cue feeds the cue mix pre-master-fader (master bottom still silences print)");
        // A -> Virtual at 0.5 with the master fader at the bottom: the
        // print pair carries half the mix from the send alone.
        r.engine.masterSendADest = (int) SendDest::Virtual; r.engine.masterSendA = 0.5; r.run();
        check (std::abs (r.prn.getReadPointer (0)[100] - 0.5 * 0.6 * std::sin (100 * 0.05)) < 1e-5 && allZero (r.cue),
               "(k) MASTER SEND A -> Virtual feeds the print pair pre-master-fader");
        r.engine.masterSendA = 0.0;
        // B -> Virtual at unity, master at 0: print pair = direct + send = x2.
        r.engine.masterSendB = 1.0; r.engine.masterSendBDest = (int) SendDest::Virtual;
        r.engine.masterFaderDb = 0.0; r.run();
        check (std::abs (r.prn.getReadPointer (0)[100] - 2.0 * 0.6 * std::sin (100 * 0.05)) < 1e-5,
               "(k) MASTER SEND B -> Virtual adds its post-fader tap to the print pair (x2 total)");
        r.engine.masterFaderDb = -60.0; r.run();
        check (allZero (r.prn), "(k) MASTER SEND B is post-fader: master at bottom kills the send too");
        // B -> Cue at -20 master: cue carries the mix x0.1.
        r.engine.masterSendBDest = (int) SendDest::Cue;
        r.engine.masterFaderDb = -20.0; r.run();
        check (std::abs (maxAbs (r.cue, 0) - 0.06) < 0.01,
               "(k) MASTER SEND B -> Cue carries the post-fader mix (-20 dB = x0.1)");
        juce::ignoreUnused (music);
    }

    // (l) DEC 9 BUNDLED PASS: strip output destinations, Channel X, bus
    //     removal fallback, new state fields + old-file defaults, and the
    //     audio-device preference logic.
    {
        auto maxTap = [] (const juce::AudioBuffer<double>& b)
        {
            double m = 0;
            for (int c = 0; c < b.getNumChannels(); ++c)
            {
                const auto* d = b.getReadPointer (c);
                for (int i = 0; i < b.getNumSamples(); ++i) m = juce::jmax (m, std::abs (d[i]));
            }
            return m;
        };

        // --- defaults: every strip to Master; CH5 X-off fresh, others live
        {
            Rig r;
            bool allMaster = true;
            for (int i = 0; i < ConsoleEngine::numStrips; ++i)
                allMaster = allMaster && r.engine.strip (i).outputDest.load() == (int) StripDest::Master;
            check (allMaster, "(l) fresh state: every strip's output destination defaults to MASTER");
            check (r.engine.strip (ConsoleEngine::idxDawReturn).disabled.load(),
                   "(l) fresh state: CH5 (DAW return) starts X-off — Sonny's one-way flow");
            bool othersLive = true;
            for (int i = 0; i < ConsoleEngine::numStrips; ++i)
                if (i != ConsoleEngine::idxDawReturn) othersLive = othersLive && ! r.engine.strip (i).disabled.load();
            check (othersLive, "(l) fresh state: every other strip starts live");
        }

        // --- destination routing, measured on the real pairs
        {
            Rig r;
            auto& music = r.engine.strip (ConsoleEngine::idxMusic);
            r.in.clear(); r.fillSine (2, 0.6); r.fillSine (3, 0.6, 0.7);
            r.run();
            check (maxAbs (r.mon, 0) > 0.4 && maxAbs (r.prn, 0) > 0.4,
                   "(l) dest MASTER (default): strip is in the monitor mix and the print pair (via master)");
            music.outputDest = (int) StripDest::Virtual12; r.run();
            check (maxAbs (r.prn, 0) > 0.4 && allZero (r.mon),
                   "(l) dest VIRTUAL 1/2: strip lands on the Virtual 1/2 pair directly, out of the monitor mix");
            music.outputDest = (int) StripDest::Virtual34; r.run();
            check (maxTap (r.engine.getVirtual34Tap()) > 0.4 && allZero (r.prn) && allZero (r.mon),
                   "(l) dest VIRTUAL 3/4: strip lands on the Virtual 3/4 tap only");
            music.outputDest = (int) StripDest::CueMix; r.run();
            check (maxAbs (r.cue, 0) > 0.4 && allZero (r.prn) && allZero (r.mon),
                   "(l) dest CUE MIX: strip's main output feeds the cue sum (post-fader, through the cue strip)");
            music.setFaderDb (-60.0); r.run();
            check (allZero (r.cue), "(l) dest CUE MIX is post-fader: fader at bottom silences it (unlike pre-fader cue sends)");
            music.setFaderDb (0.0);
            // strip -> bus -> master, then bus re-routed onward to Virtual
            const int b = r.engine.addBus ("DEST BUS");
            music.outputDest = (int) StripDest::Bus; music.outputBus = b; r.run();
            check (maxAbs (r.prn, 0) > 0.4, "(l) dest BUS: strip reaches the print pair through its bus (bus -> master)");
            r.engine.bus (b)->outputDest = (int) StripDest::Virtual12; r.run();
            check (maxAbs (r.prn, 0) > 0.4 && allZero (r.mon),
                   "(l) bus onward to VIRTUAL 1/2: bus output leaves the master sum for the pair");
            r.engine.bus (b)->outputDest = (int) StripDest::Master;
            // bus removal fallback
            r.engine.removeBus (b);
            check (music.outputDest.load() == (int) StripDest::Master && music.outputBus.load() == -1,
                   "(l) removing a bus drops its routed strips back to MASTER cleanly");
            r.run();
            check (maxAbs (r.prn, 0) > 0.4, "(l) after bus removal the strip is heard again via master (no silent loss)");
        }

        // --- anti-loop legality table
        check (! isLegalOutputDest (StripDest::CueMix, true, false)
               && isLegalOutputDest (StripDest::Virtual12, true, false)
               && isLegalOutputDest (StripDest::Bus, true, false),
               "(l) anti-loop: the CUE strip can never route to CUE MIX, but may use Virtual / a bus");
        check (! isLegalOutputDest (StripDest::Bus, false, true)
               && isLegalOutputDest (StripDest::Master, false, true)
               && isLegalOutputDest (StripDest::CueMix, false, true),
               "(l) anti-loop: a BUS strip can never route to a bus; Master / Virtual / Cue stay legal");
        check (isLegalOutputDest (StripDest::CueMix, false, false)
               && isLegalOutputDest (StripDest::Bus, false, false),
               "(l) ordinary strips may use every destination");

        // --- Channel X
        {
            Rig r;
            auto& vocal = r.engine.strip (ConsoleEngine::idxVocal);
            auto* counter = new CountingProcessor();
            vocal.inserts[0].processor.reset (counter);
            vocal.inserts[0].state = SlotState::Loaded; vocal.inserts[0].pluginName = "TestCounting";
            vocal.setFaderDb (-3.2);
            vocal.sendA = 1.0;   // cue send up
            r.engine.setPrintStripIndex (ConsoleEngine::idxVocal);
            r.engine.prepare (SR, BLK);
            vocal.disabled = true;
            r.in.clear(); r.fillSine (0, 0.8);
            r.run();
            check (allZero (r.mon) && allZero (r.prn) && allZero (r.cue),
                   "(l) X-off strip is silent on monitor, print pair and cue (sends included)");
            check (maxTap (r.engine.getPrintWetTap()) == 0.0 && maxTap (r.engine.getPrintDryTap()) == 0.0,
                   "(l) X-off print strip: WET and DRY print taps are both silent");
            check (counter->calls == 0, "(l) X-off strip's inserts do not process (no CPU burned)");
            // disabled wins over solo: solo the disabled strip — it must
            // stay silent, and (its solo not counting) nothing else changes.
            vocal.solo = true; r.run();
            check (allZero (r.mon), "(l) disabled wins over solo: soloing an X-off strip revives nothing");
            vocal.solo = false;
            vocal.disabled = false;
            r.run();
            check (maxAbs (r.prn, 0) > 0.3 && counter->calls > 0,
                   "(l) X back on: the strip returns, inserts process again");
            check (std::abs (vocal.getFaderDb() - (-3.2)) < 1e-12,
                   "(l) X restore is exact: fader value untouched by the off/on cycle");
        }

        // --- state round-trip of the new fields + old-file defaults
        {
            Rig r;
            auto& eng = r.engine;
            eng.strip (ConsoleEngine::idxVocal).outputDest = (int) StripDest::Virtual34;
            eng.strip (ConsoleEngine::idxMusic).disabled = true;
            eng.strip (ConsoleEngine::idxDawReturn).disabled = false;   // explicitly enabled CH5 must recall enabled
            const int b = eng.addBus ("STATE BUS");
            eng.bus (b)->outputDest = (int) StripDest::Virtual12;
            eng.strip (ConsoleEngine::idxInstrument).outputDest = (int) StripDest::Bus;
            eng.strip (ConsoleEngine::idxInstrument).outputBus = b;
            auto data = ConsoleState::capture (eng, "New Fields", [] (int, int) { return juce::String(); });
            auto file = juce::File::getCurrentWorkingDirectory().getChildFile ("nctest-newfields.xml");
            check (ConsoleState::saveToFile (data, file), "(l) state with new fields saves");
            ConsoleStateData loaded;
            check (ConsoleState::loadFromFile (loaded, file), "(l) state with new fields loads");
            file.deleteFile();
            Rig r2;
            ConsoleState::applyNonPluginState (r2.engine, loaded);
            check (r2.engine.strip (ConsoleEngine::idxVocal).outputDest.load() == (int) StripDest::Virtual34,
                   "(l) output destination round-trips (strip -> Virtual 3/4)");
            check (r2.engine.strip (ConsoleEngine::idxMusic).disabled.load()
                   && ! r2.engine.strip (ConsoleEngine::idxDawReturn).disabled.load(),
                   "(l) disabled flags round-trip, including an explicitly ENABLED CH5");
            check (r2.engine.getNumBuses() == 1
                   && r2.engine.bus (0)->outputDest.load() == (int) StripDest::Virtual12
                   && r2.engine.strip (ConsoleEngine::idxInstrument).outputDest.load() == (int) StripDest::Bus
                   && r2.engine.strip (ConsoleEngine::idxInstrument).outputBus.load() == 0,
                   "(l) bus destination + strip->bus routing round-trip");

            // Old file shape: strip the new properties out of the saved
            // tree and confirm the documented defaults land.
            auto tree = ConsoleState::toValueTree (data);
            for (auto child : tree)
                if (child.hasType ("STRIP") || child.hasType ("BUS"))
                {
                    child.removeProperty ("outputDest", nullptr);
                    child.removeProperty ("disabled", nullptr);
                }
            // ...and one strip keeps a legacy bus routing (outputBus only)
            auto legacy = ConsoleState::fromValueTree (tree);
            check (legacy.strips[(size_t) ConsoleEngine::idxDawReturn].disabled
                   && ! legacy.strips[(size_t) ConsoleEngine::idxVocal].disabled,
                   "(l) old file (no disabled field): CH5 defaults X-off per Sonny's direction, other strips live");
            check (legacy.strips[(size_t) ConsoleEngine::idxInstrument].outputDest == (int) StripDest::Bus
                   && legacy.strips[(size_t) ConsoleEngine::idxVocal].outputDest == (int) StripDest::Master,
                   "(l) old file (no outputDest field): a legacy outputBus routing is honoured as BUS, others default MASTER");
        }

        // --- audio-device preference pure logic (Finding 2)
        {
            using namespace AudioDeviceLogic;
            check (isBuiltInDevice ("Speakers (Realtek(R) Audio)") && isBuiltInDevice ("Built-in Output")
                   && ! isBuiltInDevice ("Apollo Twin USB") && ! isBuiltInDevice ("USB Audio CODEC"),
                   "(l) built-in detection: Realtek/built-in flagged, external interfaces not");
            check (pickPreferredDevice ({ "Speakers (Realtek(R) Audio)", "Apollo Twin USB" },
                                        "Speakers (Realtek(R) Audio)") == "Apollo Twin USB",
                   "(l) auto-detect: external interface wins over a stale saved laptop device");
            check (pickPreferredDevice ({ "Built-in Output", "USB Audio CODEC" }, "") == "USB Audio CODEC",
                   "(l) auto-detect: external wins with no saved choice");
            check (pickPreferredDevice ({ "Built-in Output", "Interface A", "Interface B" }, "Interface B") == "Interface B",
                   "(l) override: a saved external choice beats other externals");
            check (pickPreferredDevice ({ "Built-in Output" }, "Built-in Output") == "Built-in Output",
                   "(l) no external present: the saved choice is respected");
            check (pickPreferredDevice ({}, "anything").isEmpty(),
                   "(l) empty device list picks nothing");
            int n = 0; const int* sizes = bufferSizeChoices (n);
            check (n == 7 && sizes[0] == 32 && sizes[6] == 1024,
                   "(l) buffer choices offered: 32 .. 1024 samples");
        }
    }

    std::cout << "\n" << (checks - failures) << "/" << checks << " checks passed"
              << (failures == 0 ? " — ALL PASS\n" : " — FAILURES PRESENT\n");
    return failures == 0 ? 0 : 1;
}
