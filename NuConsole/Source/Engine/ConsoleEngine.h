#pragma once
#include "ChannelStrip.h"
#include <functional>
#include <vector>

//==============================================================================
// NuConsole audio engine core (Stage A).
//
// Six strips + stereo master:
//   CH1 VOCAL (input, mono)        CH4 VIRTUAL 1/2 (stereo)
//   CH2 INSTRUMENT (input, mono)   CH5 VIRTUAL 3/4 / DAW return (stereo, solo-safe)
//   CH3 MUSIC IN (stereo)          CH6 CUE (feeds the headphone/cue output, solo-safe)
//
// Paths:
//   MONITOR path — what the singer hears. Strips flagged PRINT-ONLY (insert
//                  latency over the singable threshold) are excluded here.
//                  Master MONO / DIM checks live on this path only.
//   PRINT path   — the full chain, always. Feeds the DAW-bound output and
//                  the print engine's WET tap. DRY tap is pre-insert.
//   CUE path     — SEND A sums (pre-fader, pre-mute, solo-independent),
//                  through the CH6 strip, to the cue output.
//
// Engine Standard (Addendum 4): 64-bit float internal path, double bus math,
// no allocation / locks / file I/O / UI on the audio thread, routing
// precomputed in prepare(), denormal protection per strip, whole-engine CPU
// load measured as buffer-time fraction (smoothed, peak-held).
//==============================================================================

enum class SoloMode { SoloInPlace = 0, AFL, PFL };

class PrintEngine; // fwd — engine pushes taps when one is attached

class ConsoleEngine
{
public:
    static constexpr int numStrips = 6;
    static constexpr int idxVocal = 0, idxInstrument = 1, idxMusic = 2,
                         idxVirtual = 3, idxDawReturn = 4, idxCue = 5;

    // Singable threshold: an input strip whose insert latency exceeds this
    // is flagged PRINT-ONLY (Duke, Addendum 4 item 8). 10 ms of *insert*
    // latency on top of the interface round-trip is where a singer starts
    // fighting the delay; the light live chain stays under it.
    static constexpr double printOnlyThresholdMs = 10.0;

    ConsoleEngine();

    void prepare (double sampleRate, int maxBlockSize);
    double getSampleRate() const noexcept { return sampleRate; }

    ChannelStrip& strip (int i)             { return strips[(size_t) i]; }
    const ChannelStrip& strip (int i) const { return strips[(size_t) i]; }

    // Added bus groups (Addendum 4 §E): created off-thread, own fader/inserts,
    // strips route via outputBus index, bus feeds the master.
    int  addBus (const juce::String& busName);          // returns index or -1
    void removeBus (int index);
    int  getNumBuses() const { return (int) buses.size(); }
    ChannelStrip* bus (int i) { return (i >= 0 && i < (int) buses.size()) ? buses[(size_t) i].get() : nullptr; }

    // Master
    std::atomic<double> masterFaderDb { 0.0 };
    // Master sends (Dec 9, Sonny's direction: sends on the master too, with
    // visible destinations). SEND A taps the mix PRE-master-fader, SEND B
    // taps it POST-master-fader — the same A/B discipline as the strips.
    // Destinations: Cue or Virtual only. Bus is deliberately NOT offered on
    // the master: every bus feeds the master, so master -> bus is a
    // feedback cycle.
    std::atomic<double> masterSendA { 0.0 };   // 0..1 linear, pre-master-fader
    std::atomic<double> masterSendB { 0.0 };   // 0..1 linear, post-master-fader
    std::atomic<int>    masterSendADest { (int) SendDest::Cue };
    std::atomic<int>    masterSendBDest { (int) SendDest::Virtual };
    std::atomic<bool>   monitorMono { false };
    std::atomic<bool>   monitorDim  { false };   // -20 dB, monitor path only
    std::atomic<SoloMode> soloMode { SoloMode::SoloInPlace };
    std::atomic<int>    masterOverCount { 0 };
    std::atomic<bool>   masterClipFlag { false };
    void clearClipMemory();

    // Peak of the most recent block on the print bus (post master fader),
    // for the master meters. Added in Stage B — the face needs a real
    // master level source; values are linear, set on the audio thread.
    std::atomic<double> masterPeakL { 0.0 }, masterPeakR { 0.0 };

    // Peak of the most recent block on each raw device input (pre-strip),
    // for the Sound Check mic/level steps. Added in Stage B — a sound
    // check measures the mic at the input, before any insert chain.
    std::array<std::atomic<double>, 8> lastInputPeak {};
    double getLastInputPeak (int ch) const
    {
        return (ch >= 0 && ch < 8) ? lastInputPeak[(size_t) ch].load() : 0.0;
    }

    // Device / session facts, set by the app layer off-thread.
    std::atomic<int> deviceInputLatencySamples { 0 };
    std::atomic<int> deviceOutputLatencySamples { 0 };
    std::atomic<int> bufferSizeSamples { 0 };
    // Master output routing: device output channel pair (0-based first ch).
    // Default 4 = outputs 5/6 (the virtual 1/2 pair on the reference desk
    // interface), remembered between sessions by the state model.
    std::atomic<int> masterOutputChannelPair { 4 };

    double getRoundTripLatencyMs() const
    {
        if (sampleRate <= 0) return 0.0;
        const double total = (double) (deviceInputLatencySamples.load()
                                     + deviceOutputLatencySamples.load()
                                     + bufferSizeSamples.load());
        return 1000.0 * total / sampleRate;
    }

    bool isPrintOnly (int stripIndex) const
    {
        const auto& s = strips[(size_t) stripIndex];
        if (! s.hasFrontEnd.load()) return false; // input strips only
        return s.getTotalLatencyMs (sampleRate) > printOnlyThresholdMs;
    }

    // Whole-engine CPU: buffer-time fraction, smoothed + peak-held.
    double getCpuLoadPercent() const noexcept { return cpuSmoothed.load() * 100.0; }
    double getCpuPeakPercent() const noexcept { return cpuPeak.load() * 100.0; }

    void attachPrintEngine (PrintEngine* pe) noexcept { printEngine = pe; }
    int  getPrintStripIndex() const noexcept { return printStripIndex; }
    void setPrintStripIndex (int i) noexcept { printStripIndex = juce::jlimit (0, numStrips - 1, i); }

    // The audio callback. input has 8 channels mapped:
    //   0 CH1, 1 CH2, 2/3 CH3, 4/5 CH4, 6/7 CH5 (CH6 input is the cue sends).
    void processBlock (const juce::AudioBuffer<float>& input,
                       juce::AudioBuffer<float>& monitorOut,
                       juce::AudioBuffer<float>& printOut,
                       juce::AudioBuffer<float>& cueOut);

    // Print taps of the most recent block (valid after processBlock).
    const juce::AudioBuffer<double>& getPrintWetTap() const { return printWetTap; }
    const juce::AudioBuffer<double>& getPrintDryTap() const { return printDryTap; }

    // Direct strip contributions to the Virtual 3/4 pair (strips whose
    // output destination is StripDest::Virtual34). Virtual 1/2 direct
    // contributions are summed straight into processBlock's printOut —
    // printOut IS the Virtual 1/2 pair. The app layer writes this tap to
    // device outputs 7/8 when that pair is not carrying something else.
    const juce::AudioBuffer<double>& getVirtual34Tap() const { return virt34D; }

    // FX return bus (SEND B sums land here; returned to master at unity in P1)
    juce::AudioBuffer<double> fxReturn;

private:
    std::array<ChannelStrip, numStrips> strips;
    std::vector<std::unique_ptr<ChannelStrip>> buses;

    double sampleRate = 48000.0;
    int maxBlock = 0;

    juce::AudioBuffer<double> inputD, busD, monitorD, cueSumD, cueOutD;
    juce::AudioBuffer<double> printWetTap, printDryTap, stripDryTap;
    juce::AudioBuffer<double> fxLateD;    // cue strip's Virtual sends (routed after the mix sum)
    juce::AudioBuffer<double> masterFeedD; // master sends destined for the Virtual pair
    juce::AudioBuffer<double> virt34D;    // strips routed straight to Virtual 3/4
    std::vector<juce::AudioBuffer<double>> busWork; // per added-bus accumulators
    std::vector<juce::AudioBuffer<double>> sendBusAcc; // per-bus send accumulators

    std::atomic<double> cpuSmoothed { 0.0 }, cpuPeak { 0.0 };
    bool wasMasterClipped = false;
    int printStripIndex = idxVocal;
    PrintEngine* printEngine = nullptr;

    int currentN = 0;
    void sumStrip (juce::AudioBuffer<double>& dest, const ChannelStrip& s, double gain);
    // Routes one strip's main output (postFader) to Virtual12 / Virtual34 /
    // CueMix when its destination says so. Master and Bus destinations are
    // handled by the sum loops (they need mute/solo/bus context); a muted or
    // disabled strip routes nowhere. CueMix here is POST-fader by design
    // (it is the strip's main output — see StripDest notes in ChannelStrip.h).
    void routeStripOutput (const ChannelStrip& s, bool isCueStrip);
    // Routes one send tap of a strip to its chosen destination.
    // allowBusDest is false for bus strips themselves (a bus sending to a
    // bus could cycle); their Bus choice falls back to the send's classic
    // home (A -> Cue, B -> Virtual).
    void routeSend (const ChannelStrip& s, bool isA, bool allowBusDest);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ConsoleEngine)
};
