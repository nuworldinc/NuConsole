#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <memory>

//==============================================================================
// Insert slot machinery.
//
// A slot hosts one processor (in practice a hosted plug-in, via the hosting
// layer's adapter; in tests, a small fake). The engine never knows what the
// processor is — only its latency, its precision and its name.
//
// Slot states (plan §2 / Addendum 3):
//   Empty           — nothing loaded, signal passes dry
//   Loaded          — processor active
//   Bypassed        — processor loaded but per-slot bypass on, signal dry
//   FailedBypassed  — load fault: signal passes dry, slot marked
//   Missing         — a session/template named a plug-in that is not
//                     installed: signal passes dry, slot marked
//==============================================================================

class IInsertProcessor
{
public:
    virtual ~IInsertProcessor() = default;
    virtual void prepare (double sampleRate, int maxBlockSize) = 0;
    virtual void processBlock (juce::AudioBuffer<double>& buffer) = 0;
    virtual int  getLatencySamples() const = 0;
    virtual bool supportsDoublePrecision() const { return true; }
    virtual juce::String getName() const = 0;
};

enum class SlotState
{
    Empty = 0,
    Loaded,
    FailedBypassed,
    Missing
};

struct InsertSlot
{
    std::unique_ptr<IInsertProcessor> processor;   // set off the audio thread only
    std::atomic<bool> bypassed { false };
    std::atomic<SlotState> state { SlotState::Empty };

    // Identity of what the slot wants / holds (for state files + face labels)
    juce::String pluginName, pluginMaker, pluginVersion, pluginIdentifier;
    juce::String missingName;        // name to show when state == Missing
    juce::String versionNote;        // e.g. "saved under v1.2 - now v1.4"
    juce::String failureReason;      // plain-language reason for FailedBypassed

    bool isActive() const
    {
        return state.load() == SlotState::Loaded && processor != nullptr && ! bypassed.load();
    }

    // Display state: a loaded-but-bypassed slot reads BYPASSED on the face.
    juce::String getDisplayState() const
    {
        switch (state.load())
        {
            case SlotState::Empty:          return "EMPTY";
            case SlotState::FailedBypassed: return "FAILED - BYPASSED";
            case SlotState::Missing:        return "MISSING - " + missingName;
            case SlotState::Loaded:         return bypassed.load() ? "BYPASSED" : "LOADED";
        }
        return "EMPTY";
    }

    int getLatencySamples() const
    {
        return isActive() && processor != nullptr ? processor->getLatencySamples() : 0;
    }

    void clearToEmpty()
    {
        processor.reset();
        state = SlotState::Empty;
        bypassed = false;
        pluginName.clear(); pluginMaker.clear(); pluginVersion.clear();
        pluginIdentifier.clear(); missingName.clear(); versionNote.clear(); failureReason.clear();
    }

    void setMissing (const juce::String& name)
    {
        processor.reset();
        state = SlotState::Missing;
        missingName = name;
        pluginName = name;
    }

    void setFailed (const juce::String& name, const juce::String& reason)
    {
        processor.reset();
        state = SlotState::FailedBypassed;
        pluginName = name;
        failureReason = reason;
    }
};
