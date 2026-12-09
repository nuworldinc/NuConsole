#include "ConsoleState.h"

namespace ConsoleState
{

static StripStateData captureStrip (const ChannelStrip& s,
                                    const std::function<juce::String (int, int)>& blobFn,
                                    int stripIndex)
{
    StripStateData d;
    d.name = s.name;
    d.trimDb = s.trimDb.load(); d.phaseInvert = s.phaseInvert.load(); d.hpfEnabled = s.hpfEnabled.load();
    d.stereo = s.stereo.load();
    d.faderDb = s.getFaderDb(); d.pan = s.pan.load();
    d.mute = s.mute.load(); d.solo = s.solo.load();
    d.sendA = s.sendA.load(); d.sendB = s.sendB.load();
    d.sendADest = s.sendADest.load(); d.sendBDest = s.sendBDest.load();
    d.sendABus = s.sendABus.load(); d.sendBBus = s.sendBBus.load();
    d.outputBus = s.outputBus.load();
    d.outputDest = s.outputDest.load();
    d.disabled = s.disabled.load();
    d.inputChannelA = s.inputChannelA.load(); d.inputChannelB = s.inputChannelB.load();
    for (int i = 0; i < ChannelStrip::numInsertSlots; ++i)
    {
        const auto& slot = s.inserts[(size_t) i];
        auto& sd = d.slots[(size_t) i];
        sd.wantedState = slot.state.load();
        sd.pluginName = slot.pluginName;
        sd.pluginMaker = slot.pluginMaker;
        sd.pluginVersion = slot.pluginVersion;
        sd.pluginIdentifier = slot.pluginIdentifier;
        sd.bypassed = slot.bypassed.load();
        if (blobFn) sd.stateBlobBase64 = blobFn (stripIndex, i);
        if (sd.wantedState == SlotState::Missing && sd.pluginName.isEmpty())
            sd.pluginName = slot.missingName;
    }
    return d;
}

static void applyStrip (ChannelStrip& s, const StripStateData& d)
{
    s.name = d.name;
    s.trimDb = d.trimDb; s.phaseInvert = d.phaseInvert; s.hpfEnabled = d.hpfEnabled;
    s.stereo = d.stereo;
    s.setFaderDb (d.faderDb); s.pan = d.pan;
    s.mute = d.mute; s.solo = d.solo;
    s.sendA = d.sendA; s.sendB = d.sendB;
    s.sendADest = juce::jlimit (0, 2, d.sendADest); s.sendBDest = juce::jlimit (0, 2, d.sendBDest);
    s.sendABus = juce::jmax (0, d.sendABus); s.sendBBus = juce::jmax (0, d.sendBBus);
    s.outputBus = d.outputBus;
    s.outputDest = juce::jlimit ((int) StripDest::Master, (int) StripDest::Bus, d.outputDest);
    s.disabled = d.disabled;
    s.inputChannelA = d.inputChannelA; s.inputChannelB = d.inputChannelB;
}

ConsoleStateData capture (const ConsoleEngine& engine, const juce::String& name,
                          const std::function<juce::String (int, int)>& getPluginBlob)
{
    ConsoleStateData data;
    data.stateName = name;
    data.sampleRate = engine.getSampleRate();
    for (int i = 0; i < ConsoleEngine::numStrips; ++i)
        data.strips[(size_t) i] = captureStrip (engine.strip (i), getPluginBlob, i);
    // Added buses are captured as extra strips (strip index offset by numStrips)
    auto& eng = const_cast<ConsoleEngine&> (engine);
    for (int b = 0; b < eng.getNumBuses(); ++b)
        if (auto* busStrip = eng.bus (b))
            data.buses.push_back (captureStrip (*busStrip, getPluginBlob, ConsoleEngine::numStrips + b));
    data.masterFaderDb = engine.masterFaderDb.load();
    data.masterSendA = engine.masterSendA.load();
    data.masterSendB = engine.masterSendB.load();
    data.masterSendADest = engine.masterSendADest.load();
    data.masterSendBDest = engine.masterSendBDest.load();
    data.monitorMono = engine.monitorMono.load();
    data.monitorDim = engine.monitorDim.load();
    data.soloMode = (int) engine.soloMode.load();
    data.masterOutputChannelPair = engine.masterOutputChannelPair.load();
    return data;
}

void applyNonPluginState (ConsoleEngine& engine, const ConsoleStateData& data)
{
    for (int i = 0; i < ConsoleEngine::numStrips; ++i)
        applyStrip (engine.strip (i), data.strips[(size_t) i]);

    while (engine.getNumBuses() > (int) data.buses.size()) engine.removeBus (engine.getNumBuses() - 1);
    while (engine.getNumBuses() < (int) data.buses.size()) engine.addBus (data.buses[(size_t) engine.getNumBuses()].name);
    for (size_t b = 0; b < data.buses.size(); ++b)
        if (auto* busStrip = engine.bus ((int) b))
            applyStrip (*busStrip, data.buses[b]);

    // Sanitise destinations against the board that actually exists now:
    // a destination that is illegal for the strip kind, or a bus index that
    // no longer exists, falls back to Master — never a silently lost strip.
    auto sanitise = [&engine] (ChannelStrip& s, bool isCueStrip, bool isBusStrip)
    {
        auto dest = (StripDest) s.outputDest.load();
        if (! isLegalOutputDest (dest, isCueStrip, isBusStrip)
            || (dest == StripDest::Bus
                && (s.outputBus.load() < 0 || s.outputBus.load() >= engine.getNumBuses())))
        {
            s.outputDest = (int) StripDest::Master;
            s.outputBus = -1;
        }
    };
    for (int i = 0; i < ConsoleEngine::numStrips; ++i)
        sanitise (engine.strip (i), i == ConsoleEngine::idxCue, false);
    for (int b = 0; b < engine.getNumBuses(); ++b)
        if (auto* busStrip = engine.bus (b)) sanitise (*busStrip, false, true);

    engine.masterFaderDb = data.masterFaderDb;
    engine.masterSendA = data.masterSendA;
    engine.masterSendB = data.masterSendB;
    engine.masterSendADest = juce::jlimit (0, 1, data.masterSendADest);
    engine.masterSendBDest = juce::jlimit (0, 1, data.masterSendBDest);
    engine.monitorMono = data.monitorMono;
    engine.monitorDim = data.monitorDim;
    engine.soloMode = (SoloMode) juce::jlimit (0, 2, data.soloMode);
    engine.masterOutputChannelPair = data.masterOutputChannelPair;
}

// --- serialisation ----------------------------------------------------------

static juce::ValueTree slotToTree (const SlotStateData& s)
{
    juce::ValueTree t ("SLOT");
    t.setProperty ("state", (int) s.wantedState, nullptr);
    t.setProperty ("name", s.pluginName, nullptr);
    t.setProperty ("maker", s.pluginMaker, nullptr);
    t.setProperty ("version", s.pluginVersion, nullptr);
    t.setProperty ("identifier", s.pluginIdentifier, nullptr);
    t.setProperty ("blob", s.stateBlobBase64, nullptr);
    t.setProperty ("bypassed", s.bypassed, nullptr);
    return t;
}

static SlotStateData slotFromTree (const juce::ValueTree& t)
{
    SlotStateData s;
    s.wantedState = (SlotState) (int) t.getProperty ("state", 0);
    s.pluginName = t.getProperty ("name").toString();
    s.pluginMaker = t.getProperty ("maker").toString();
    s.pluginVersion = t.getProperty ("version").toString();
    s.pluginIdentifier = t.getProperty ("identifier").toString();
    s.stateBlobBase64 = t.getProperty ("blob").toString();
    s.bypassed = (bool) t.getProperty ("bypassed", false);
    return s;
}

static juce::ValueTree stripToTree (const StripStateData& d, const char* tag)
{
    juce::ValueTree t (tag);
    t.setProperty ("name", d.name, nullptr);
    t.setProperty ("trimDb", d.trimDb, nullptr);
    t.setProperty ("phase", d.phaseInvert, nullptr);
    t.setProperty ("hpf", d.hpfEnabled, nullptr);
    t.setProperty ("stereo", d.stereo, nullptr);
    t.setProperty ("faderDb", d.faderDb, nullptr);
    t.setProperty ("pan", d.pan, nullptr);
    t.setProperty ("mute", d.mute, nullptr);
    t.setProperty ("solo", d.solo, nullptr);
    t.setProperty ("sendA", d.sendA, nullptr);
    t.setProperty ("sendB", d.sendB, nullptr);
    t.setProperty ("sendADest", d.sendADest, nullptr);
    t.setProperty ("sendBDest", d.sendBDest, nullptr);
    t.setProperty ("sendABus", d.sendABus, nullptr);
    t.setProperty ("sendBBus", d.sendBBus, nullptr);
    t.setProperty ("outputBus", d.outputBus, nullptr);
    t.setProperty ("outputDest", d.outputDest, nullptr);
    t.setProperty ("disabled", d.disabled, nullptr);
    t.setProperty ("inA", d.inputChannelA, nullptr);
    t.setProperty ("inB", d.inputChannelB, nullptr);
    for (auto& s : d.slots) t.addChild (slotToTree (s), -1, nullptr);
    return t;
}

static StripStateData stripFromTree (const juce::ValueTree& t, bool defaultDisabledWhenFieldMissing = false)
{
    StripStateData d;
    d.name = t.getProperty ("name").toString();
    d.trimDb = (double) t.getProperty ("trimDb", 0.0);
    d.phaseInvert = (bool) t.getProperty ("phase", false);
    d.hpfEnabled = (bool) t.getProperty ("hpf", false);
    d.stereo = (bool) t.getProperty ("stereo", false);
    d.faderDb = (double) t.getProperty ("faderDb", 0.0);
    d.pan = (double) t.getProperty ("pan", 0.0);
    d.mute = (bool) t.getProperty ("mute", false);
    d.solo = (bool) t.getProperty ("solo", false);
    d.sendA = (double) t.getProperty ("sendA", 0.0);
    d.sendB = (double) t.getProperty ("sendB", 0.0);
    d.sendADest = (int) t.getProperty ("sendADest", (int) SendDest::Cue);
    d.sendBDest = (int) t.getProperty ("sendBDest", (int) SendDest::Virtual);
    d.sendABus = (int) t.getProperty ("sendABus", 0);
    d.sendBBus = (int) t.getProperty ("sendBBus", 0);
    d.outputBus = (int) t.getProperty ("outputBus", -1);
    // Old files have no "outputDest": there, outputBus >= 0 WAS the routing
    // (strip -> that bus), so honour it exactly; otherwise Master default.
    d.outputDest = t.hasProperty ("outputDest")
                       ? (int) t.getProperty ("outputDest")
                       : (d.outputBus >= 0 ? (int) StripDest::Bus : (int) StripDest::Master);
    // Old state files (everything saved before this pass, including the
    // run #4 last-session file) have no "disabled" property. Missing field
    // -> the caller's default: for CH5 that default is DISABLED, per
    // Sonny's direction that the DAW return sits free (he never used CH5 —
    // it carried nothing on his machine — so this cannot cut a strip he
    // was hearing). Every other strip defaults to enabled, as before.
    d.disabled = t.hasProperty ("disabled") ? (bool) t.getProperty ("disabled")
                                             : defaultDisabledWhenFieldMissing;
    d.inputChannelA = (int) t.getProperty ("inA", 0);
    d.inputChannelB = (int) t.getProperty ("inB", -1);
    int si = 0;
    for (auto child : t)
        if (child.hasType ("SLOT") && si < ChannelStrip::numInsertSlots)
            d.slots[(size_t) si++] = slotFromTree (child);
    return d;
}

juce::ValueTree toValueTree (const ConsoleStateData& data)
{
    juce::ValueTree t ("NUCONSOLE_STATE");
    t.setProperty ("formatVersion", 1, nullptr);
    t.setProperty ("name", data.stateName, nullptr);
    t.setProperty ("masterFaderDb", data.masterFaderDb, nullptr);
    t.setProperty ("masterSendA", data.masterSendA, nullptr);
    t.setProperty ("masterSendB", data.masterSendB, nullptr);
    t.setProperty ("masterSendADest", data.masterSendADest, nullptr);
    t.setProperty ("masterSendBDest", data.masterSendBDest, nullptr);
    t.setProperty ("monitorMono", data.monitorMono, nullptr);
    t.setProperty ("monitorDim", data.monitorDim, nullptr);
    t.setProperty ("soloMode", data.soloMode, nullptr);
    t.setProperty ("masterOutputChannelPair", data.masterOutputChannelPair, nullptr);
    t.setProperty ("preferredBufferSize", data.preferredBufferSize, nullptr);
    t.setProperty ("fullChainInMonitor", data.fullChainInMonitor, nullptr);
    t.setProperty ("sampleRate", data.sampleRate, nullptr);
    for (auto& s : data.strips) t.addChild (stripToTree (s, "STRIP"), -1, nullptr);
    for (auto& b : data.buses)  t.addChild (stripToTree (b, "BUS"), -1, nullptr);
    return t;
}

ConsoleStateData fromValueTree (const juce::ValueTree& tree)
{
    ConsoleStateData data;
    data.stateName = tree.getProperty ("name").toString();
    data.masterFaderDb = (double) tree.getProperty ("masterFaderDb", 0.0);
    data.masterSendA = (double) tree.getProperty ("masterSendA", 0.0);
    data.masterSendB = (double) tree.getProperty ("masterSendB", 0.0);
    data.masterSendADest = (int) tree.getProperty ("masterSendADest", (int) SendDest::Cue);
    data.masterSendBDest = (int) tree.getProperty ("masterSendBDest", (int) SendDest::Virtual);
    data.monitorMono = (bool) tree.getProperty ("monitorMono", false);
    data.monitorDim = (bool) tree.getProperty ("monitorDim", false);
    data.soloMode = (int) tree.getProperty ("soloMode", 0);
    data.masterOutputChannelPair = (int) tree.getProperty ("masterOutputChannelPair", 4);
    data.preferredBufferSize = (int) tree.getProperty ("preferredBufferSize", 128);
    data.fullChainInMonitor = (bool) tree.getProperty ("fullChainInMonitor", false);
    data.sampleRate = (double) tree.getProperty ("sampleRate", 48000.0);
    int si = 0;
    for (auto child : tree)
    {
        if (child.hasType ("STRIP") && si < ConsoleEngine::numStrips)
        {
            // CH5 (index idxDawReturn) is the only strip whose missing-field
            // default is disabled — see stripFromTree.
            data.strips[(size_t) si] = stripFromTree (child, si == ConsoleEngine::idxDawReturn);
            ++si;
        }
        else if (child.hasType ("BUS"))
            data.buses.push_back (stripFromTree (child));
    }
    return data;
}

bool saveToFile (const ConsoleStateData& data, const juce::File& file)
{
    auto tree = toValueTree (data);
    std::unique_ptr<juce::XmlElement> xml (tree.createXml());
    return xml != nullptr && xml->writeTo (file);
}

bool loadFromFile (ConsoleStateData& data, const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName ("NUCONSOLE_STATE")) return false;
    data = fromValueTree (juce::ValueTree::fromXml (*xml));
    return true;
}

// --- Duke's shipped presets ---------------------------------------------------

static ConsoleStateData basePreset (const juce::String& name)
{
    ConsoleStateData d;
    d.stateName = name;
    const char* names[ConsoleEngine::numStrips] =
        { "VOCAL", "INSTRUMENT", "MUSIC IN", "VIRTUAL 1/2", "VIRTUAL 3/4", "CUE MIX" };
    const bool stereoFlags[ConsoleEngine::numStrips] = { false, false, true, true, true, true };
    const int inA[ConsoleEngine::numStrips] = { 0, 1, 2, 4, 6, 0 };
    const int inB[ConsoleEngine::numStrips] = { -1, -1, 3, 5, 7, 1 };
    for (int i = 0; i < ConsoleEngine::numStrips; ++i)
    {
        d.strips[(size_t) i].name = names[i];
        d.strips[(size_t) i].stereo = stereoFlags[i];
        d.strips[(size_t) i].inputChannelA = inA[i];
        d.strips[(size_t) i].inputChannelB = inB[i];
    }
    // Fresh-state shape: CH5 (the DAW return) starts X-off, per Sonny's
    // one-way console -> DAW flow (Finding 6c).
    d.strips[(size_t) ConsoleEngine::idxDawReturn].disabled = true;
    // CH1 default chain, Duke's order: our mic plug-in, then our vocal plug-in.
    d.strips[0].slots[0].wantedState = SlotState::Loaded;
    d.strips[0].slots[0].pluginName = "NuMic";
    d.strips[0].slots[1].wantedState = SlotState::Loaded;
    d.strips[0].slots[1].pluginName = "NuVox";
    return d;
}

ConsoleStateData makeTrackingPreset()
{
    auto d = basePreset ("Tracking");
    d.preferredBufferSize = 128;      // live chain, print wet + dry
    d.fullChainInMonitor = false;
    return d;
}

ConsoleStateData makeReviewPreset()
{
    auto d = basePreset ("Review");
    d.preferredBufferSize = 1024;     // full chain in the monitor path too
    d.fullChainInMonitor = true;
    return d;
}

} // namespace ConsoleState
