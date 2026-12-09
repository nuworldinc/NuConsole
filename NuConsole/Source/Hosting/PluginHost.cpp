#include "PluginHost.h"

//==============================================================================
void HostedPluginAdapter::prepare (double sr, int maxBlock)
{
    if (instance == nullptr) return;
    instance->setPlayConfigDetails (2, 2, sr, maxBlock);
    instance->prepareToPlay (sr, maxBlock);
    floatScratch.setSize (2, maxBlock);
}

void HostedPluginAdapter::processBlock (juce::AudioBuffer<double>& buffer)
{
    if (instance == nullptr) return;
    const int n = buffer.getNumSamples();
    if (instance->supportsDoublePrecisionProcessing())
    {
        instance->processBlock (buffer, midiScratch);
    }
    else
    {
        // Per-plugin precision honesty (Engine Standard): a 32-bit-only
        // plug-in runs float in its slot; the path returns to 64-bit after.
        const int ch = juce::jmin (2, buffer.getNumChannels());
        for (int c = 0; c < ch; ++c)
        {
            auto* d = floatScratch.getWritePointer (c);
            const auto* s = buffer.getReadPointer (c);
            for (int i = 0; i < n; ++i) d[i] = (float) s[i];
        }
        juce::AudioBuffer<float> view (floatScratch.getArrayOfWritePointers(), ch, n);
        instance->processBlock (view, midiScratch);
        for (int c = 0; c < ch; ++c)
        {
            auto* d = buffer.getWritePointer (c);
            const auto* s = floatScratch.getReadPointer (c);
            for (int i = 0; i < n; ++i) d[i] = (double) s[i];
        }
    }
    midiScratch.clear();
}

//==============================================================================
PluginHostManager::PluginHostManager()
{
    formatManager.addFormat (new juce::VST3PluginFormat());
}

void PluginHostManager::initialise (const juce::File& dataDirectory)
{
    dataDir = dataDirectory;
    dataDir.createDirectory();
    auto listFile = dataDir.getChildFile ("known-plugins.xml");
    if (listFile.existsAsFile())
    {
        auto xml = juce::XmlDocument::parse (listFile);
        if (xml != nullptr) knownList.recreateFromXml (*xml);
    }
    auto blFile = dataDir.getChildFile ("blacklist.txt");
    if (blFile.existsAsFile())
    {
        for (auto line : juce::StringArray::fromLines (blFile.loadFileAsString()))
        {
            auto parts = juce::StringArray::fromTokens (line, "|", "");
            if (parts.size() >= 2)
                blacklist.push_back ({ parts[0].trim(), parts[1].trim() });
        }
    }
}

void PluginHostManager::saveKnownList()
{
    if (dataDir == juce::File()) return;
    std::unique_ptr<juce::XmlElement> xml (knownList.createXml());
    if (xml != nullptr) xml->writeTo (dataDir.getChildFile ("known-plugins.xml"));
    juce::String bl;
    for (auto& e : blacklist) bl += e.fileOrIdentifier + " | " + e.reason + "\n";
    dataDir.getChildFile ("blacklist.txt").replaceWithText (bl);
}

void PluginHostManager::shutdown()
{
    saveKnownList();
}

juce::Array<juce::File> PluginHostManager::defaultVst3Folders()
{
    juce::Array<juce::File> folders;
   #if JUCE_WINDOWS
    folders.add (juce::File ("C:\\Program Files\\Common Files\\VST3"));
    auto localAppData = juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
    if (localAppData.isNotEmpty())
        folders.add (juce::File (localAppData).getChildFile ("Programs\\Common\\VST3"));
   #elif JUCE_MAC
    folders.add (juce::File ("/Library/Audio/Plug-Ins/VST3"));
    folders.add (juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                     .getChildFile ("Library/Audio/Plug-Ins/VST3"));
   #else
    folders.add (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".vst3"));
    folders.add (juce::File ("/usr/lib/vst3"));
    folders.add (juce::File ("/usr/local/lib/vst3"));
   #endif
    return folders;
}

int PluginHostManager::scanDefaultFolders (const juce::File& scannerExe)
{
    int added = 0;
    for (auto& dir : defaultVst3Folders())
        if (dir.isDirectory())
            added += scanDirectory (dir, scannerExe);
    saveKnownList();
    return added;
}

bool PluginHostManager::isBlacklisted (const juce::String& id) const
{
    for (auto& e : blacklist) if (e.fileOrIdentifier == id) return true;
    return false;
}

// --- vetted list ---------------------------------------------------------------

void PluginHostManager::loadVettedList (const juce::File& file)
{
    vettedNames.clear();
    if (! file.existsAsFile()) return;
    for (auto line : juce::StringArray::fromLines (file.loadFileAsString()))
    {
        auto t = line.trim();
        if (t.isEmpty() || t.startsWithChar ('#')) continue;
        auto parts = juce::StringArray::fromTokens (t, "|", "");
        VettedEntry e;
        e.name = parts[0].trim();
        e.maker = parts.size() > 1 ? parts[1].trim() : juce::String();
        if (e.name.isNotEmpty()) vettedNames.push_back (e);
    }
}

bool PluginHostManager::isVettedName (const juce::String& name, const juce::String& maker) const
{
    for (auto& e : vettedNames)
    {
        if (name.equalsIgnoreCase (e.name)
            && (e.maker.isEmpty() || maker.containsIgnoreCase (e.maker) || e.maker.containsIgnoreCase (maker)))
            return true;
    }
    return false;
}

bool PluginHostManager::isVetted (const juce::PluginDescription& desc) const
{
    return isVettedName (desc.name, desc.manufacturerName);
}

// --- out-of-process scan ---------------------------------------------------------

int PluginHostManager::scanDirectory (const juce::File& directory, const juce::File& scannerExe)
{
    juce::File helper = scannerExe;
    if (helper == juce::File())
        helper = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                     .getSiblingFile ("NuConsoleScanner");
    if (! helper.existsAsFile())
        return 0; // no helper available on this machine yet; scan is a no-op, never a hang

    int added = 0;
    juce::Array<juce::File> files;
    // A .vst3 bundle is a DIRECTORY on this platform (and on macOS/Windows),
    // so the search must include directories — with findFiles alone the scan
    // could never find a real plug-in (Stage B find, exercised end-to-end
    // against the built NuMic/NuVox bundles).
    directory.findChildFiles (files, juce::File::findFilesAndDirectories, true, "*.vst3");
    for (auto& f : files)
    {
        const auto id = f.getFullPathName();
        if (isBlacklisted (id)) continue;

        auto resultFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("nuconsole-scan-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()) + ".txt");
        juce::ChildProcess proc;
        juce::StringArray args { helper.getFullPathName(), id, resultFile.getFullPathName() };
        bool ok = false;
        juce::PluginDescription desc;
        if (proc.start (args))
        {
            // The helper gets 20 s per plug-in; a hang or crash blacklists it.
            if (proc.waitForProcessToFinish (20000) && proc.getExitCode() == 0 && resultFile.existsAsFile())
            {
                auto lines = juce::StringArray::fromLines (resultFile.loadFileAsString());
                if (lines.size() >= 6 && lines[0] == "OK")
                {
                    desc.name = lines[1];
                    desc.manufacturerName = lines[2];
                    desc.version = lines[3];
                    desc.category = lines[4];
                    desc.fileOrIdentifier = id;
                    desc.pluginFormatName = "VST3";
                    desc.isInstrument = lines[5] == "1";
                    desc.numInputChannels = 2;
                    desc.numOutputChannels = 2;
                    // Stage B: prefer the helper's full description XML
                    // (line 7) — it carries the format class IDs the loader
                    // needs; the hand-built fields above are the fallback.
                    if (lines.size() >= 7 && lines[6].isNotEmpty())
                    {
                        if (auto xml = juce::XmlDocument::parse (lines[6]))
                        {
                            juce::PluginDescription full;
                            if (full.loadFromXml (*xml))
                            {
                                full.fileOrIdentifier = id;
                                desc = full;
                            }
                        }
                    }
                    ok = true;
                }
            }
        }
        resultFile.deleteFile();
        if (ok)
        {
            knownList.addType (desc);
            ++added;
        }
        else
        {
            blacklist.push_back ({ id, "This plug-in stopped responding while it was being checked, so it was blocked. The console was not affected." });
        }
    }
    return added;
}

// --- loading ----------------------------------------------------------------------

std::unique_ptr<juce::PluginDescription> PluginHostManager::findDescription (
    const juce::String& name, const juce::String& identifier) const
{
    for (int i = 0; i < knownList.getNumTypes(); ++i)
    {
        auto d = knownList.getType (i);
        if (d == nullptr) continue;
        if (identifier.isNotEmpty() && d->fileOrIdentifier == identifier)
            return std::make_unique<juce::PluginDescription> (*d);
        if (identifier.isEmpty() && d->name.equalsIgnoreCase (name))
            return std::make_unique<juce::PluginDescription> (*d);
    }
    return nullptr;
}

bool PluginHostManager::loadPluginIntoSlot (ConsoleEngine& engine, int stripIndex, int slotIndex,
                                            const juce::PluginDescription& desc,
                                            double sampleRate, int maxBlockSize,
                                            juce::String& errorOut)
{
    return loadPluginIntoStripSlot (engine.strip (stripIndex), slotIndex, desc,
                                    sampleRate, maxBlockSize, errorOut);
}

bool PluginHostManager::loadPluginIntoStripSlot (ChannelStrip& strip, int slotIndex,
                                                 const juce::PluginDescription& desc,
                                                 double sampleRate, int maxBlockSize,
                                                 juce::String& errorOut)
{
    auto& slot = strip.inserts[(size_t) slotIndex];

    if (isBlacklisted (desc.fileOrIdentifier))
    {
        slot.setFailed (desc.name, "This plug-in was blocked after it stopped responding during a check.");
        errorOut = slot.failureReason;
        return false;
    }
    if (! isVetted (desc))
    {
        // Vetted-list-only at launch (Marcus, Addendum 4 item 3). The slot is
        // left EMPTY — the plug-in was never attempted, not a failure.
        slot.clearToEmpty();
        errorOut = "Only plug-ins on the checked list can be loaded right now.";
        return false;
    }

    juce::String err;
    auto instance = formatManager.createPluginInstance (desc, sampleRate, maxBlockSize, err);
    if (instance == nullptr)
    {
        slot.setFailed (desc.name, "This plug-in could not be loaded, so this slot passes your sound through unchanged.");
        errorOut = err.isNotEmpty() ? err : slot.failureReason;
        return false;
    }

    auto adapter = std::make_unique<HostedPluginAdapter> (std::move (instance));
    adapter->prepare (sampleRate, maxBlockSize);
    slot.processor = std::move (adapter);
    slot.pluginName = desc.name;
    slot.pluginMaker = desc.manufacturerName;
    slot.pluginVersion = desc.version;
    slot.pluginIdentifier = desc.fileOrIdentifier;
    slot.missingName.clear(); slot.versionNote.clear(); slot.failureReason.clear();
    slot.bypassed = false;
    slot.state = SlotState::Loaded;
    return true;
}

void PluginHostManager::clearSlot (ConsoleEngine& engine, int stripIndex, int slotIndex)
{
    engine.strip (stripIndex).inserts[(size_t) slotIndex].clearToEmpty();
}

void PluginHostManager::applyCh1Defaults (ConsoleEngine& engine, double sampleRate, int maxBlockSize)
{
    const char* wanted[2] = { "NuMic", "NuVox" };
    for (int s = 0; s < 2; ++s)
    {
        auto desc = findDescription (wanted[s], {});
        juce::String err;
        if (desc == nullptr || ! loadPluginIntoSlot (engine, ConsoleEngine::idxVocal, s, *desc, sampleRate, maxBlockSize, err))
        {
            auto& slot = engine.strip (ConsoleEngine::idxVocal).inserts[(size_t) s];
            if (slot.state.load() != SlotState::Loaded)
                slot.setMissing (wanted[s]);   // absent: MISSING, never a crash
        }
    }
}

juce::String PluginHostManager::getSlotStateBlob (const ConsoleEngine& engine, int stripIndex, int slotIndex) const
{
    ChannelStrip* stripPtr = nullptr;
    if (stripIndex >= 0 && stripIndex < ConsoleEngine::numStrips)
        stripPtr = &const_cast<ChannelStrip&> (engine.strip (stripIndex));
    else if (stripIndex >= ConsoleEngine::numStrips)
        stripPtr = const_cast<ConsoleEngine&> (engine).bus (stripIndex - ConsoleEngine::numStrips);
    if (stripPtr == nullptr) return {};
    auto& slot = stripPtr->inserts[(size_t) slotIndex];
    auto* adapter = dynamic_cast<HostedPluginAdapter*> (slot.processor.get());
    if (adapter == nullptr || adapter->getInstance() == nullptr) return {};
    juce::MemoryBlock mb;
    adapter->getInstance()->getStateInformation (mb);
    return mb.toBase64Encoding();
}

bool PluginHostManager::resolveOneSlot (ChannelStrip& strip, int slotIndex, const SlotStateData& sd,
                                        double sampleRate, int maxBlockSize, juce::StringArray& missingOut)
{
    auto& slot = strip.inserts[(size_t) slotIndex];
    if (sd.wantedState == SlotState::Empty || sd.pluginName.isEmpty())
    {
        slot.clearToEmpty();
        return true;
    }
    auto desc = findDescription (sd.pluginName, sd.pluginIdentifier);
    if (desc == nullptr)
    {
        slot.setMissing (sd.pluginName);
        slot.pluginMaker = sd.pluginMaker;      // keep the saved maker/version
        slot.pluginVersion = sd.pluginVersion;  // so MISSING rows can show them
        missingOut.addIfNotAlreadyThere (sd.pluginName);
        return false;
    }
    // Load via a temporary engine-free path: reuse loadPluginIntoSlot logic
    // by hand here (it needs a ConsoleEngine for other strips; do it inline).
    if (isBlacklisted (desc->fileOrIdentifier))
    {
        slot.setFailed (desc->name, "This plug-in was blocked after it stopped responding during a check.");
        return false;
    }
    if (! isVetted (*desc))
    {
        slot.setMissing (sd.pluginName);
        slot.pluginMaker = sd.pluginMaker;      // keep the saved maker/version
        slot.pluginVersion = sd.pluginVersion;  // so MISSING rows can show them
        missingOut.addIfNotAlreadyThere (sd.pluginName);
        return false;
    }
    juce::String err;
    auto instance = formatManager.createPluginInstance (*desc, sampleRate, maxBlockSize, err);
    if (instance == nullptr)
    {
        slot.setFailed (desc->name, "This plug-in could not be loaded, so this slot passes your sound through unchanged.");
        return false;
    }
    auto adapter = std::make_unique<HostedPluginAdapter> (std::move (instance));
    adapter->prepare (sampleRate, maxBlockSize);
    if (sd.stateBlobBase64.isNotEmpty())
    {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding (sd.stateBlobBase64))
            adapter->getInstance()->setStateInformation (mb.getData(), (int) mb.getSize());
    }
    slot.processor = std::move (adapter);
    slot.pluginName = desc->name;
    slot.pluginMaker = desc->manufacturerName;
    slot.pluginVersion = desc->version;
    slot.pluginIdentifier = desc->fileOrIdentifier;
    slot.bypassed = sd.bypassed;
    slot.state = SlotState::Loaded;
    if (sd.pluginVersion.isNotEmpty() && desc->version.isNotEmpty()
        && ! sd.pluginVersion.equalsIgnoreCase (desc->version))
        slot.versionNote = "saved under v" + sd.pluginVersion + " - now v" + desc->version;
    return true;
}

juce::StringArray PluginHostManager::resolveSlotsFromState (ConsoleEngine& engine, const ConsoleStateData& data,
                                                            double sampleRate, int maxBlockSize)
{
    juce::StringArray missing;
    for (int i = 0; i < ConsoleEngine::numStrips; ++i)
        for (int s = 0; s < ChannelStrip::numInsertSlots; ++s)
            resolveOneSlot (engine.strip (i), s, data.strips[(size_t) i].slots[(size_t) s], sampleRate, maxBlockSize, missing);
    for (size_t b = 0; b < data.buses.size(); ++b)
        if (auto* busStrip = engine.bus ((int) b))
            for (int s = 0; s < ChannelStrip::numInsertSlots; ++s)
                resolveOneSlot (*busStrip, s, data.buses[b].slots[(size_t) s], sampleRate, maxBlockSize, missing);
    return missing;
}
