#pragma once
#include <JuceHeader.h>
#include <atomic>

//==============================================================================
// Print engine (plan §2/§4, Victor Piece 6).
//
// While a take is printing, the audio thread pushes WET (full print chain,
// stereo) + DRY (pre-insert tap, stereo-carried) blocks into a lock-free
// ring buffer. A background writer thread drains the ring into TWO plain
// WAV files per take. If the ring fills (disk too slow), samples are NOT
// silently dropped: the overrun counter increments, a warning flag latches,
// and the take log records the overrun — the console says so loudly.
//
// Take log: appended when a take closes — time, both file names, and the
// template/preset in use (Marcus, Addendum 4 item 2).
//==============================================================================

struct TakeRecord
{
    juce::String timeIso;
    juce::String wetFileName, dryFileName;
    juce::String templateName;
    int overrunBlocks = 0;
    int64_t framesWritten = 0;
};

class PrintEngine : private juce::Thread
{
public:
    PrintEngine();
    ~PrintEngine() override;

    void prepare (double sampleRate, int ringFrames = 1 << 18);
    bool startTake (const juce::File& directory, const juce::String& baseName,
                    const juce::String& templateName);
    void stopTake();
    bool isPrinting() const noexcept { return printing.load(); }

    // Audio thread: lock-free, no allocation. Interleaves WET L/R + DRY L/R.
    void pushBlock (const juce::AudioBuffer<double>& wet,
                    const juce::AudioBuffer<double>& dry, int numSamples);

    int  getOverrunBlocks() const noexcept { return overrunBlocks.load(); }
    bool hasWarning() const noexcept { return warningLatched.load(); }
    void clearWarning() noexcept { warningLatched = false; overrunBlocks = 0; }

    const std::vector<TakeRecord>& getTakeLog() const noexcept { return takeLog; }
    juce::File getTakeLogFile() const { return takeLogFile; }

    // Set by the app: where the take log lives (alongside the takes by default).
    void setTakeLogFile (const juce::File& f) { takeLogFile = f; }

private:
    void run() override;
    void closeWritersAndLog();

    double sampleRate = 48000.0;
    juce::AbstractFifo fifo { 1 << 18 };
    std::vector<float> ring;                 // 4 samples per frame
    static constexpr int channelsPerFrame = 4;

    std::atomic<bool> printing { false };
    std::atomic<int> overrunBlocks { 0 };
    std::atomic<bool> warningLatched { false };

    std::unique_ptr<juce::AudioFormatWriter> wetWriter, dryWriter;
    juce::File currentDir;
    juce::String currentBase, currentTemplate;
    juce::Time takeStart;
    int64_t framesWritten = 0;
    int takeOverrunsAtStart = 0;

    std::vector<TakeRecord> takeLog;
    juce::File takeLogFile;
    juce::AudioFormatManager formatManager;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PrintEngine)
};
