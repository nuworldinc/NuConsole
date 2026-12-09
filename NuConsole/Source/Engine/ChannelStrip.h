#pragma once
#include "InsertSlot.h"
#include <array>
#include <atomic>

//==============================================================================
// One channel strip.
//
// Signal flow (plan §4 + Addendum 4):
//   input -> TRIM / PHASE / 80 Hz HPF (input strips only)
//         -> dry tap (print safety copy)
//         -> INSERT 1..4
//         -> SEND A tap (pre-fader, pre-mute -> cue)
//         -> fader / pan (balance on stereo)
//         -> SEND B tap (post-fader -> FX return path)
//         -> mute / solo logic (applied by the engine when summing)
//         -> stereo bus / assigned bus group
//
// All internal processing is 64-bit float. No allocation, locks, file I/O or
// UI calls happen in processBlock; routing is precomputed by the engine.
//==============================================================================

// Send destinations (Dec 9, Sonny's direction: every send must SHOW and
// CHOOSE where it goes). Cue = the CH6 cue mix; Virtual = the DAW-bound
// print/virtual pair (the old fixed SEND B home, via the FX return);
// Bus = an added bus strip's input. Defaults preserve the shipped routing
// exactly: SEND A -> Cue, SEND B -> Virtual.
enum class SendDest : int { Cue = 0, Virtual = 1, Bus = 2 };

//==============================================================================
// Strip OUTPUT destination (Dec 9 bundled pass, Finding 3 + the UA routing
// study). A strip's main (post-fader, post-pan) output goes to exactly ONE
// destination, chosen on the strip's gold OUT chooser:
//
//   Master    — the stereo master bus (DEFAULT for every strip, including
//               on reset / fresh state). The MASTER is the road into the
//               DAW: its output-pair selector feeds Virtual 1/2, so the
//               normal flow is strip -> master -> your DAW.
//   Virtual12 — straight onto the Virtual 1/2 device output pair (the same
//               pair the print path feeds), bypassing the master fader.
//   Virtual34 — straight onto the Virtual 3/4 pair (the engine's second
//               DAW-bound pair tap; see ConsoleEngine::getVirtual34Tap).
//   CueMix    — straight into the cue bus sum. This is the strip's MAIN
//               output (not a send), so it is POST-fader / post-mute,
//               unlike the pre-fader cue SENDS (UA model: cue sends are
//               pre-fader; a main output routed to cue follows the fader).
//   Bus       — an added bus strip (outputBus holds the index); the bus
//               then routes onward by its own destination.
//
// Anti-feedback rules (isLegalOutputDest below, used by engine AND menus):
//   - the CUE strip can never route to CueMix (its input IS the cue sum);
//   - a BUS strip can never route to a bus (itself or another): buses route
//     onward to Master / Virtual12 / Virtual34 / CueMix only, so no cycle
//     can ever be constructed;
//   - CH4 needs no special case: it is an ordinary strip whose source is
//     device inputs 5/6. Routing CH4 (or any strip) to Virtual12 cannot
//     loop, because Virtual 1/2 is an OUTPUT pair of the device — nothing
//     in the engine reads an output pair back. The one real loop risk
//     (cue -> cue, bus -> bus) is excluded above.
//==============================================================================
enum class StripDest : int { Master = 0, Virtual12 = 1, Virtual34 = 2, CueMix = 3, Bus = 4 };

inline bool isLegalOutputDest (StripDest d, bool isCueStrip, bool isBusStrip) noexcept
{
    if (isCueStrip && d == StripDest::CueMix) return false;
    if (isBusStrip && d == StripDest::Bus)    return false;
    return true;
}

inline double dbToGain (double db) noexcept
{
    return db <= -60.0 ? 0.0 : std::pow (10.0, db / 20.0);
}
inline double gainToDb (double g) noexcept
{
    return g <= 0.0 ? -60.0 : 20.0 * std::log10 (g);
}

class ChannelStrip
{
public:
    static constexpr int numInsertSlots = 4;

    ChannelStrip() = default;

    void prepare (double sampleRate, int maxBlockSize);
    void setSampleRate (double sampleRate);

    // --- parameters (atomics: settable from UI thread, read on audio thread)
    std::atomic<double> trimDb   { 0.0 };     // -24..+24
    std::atomic<bool>   phaseInvert { false };
    std::atomic<bool>   hpfEnabled  { false };
    std::atomic<bool>   hasFrontEnd { true }; // TRIM/PHASE/HPF exist on input strips
    std::atomic<bool>   stereo { false };     // false = mono strip, true = stereo strip
    std::atomic<double> faderDb { 0.0 };      // -60..+6, the readout value IS this
    std::atomic<double> pan     { 0.0 };      // -1..+1 (position on mono, balance on stereo)
    std::atomic<bool>   mute    { false };
    std::atomic<bool>   solo    { false };
    std::atomic<bool>   soloSafe { false };
    std::atomic<double> sendA   { 0.0 };      // 0..1 linear, pre-fader tap
    std::atomic<double> sendB   { 0.0 };      // 0..1 linear, post-fader tap
    std::atomic<int>    sendADest { (int) SendDest::Cue };     // where SEND A goes
    std::atomic<int>    sendBDest { (int) SendDest::Virtual }; // where SEND B goes
    std::atomic<int>    sendABus  { 0 };      // bus index when sendADest == Bus
    std::atomic<int>    sendBBus  { 0 };      // bus index when sendBDest == Bus
    std::atomic<int>    outputBus { -1 };     // added-bus index when outputDest == Bus
    std::atomic<int>    outputDest { (int) StripDest::Master }; // StripDest — Master is the default for every strip
    // Channel X (Dec 9, Finding 4): true = the whole channel is cut off.
    // A disabled strip contributes nothing to monitor, print (wet or dry),
    // cue or any send destination, its inserts do not process, and disabled
    // wins over solo (soloing other strips never revives it).
    std::atomic<bool>   disabled { false };
    std::atomic<int>    inputChannelA { 0 };  // device/input buffer channel (mono / L)
    std::atomic<int>    inputChannelB { -1 }; // R when stereo, -1 = none

    juce::String name;                        // editable name plate (UI thread owns writes)
    juce::String defaultName;

    std::array<InsertSlot, numInsertSlots> inserts;

    // Fader value path used by the readout: set/read exact dB.
    void   setFaderDb (double db) noexcept { faderDb.store (juce::jlimit (-60.0, 6.0, db)); }
    double getFaderDb() const noexcept     { return faderDb.load(); }
    double getFaderGain() const noexcept   { return dbToGain (faderDb.load()); }

    int getTotalLatencySamples() const
    {
        int total = 0;
        for (auto& s : inserts) total += s.getLatencySamples();
        return total;
    }
    double getTotalLatencyMs (double sr) const
    {
        return sr > 0.0 ? 1000.0 * (double) getTotalLatencySamples() / sr : 0.0;
    }

    // Clip memory: stays set until cleared (Duke, Addendum 4 item 7).
    std::atomic<bool> clipFlag { false };
    void clearClip() noexcept { clipFlag.store (false); }

    // Peak of the most recent block (post-fader stereo), for meters.
    std::atomic<double> lastPeakL { 0.0 }, lastPeakR { 0.0 };

    // Process this strip's input out of the engine input buffer into the
    // strip's own stereo working buffer. dryTap receives the pre-insert
    // signal (channel count = strip channel count) when non-null.
    // Returns peak (linear, max channel) of the post-front-end signal.
    void process (const juce::AudioBuffer<double>& engineInput,
                  juce::AudioBuffer<double>& dryTapOut, int numSamples);

    // Working buffers (preallocated in prepare; audio thread only after that)
    juce::AudioBuffer<double> work;      // stereo, post-insert, pre-fader
    juce::AudioBuffer<double> postFader; // stereo, post fader/pan
    juce::AudioBuffer<double> preFaderSend; // stereo, post-insert pre-fader (SEND A source)

    double getSampleRate() const noexcept { return sampleRate; }

private:
    double sampleRate = 48000.0;
    // RBJ high-pass biquad (double), one per channel
    struct Biquad { double b0=1,b1=0,b2=0,a1=0,a2=0, x1=0,x2=0,y1=0,y2=0;
                    double process (double x) noexcept { double y = b0*x + b1*x1 + b2*x2 - a1*y1 - a2*y2; x2=x1; x1=x; y2=y1; y1=y; return y; }
                    void reset() { x1=x2=y1=y2=0; } };
    Biquad hpf[2];
    bool hpfCoeffsDirty = true;
    void updateHpfCoeffs();
};
