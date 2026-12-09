#pragma once
#include "../Engine/ConsoleEngine.h"
#include "../Engine/ConsoleState.h"
#include <JuceHeader.h>

//==============================================================================
// Plug-in hosting layer (Stage A — the hosting format is VST3 internally;
// no user-facing string in this product names a format).
//
//  - AudioPluginFormatManager + KnownPluginList
//  - Out-of-process scanner: a separate helper executable scans each file.
//    A plug-in that crashes the scan kills the helper, gets blacklisted
//    with a plain-language reason, and the console never hangs.
//  - Vetted-list-only at launch: an allowlist file ships with our plug-ins
//    on it; loading anything unlisted is refused at the engine level (the
//    hidden unlisted toggle is a later phase — not built here).
//  - Slot resolution for session/template recall: missing plug-ins come up
//    MISSING and pass dry; version changes are flagged on the slot.
//==============================================================================

class HostedPluginAdapter : public IInsertProcessor
{
public:
    explicit HostedPluginAdapter (std::unique_ptr<juce::AudioPluginInstance> inst)
        : instance (std::move (inst)) {}

    void prepare (double sr, int maxBlock) override;
    void processBlock (juce::AudioBuffer<double>& buffer) override;
    int  getLatencySamples() const override { return instance != nullptr ? instance->getLatencySamples() : 0; }
    bool supportsDoublePrecision() const override
    {
        return instance != nullptr && instance->supportsDoublePrecisionProcessing();
    }
    juce::String getName() const override { return instance != nullptr ? instance->getName() : juce::String(); }

    juce::AudioPluginInstance* getInstance() noexcept { return instance.get(); }

private:
    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::AudioBuffer<float> floatScratch;   // for 32-bit-only plug-ins
    juce::MidiBuffer midiScratch;
};

struct BlacklistEntry
{
    juce::String fileOrIdentifier;
    juce::String reason;   // plain language
};

class PluginHostManager
{
public:
    PluginHostManager();

    void initialise (const juce::File& dataDirectory);  // loads known list + blacklist
    void shutdown();

    juce::AudioPluginFormatManager& getFormatManager() noexcept { return formatManager; }
    juce::KnownPluginList& getKnownList() noexcept { return knownList; }

    // --- vetted list
    void loadVettedList (const juce::File& file);
    bool isVetted (const juce::PluginDescription& desc) const;
    bool isVettedName (const juce::String& name, const juce::String& maker) const;
    int  getVettedCount() const { return vettedNames.size(); }

    // --- out-of-process scan. scannerExe: the helper; if empty, the sibling
    //     of the running executable named "NuConsoleScanner" is used.
    //     Returns number of plug-ins added to the known list.
    int scanDirectory (const juce::File& directory, const juce::File& scannerExe = {});
    // The standard VST3 folders for this platform (Dec 9 pass, Finding 5:
    // the live app must scan on startup — run #4 never scanned at all).
    static juce::Array<juce::File> defaultVst3Folders();
    // Scans every default folder that exists; returns plug-ins added.
    int scanDefaultFolders (const juce::File& scannerExe = {});
    // Persists the known list + blacklist to the data dir (also on shutdown).
    void saveKnownList();
    const std::vector<BlacklistEntry>& getBlacklist() const noexcept { return blacklist; }
    bool isBlacklisted (const juce::String& fileOrIdentifier) const;

    // --- loading into engine slots (off audio thread)
    // Returns true when a live instance is in the slot. On any failure the
    // slot is left FAILED — BYPASSED (dry) or refused for unlisted plug-ins.
    bool loadPluginIntoSlot (ConsoleEngine& engine, int stripIndex, int slotIndex,
                             const juce::PluginDescription& desc,
                             double sampleRate, int maxBlockSize,
                             juce::String& errorOut);
    // Stage B additive: same load path aimed at any strip object, so the
    // library can load into added-bus strips (the engine entry point above
    // only addresses the six main strips). Identical rules: blacklist ->
    // FAILED, unlisted -> refused with the slot left EMPTY, load fault ->
    // FAILED — BYPASSED.
    bool loadPluginIntoStripSlot (ChannelStrip& strip, int slotIndex,
                                  const juce::PluginDescription& desc,
                                  double sampleRate, int maxBlockSize,
                                  juce::String& errorOut);
    void clearSlot (ConsoleEngine& engine, int stripIndex, int slotIndex);

    // CH1 defaults: slot 1 = our mic plug-in, slot 2 = our vocal plug-in,
    // when present in the scan; otherwise the slots come up MISSING.
    void applyCh1Defaults (ConsoleEngine& engine, double sampleRate, int maxBlockSize);

    // Session/template slot resolution: for every strip (and added bus),
    // resolve each slot from saved data. Missing -> MISSING (dry). Found ->
    // load + hand back its state blob. Version mismatch -> note on the slot.
    // Returns the list of missing plug-in names.
    juce::StringArray resolveSlotsFromState (ConsoleEngine& engine, const ConsoleStateData& data,
                                             double sampleRate, int maxBlockSize);

    // State blob for a loaded slot (base64), "" when none.
    juce::String getSlotStateBlob (const ConsoleEngine& engine, int stripIndex, int slotIndex) const;

    std::unique_ptr<juce::PluginDescription> findDescription (const juce::String& name,
                                                              const juce::String& identifier) const;

private:
    bool resolveOneSlot (ChannelStrip& strip, int slotIndex, const SlotStateData& sd,
                         double sampleRate, int maxBlockSize, juce::StringArray& missingOut);

    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownList;
    std::vector<BlacklistEntry> blacklist;
    struct VettedEntry { juce::String name, maker; };
    std::vector<VettedEntry> vettedNames;
    juce::File dataDir;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginHostManager)
};
