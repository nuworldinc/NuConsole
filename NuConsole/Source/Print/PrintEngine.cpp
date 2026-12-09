#include "PrintEngine.h"

PrintEngine::PrintEngine() : juce::Thread ("NuConsolePrintWriter")
{
    formatManager.registerBasicFormats();
}

PrintEngine::~PrintEngine()
{
    if (printing.load()) stopTake();
    stopThread (3000);
}

void PrintEngine::prepare (double sr, int ringFrames)
{
    sampleRate = sr;
    ring.assign ((size_t) ringFrames * channelsPerFrame, 0.0f);
    fifo.setTotalSize (ringFrames);
    fifo.reset();
}

bool PrintEngine::startTake (const juce::File& directory, const juce::String& baseName,
                             const juce::String& templateName)
{
    if (printing.load()) return false;
    if (! directory.createDirectory()) return false;

    auto wetFile = directory.getChildFile (baseName + "_WET.wav");
    auto dryFile = directory.getChildFile (baseName + "_DRY.wav");
    wetFile.deleteFile(); dryFile.deleteFile();

    juce::WavAudioFormat wav;
    auto makeWriter = [&] (const juce::File& f) -> std::unique_ptr<juce::AudioFormatWriter>
    {
        std::unique_ptr<juce::FileOutputStream> stream (f.createOutputStream());
        if (stream == nullptr) return nullptr;
        auto* w = wav.createWriterFor (stream.get(), sampleRate, 2, 24, {}, 0);
        if (w == nullptr) return nullptr;
        stream.release();
        return std::unique_ptr<juce::AudioFormatWriter> (w);
    };

    wetWriter = makeWriter (wetFile);
    dryWriter = makeWriter (dryFile);
    if (wetWriter == nullptr || dryWriter == nullptr)
    {
        wetWriter.reset(); dryWriter.reset();
        return false;
    }

    if (takeLogFile == juce::File())
        takeLogFile = directory.getChildFile ("takelog.txt");

    currentDir = directory; currentBase = baseName; currentTemplate = templateName;
    takeStart = juce::Time::getCurrentTime();
    framesWritten = 0;
    takeOverrunsAtStart = overrunBlocks.load();
    fifo.reset();
    printing = true;
    startThread (juce::Thread::Priority::high);
    return true;
}

void PrintEngine::pushBlock (const juce::AudioBuffer<double>& wet,
                             const juce::AudioBuffer<double>& dry, int numSamples)
{
    if (! printing.load()) return;
    int start1, size1, start2, size2;
    fifo.prepareToWrite (numSamples, start1, size1, start2, size2);
    const int writable = size1 + size2;
    if (writable < numSamples)
    {
        // Loud, never silent: count it, latch the warning, log it at close.
        overrunBlocks = overrunBlocks.load() + 1;
        warningLatched = true;
    }
    auto writeFrames = [&] (int offset, int count, int ringStart)
    {
        for (int i = 0; i < count; ++i)
        {
            const int idx = (ringStart + i) * channelsPerFrame;
            const int s = offset + i;
            ring[(size_t) idx + 0] = (float) wet.getReadPointer (0)[s];
            ring[(size_t) idx + 1] = (float) wet.getReadPointer (1)[s];
            ring[(size_t) idx + 2] = (float) dry.getReadPointer (0)[s];
            ring[(size_t) idx + 3] = (float) dry.getReadPointer (dry.getNumChannels() > 1 ? 1 : 0)[s];
        }
    };
    if (size1 > 0) writeFrames (0, size1, start1);
    if (size2 > 0) writeFrames (size1, size2, start2);
    fifo.finishedWrite (writable);
}

void PrintEngine::run()
{
    // Planar scratch, allocated once on the writer thread (never audio thread).
    std::vector<float> wL (8192), wR (8192), dL (8192), dR (8192);
    while (true)
    {
        int start1, size1, start2, size2;
        fifo.prepareToRead (8192, start1, size1, start2, size2);
        const int total = size1 + size2;
        if (total == 0)
        {
            // Drain-before-exit: stopTake() clears `printing` only after the
            // last push, so an empty ring + not printing means we are done.
            if (! printing.load() || threadShouldExit()) break;
            wait (5);
            continue;
        }
        int outPos = 0;
        auto drain = [&] (int count, int ringStart)
        {
            for (int i = 0; i < count; ++i)
            {
                const int idx = (ringStart + i) * channelsPerFrame;
                const int o = outPos + i;
                wL[(size_t) o] = ring[(size_t) idx + 0];
                wR[(size_t) o] = ring[(size_t) idx + 1];
                dL[(size_t) o] = ring[(size_t) idx + 2];
                dR[(size_t) o] = ring[(size_t) idx + 3];
            }
            outPos += count;
        };
        if (size1 > 0) drain (size1, start1);
        if (size2 > 0) drain (size2, start2);
        const float* wp[2] = { wL.data(), wR.data() };
        const float* dp[2] = { dL.data(), dR.data() };
        if (wetWriter != nullptr) wetWriter->writeFromFloatArrays (wp, 2, total);
        if (dryWriter != nullptr) dryWriter->writeFromFloatArrays (dp, 2, total);
        framesWritten += total;
        fifo.finishedRead (total);
    }
}

void PrintEngine::stopTake()
{
    if (! printing.load()) return;
    printing = false;             // writer thread drains the rest, then exits run()
    stopThread (5000);
    closeWritersAndLog();
}

void PrintEngine::closeWritersAndLog()
{
    wetWriter.reset(); dryWriter.reset();
    TakeRecord rec;
    rec.timeIso = takeStart.toISO8601 (true);
    rec.wetFileName = currentBase + "_WET.wav";
    rec.dryFileName = currentBase + "_DRY.wav";
    rec.templateName = currentTemplate;
    rec.overrunBlocks = overrunBlocks.load() - takeOverrunsAtStart;
    rec.framesWritten = framesWritten;
    takeLog.push_back (rec);

    juce::FileOutputStream out (takeLogFile);
    if (out.openedOk())
    {
        out.setPosition (out.getFile().getSize());
        out.writeText (rec.timeIso + " | wet=" + rec.wetFileName
                       + " | dry=" + rec.dryFileName
                       + " | template=" + (rec.templateName.isEmpty() ? "(none)" : rec.templateName)
                       + " | frames=" + juce::String (rec.framesWritten)
                       + (rec.overrunBlocks > 0
                              ? " | WARNING: writer fell behind, " + juce::String (rec.overrunBlocks) + " block(s) overran"
                              : juce::String())
                       + "\n", false, false, "\n");
    }
}
