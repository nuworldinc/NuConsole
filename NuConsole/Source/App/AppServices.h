#pragma once
#include <JuceHeader.h>
#include "../Engine/ConsoleEngine.h"
#include "../Engine/ConsoleState.h"
#include "../Hosting/PluginHost.h"
#include "../Print/PrintEngine.h"

//==============================================================================
// Shared services handed to every Stage B UI component: the Stage A engine,
// hosting and print engine, plus the app-level callbacks the components
// cannot own themselves (view switching, editor windows, layout rebuilds).
//
// Strip identity across the UI: 0..5 = the six main strips,
// 100 + b = added bus b, -1 = the stereo master.
//==============================================================================

namespace ncid
{
    inline bool isBusId (int id)  { return id >= 100; }
    inline int  busIndex (int id) { return id - 100; }
    inline int  busId (int index) { return 100 + index; }
    inline constexpr int masterId = -1;
}

struct ConsoleServices
{
    ConsoleServices (ConsoleEngine& e, PluginHostManager& h, PrintEngine& p)
        : engine (e), host (h), printEngine (p) {}

    ConsoleEngine& engine;
    PluginHostManager& host;
    PrintEngine& printEngine;

    double sampleRate = 48000.0;
    int    maxBlockSize = 8192;

    juce::File templatesDir;
    juce::File takesDir;

    // Session facts shown on the face.
    juce::String currentStateName { "Vocal Tracking Chain 1" };
    bool fullChainInMonitor = false;   // Review preset: monitor hears the full chain

    // Talkback (basic P1): while true, the app callback diverts the flagged
    // talkback input (device input 2) out of its strip and into the cue feed.
    std::atomic<bool> talkbackActive { false };
    static constexpr int talkbackInputChannel = 1;   // device input 2

    // --- callbacks, wired by MainComponent ---------------------------------
    std::function<void (int stripId)> requestLibraryFor;          // open library aimed at a strip
    std::function<void (int stripId, int slot)> requestSlotEditor; // open a loaded plug-in's editor
    std::function<void()> layoutChanged;   // buses added/removed -> rebuild strip components
    std::function<void()> stateRebuilt;    // preset/template applied -> re-sync every control
    std::function<void()> namesChanged;    // a name plate was renamed
    std::function<void()> togglePrint;     // header/master PRINT pressed
    std::function<bool()> isPrinting;
    std::function<void()> rescanPlugins;   // library RESCAN button -> live plug-in scan (wired by MainComponent)

    ChannelStrip* stripForId (int id) const
    {
        if (id >= 0 && id < ConsoleEngine::numStrips)
            return &const_cast<ChannelStrip&> (engine.strip (id));
        if (ncid::isBusId (id))
            return const_cast<ConsoleEngine&> (engine).bus (ncid::busIndex (id));
        return nullptr;
    }

    // Capture the live console as state data (plug-in blobs via the host).
    ConsoleStateData captureState (const juce::String& name) const
    {
        return ConsoleState::capture (engine, name,
            [this] (int stripIdx, int slot) { return host.getSlotStateBlob (engine, stripIdx, slot); });
    }

    // Apply state data end to end: strip/master values, then slot resolution
    // (missing plug-ins come up MISSING and pass dry — never a crash).
    juce::StringArray applyState (const ConsoleStateData& data)
    {
        ConsoleState::applyNonPluginState (const_cast<ConsoleEngine&> (engine), data);
        currentStateName = data.stateName;
        fullChainInMonitor = data.fullChainInMonitor;
        auto missing = host.resolveSlotsFromState (const_cast<ConsoleEngine&> (engine), data,
                                                   sampleRate, maxBlockSize);
        if (stateRebuilt) stateRebuilt();
        if (layoutChanged) layoutChanged();
        return missing;
    }
};
