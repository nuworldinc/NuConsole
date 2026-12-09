#pragma once
#include "ConsoleEngine.h"

//==============================================================================
// Console state model: ONE file format, three uses (Marcus's ruling,
// Addendum 3) — a shipped preset, a user template, and a session are all
// this same saved state. Plug-in state is stored as opaque blobs from
// getStateInformation, written per-slot so one bad plug-in cannot corrupt
// the rest of the save. Each slot also records name + maker + version so
// recall can flag version changes and missing plug-ins honestly.
//==============================================================================

struct SlotStateData
{
    SlotState wantedState = SlotState::Empty;   // what the file asks for
    juce::String pluginName, pluginMaker, pluginVersion, pluginIdentifier;
    juce::String stateBlobBase64;               // opaque plug-in settings
    bool bypassed = false;
};

struct StripStateData
{
    juce::String name;
    double trimDb = 0.0; bool phaseInvert = false; bool hpfEnabled = false;
    bool stereo = false;
    double faderDb = 0.0; double pan = 0.0;
    bool mute = false, solo = false;
    double sendA = 0.0, sendB = 0.0;
    int sendADest = (int) SendDest::Cue, sendBDest = (int) SendDest::Virtual;
    int sendABus = 0, sendBBus = 0;
    int outputBus = -1;
    int outputDest = (int) StripDest::Master;   // strip output destination (Dec 9 pass); Master default
    bool disabled = false;                      // Channel X state (Dec 9 pass)
    int inputChannelA = 0, inputChannelB = -1;
    std::array<SlotStateData, ChannelStrip::numInsertSlots> slots;
};

struct ConsoleStateData
{
    juce::String stateName;                     // preset/template/session name
    std::array<StripStateData, ConsoleEngine::numStrips> strips;
    std::vector<StripStateData> buses;          // added bus groups
    double masterFaderDb = 0.0;
    double masterSendA = 0.0, masterSendB = 0.0;
    int masterSendADest = (int) SendDest::Cue, masterSendBDest = (int) SendDest::Virtual;
    bool monitorMono = false, monitorDim = false;
    int soloMode = 0;                           // SoloMode
    int masterOutputChannelPair = 4;            // default: outputs 5/6
    int preferredBufferSize = 128;              // preset hint (Tracking 128, Review 512-1024)
    bool fullChainInMonitor = false;            // Review preset: true
    double sampleRate = 48000.0;
};

namespace ConsoleState
{
    // Capture live engine state. getPluginBlob is supplied by the hosting
    // layer: (strip, slot) -> base64 blob ("" when no plug-in / no state).
    ConsoleStateData capture (const ConsoleEngine& engine, const juce::String& name,
                              const std::function<juce::String (int, int)>& getPluginBlob);

    // Apply strip/master/routing state to the engine (NOT plug-in instances —
    // the hosting layer resolves slots from the returned data so it can mark
    // MISSING / version flags). Returns the data for slot resolution.
    void applyNonPluginState (ConsoleEngine& engine, const ConsoleStateData& data);

    juce::ValueTree toValueTree (const ConsoleStateData& data);
    ConsoleStateData fromValueTree (const juce::ValueTree& tree);
    bool saveToFile (const ConsoleStateData& data, const juce::File& file);
    bool loadFromFile (ConsoleStateData& data, const juce::File& file);

    // Duke's shipped presets (plan §4).
    ConsoleStateData makeTrackingPreset();
    ConsoleStateData makeReviewPreset();
}
