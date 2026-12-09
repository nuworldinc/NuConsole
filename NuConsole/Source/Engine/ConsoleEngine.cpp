#include "ConsoleEngine.h"
#include "../Print/PrintEngine.h"

ConsoleEngine::ConsoleEngine()
{
    auto setup = [this] (int i, const char* name, bool frontEnd, bool stereoStrip,
                         int chA, int chB, bool soloSafeFlag)
    {
        auto& s = strips[(size_t) i];
        s.defaultName = name;
        s.name = name;
        s.hasFrontEnd = frontEnd;
        s.stereo = stereoStrip;
        s.inputChannelA = chA;
        s.inputChannelB = chB;
        s.soloSafe = soloSafeFlag;
    };
    setup (idxVocal,     "VOCAL",      true,  false, 0, -1, false);
    setup (idxInstrument,"INSTRUMENT", true,  false, 1, -1, false);
    setup (idxMusic,     "MUSIC IN",   false, true,  2,  3, false);
    setup (idxVirtual,   "VIRTUAL 1/2",false, true,  4,  5, false);
    setup (idxDawReturn, "VIRTUAL 3/4",false, true,  6,  7, true);  // DAW return: solo-safe
    // Sonny's one-way flow (Dec 9, Finding 6c): console -> your DAW, and the
    // DAW plays back through its own output. So in a FRESH state CH5 (the
    // DAW return) starts X-off — the strip sits free until he turns it on.
    // A template/session that explicitly saved CH5 enabled recalls enabled
    // (ConsoleState only takes this default for fresh/missing state).
    strips[(size_t) idxDawReturn].disabled = true;
    // CH6 CUE: its "input" is the cue-send sum built inside processBlock.
    setup (idxCue,       "CUE MIX",    false, true,  0,  1, true);   // cue: solo-safe
}

void ConsoleEngine::prepare (double sr, int maxBlockSize)
{
    sampleRate = sr;
    maxBlock = maxBlockSize;
    inputD.setSize (8, maxBlockSize);
    busD.setSize (2, maxBlockSize);
    monitorD.setSize (2, maxBlockSize);
    cueSumD.setSize (2, maxBlockSize);
    cueOutD.setSize (2, maxBlockSize);
    fxReturn.setSize (2, maxBlockSize);
    fxLateD.setSize (2, maxBlockSize);
    virt34D.setSize (2, maxBlockSize);
    masterFeedD.setSize (2, maxBlockSize);
    printWetTap.setSize (2, maxBlockSize);
    printDryTap.setSize (2, maxBlockSize);
    stripDryTap.setSize (2, maxBlockSize);
    for (auto& s : strips) s.prepare (sr, maxBlockSize);
    busWork.assign (buses.size(), {});
    sendBusAcc.assign (buses.size(), {});
    for (size_t i = 0; i < buses.size(); ++i)
    {
        busWork[i].setSize (2, maxBlockSize);
        sendBusAcc[i].setSize (2, maxBlockSize);
        buses[i]->prepare (sr, maxBlockSize);
    }
    cpuSmoothed = 0.0; cpuPeak = 0.0;
}

int ConsoleEngine::addBus (const juce::String& busName)
{
    if ((int) buses.size() >= 4) return -1;
    auto b = std::make_unique<ChannelStrip>();
    b->defaultName = busName; b->name = busName;
    b->hasFrontEnd = false; b->stereo = true;
    if (sampleRate > 0 && maxBlock > 0)
    {
        b->prepare (sampleRate, maxBlock);
        busWork.push_back ({});
        busWork.back().setSize (2, maxBlock);
        sendBusAcc.push_back ({});
        sendBusAcc.back().setSize (2, maxBlock);
    }
    buses.push_back (std::move (b));
    return (int) buses.size() - 1;
}

void ConsoleEngine::removeBus (int index)
{
    if (index < 0 || index >= (int) buses.size()) return;
    buses.erase (buses.begin() + index);
    if (index < (int) busWork.size()) busWork.erase (busWork.begin() + index);
    if (index < (int) sendBusAcc.size()) sendBusAcc.erase (sendBusAcc.begin() + index);
    // Anything routed INTO the removed bus falls back cleanly, never
    // silently lost: a strip whose OUTPUT destination was this bus goes
    // back to Master (Sonny's default road); a strip SEND aimed at this
    // bus goes back to that send's classic home (A -> Cue, B -> Virtual);
    // indices above the removed bus shift down by one.
    auto fixStrip = [index] (ChannelStrip& s)
    {
        if (s.outputDest.load() == (int) StripDest::Bus)
        {
            if (s.outputBus.load() == index) { s.outputDest = (int) StripDest::Master; s.outputBus = -1; }
            else if (s.outputBus.load() > index) s.outputBus = s.outputBus.load() - 1;
        }
        else if (s.outputBus.load() == index) s.outputBus = -1;   // legacy field hygiene
        else if (s.outputBus.load() > index) s.outputBus = s.outputBus.load() - 1;
        for (bool isA : { true, false })
        {
            auto& dest = isA ? s.sendADest : s.sendBDest;
            auto& bus  = isA ? s.sendABus  : s.sendBBus;
            if (dest.load() != (int) SendDest::Bus) continue;
            if (bus.load() == index) dest = isA ? (int) SendDest::Cue : (int) SendDest::Virtual;
            else if (bus.load() > index) bus = bus.load() - 1;
        }
    };
    for (auto& s : strips) fixStrip (s);
    for (auto& b : buses) fixStrip (*b);
}

void ConsoleEngine::clearClipMemory()
{
    for (auto& s : strips) s.clearClip();
    for (auto& b : buses) b->clearClip();
    masterClipFlag = false;
    masterOverCount = 0;
    wasMasterClipped = false;
}

void ConsoleEngine::sumStrip (juce::AudioBuffer<double>& dest, const ChannelStrip& s, double gain)
{
    const int n = currentN;
    for (int c = 0; c < 2; ++c)
    {
        auto* d = dest.getWritePointer (c);
        const auto* src = s.postFader.getReadPointer (c);
        for (int i = 0; i < n; ++i) d[i] += src[i] * gain;
    }
}

namespace
{
void addTapScaled (juce::AudioBuffer<double>& dest, const juce::AudioBuffer<double>& tap,
                   double gain, int n)
{
    for (int c = 0; c < 2; ++c)
    {
        auto* d = dest.getWritePointer (c);
        const auto* src = tap.getReadPointer (c);
        for (int k = 0; k < n; ++k) d[k] += src[k] * gain;
    }
}
} // namespace

void ConsoleEngine::routeSend (const ChannelStrip& s, bool isA, bool allowBusDest)
{
    const double lvl = isA ? s.sendA.load() : s.sendB.load();
    if (lvl <= 0.0) return;
    // SEND A is pre-mute by design (Duke §4: the cue feed must not vanish
    // when a strip is muted). SEND B keeps its shipped post-mute behaviour.
    if (! isA && s.mute.load()) return;

    const int dest   = isA ? s.sendADest.load() : s.sendBDest.load();
    const int busIdx = isA ? s.sendABus.load()  : s.sendBBus.load();
    const auto& tap  = isA ? s.preFaderSend : s.postFader;

    if (dest == (int) SendDest::Bus && allowBusDest
        && busIdx >= 0 && busIdx < (int) sendBusAcc.size())
        addTapScaled (sendBusAcc[(size_t) busIdx], tap, lvl, currentN);
    else if (dest == (int) SendDest::Virtual)
        addTapScaled (fxReturn, tap, lvl, currentN);
    else if (dest == (int) SendDest::Cue)
        addTapScaled (cueSumD, tap, lvl, currentN);
    else // Bus chosen but not routable here: fall back to the classic home
        addTapScaled (isA ? cueSumD : fxReturn, tap, lvl, currentN);
}

void ConsoleEngine::routeStripOutput (const ChannelStrip& s, bool isCueStrip)
{
    if (s.disabled.load() || s.mute.load()) return;   // main output is post-mute
    const auto dest = (StripDest) s.outputDest.load();
    if (! isLegalOutputDest (dest, isCueStrip, false)) return;  // cue -> CueMix can never happen
    // Virtual12: fxLateD is the accumulator that processBlock adds onto
    // printOut — and printOut IS the Virtual 1/2 pair — so a strip routed
    // to Virtual12 lands on that pair directly, post-fader/post-pan. It
    // rides the same late path as every Virtual-bound send, so the master
    // fader scales the whole pair together, exactly as it already did for
    // Virtual sends; what the choice bypasses is the master SUM (the strip
    // is not also in the mix — it goes to the pair instead of through it).
    if (dest == StripDest::Virtual12)
        addTapScaled (fxLateD, s.postFader, 1.0, currentN);
    else if (dest == StripDest::Virtual34)
        addTapScaled (virt34D, s.postFader, 1.0, currentN);
    else if (dest == StripDest::CueMix)
        addTapScaled (cueSumD, s.postFader, 1.0, currentN);
    // Master / Bus: handled by the sum loops in processBlock.
}

void ConsoleEngine::processBlock (const juce::AudioBuffer<float>& input,
                                  juce::AudioBuffer<float>& monitorOut,
                                  juce::AudioBuffer<float>& printOut,
                                  juce::AudioBuffer<float>& cueOut)
{
    const auto t0 = juce::Time::getHighResolutionTicks();
    juce::ScopedNoDenormals noDenormals;
    const int n = juce::jmin (input.getNumSamples(), maxBlock);
    if (n <= 0) return;
    currentN = n;

    // float in -> double path
    inputD.clear();
    const int inCh = juce::jmin (input.getNumChannels(), 8);
    for (int c = 0; c < inCh; ++c)
    {
        auto* d = inputD.getWritePointer (c);
        const auto* s = input.getReadPointer (c);
        double pk = 0.0;
        for (int i = 0; i < n; ++i) { d[i] = (double) s[i]; pk = juce::jmax (pk, std::abs (d[i])); }
        lastInputPeak[(size_t) c].store (pk);
    }
    // --- strips: process, then route BOTH sends to their chosen
    //     destinations (Dec 9: sends show and choose where they go).
    //     SEND A tap is pre-fader / pre-mute / solo-independent (Duke §4);
    //     SEND B tap is post-fader, post-mute, as shipped.
    cueSumD.clear();
    fxReturn.clear();
    fxLateD.clear();
    masterFeedD.clear();
    virt34D.clear();
    printWetTap.clear();
    printDryTap.clear();
    const double masterGain = dbToGain (masterFaderDb.load());
    for (int i = 0; i < numStrips; ++i)
    {
        if (i == idxCue) continue;
        auto& s = strips[(size_t) i];
        if (s.disabled.load())
        {
            // Channel X: the strip is cut off completely — no processing
            // (its inserts never run, saving CPU), no sends, no output
            // routing, no print tap, and its meters read silence.
            s.work.clear(); s.postFader.clear(); s.preFaderSend.clear();
            s.lastPeakL = 0.0; s.lastPeakR = 0.0;
            continue;
        }
        s.process (inputD, stripDryTap, n);
        if (i == printStripIndex)
        {
            // Mono print strip (e.g. CH1 VOCAL): ChannelStrip writes only
            // channel 0 of the dry tap for a mono strip, so channel 1 there
            // is silence. Mirror channel 0 to both print-tap channels so the
            // DRY safety file carries the mono dry signal on L+R, matching
            // the WET file's stereo-carried treatment (Duke Stage C §3).
            // Stereo strips are unchanged, bit-for-bit: channel 1 is copied
            // from channel 1 exactly as before.
            const int dryCh1 = s.stereo.load()
                                   ? juce::jmin (1, stripDryTap.getNumChannels() - 1)
                                   : 0;
            printDryTap.copyFrom (0, 0, stripDryTap, 0, 0, n);
            printDryTap.copyFrom (1, 0, stripDryTap, dryCh1, 0, n);
        }

        routeSend (s, true,  true);
        routeSend (s, false, true);
        routeStripOutput (s, false);
    }

    // --- solo state (precomputed here, per block, no allocation).
    //     A disabled strip's solo flag does not count: disabled wins over
    //     solo, and soloing other strips never revives a disabled strip.
    bool anySolo = false;
    for (int i = 0; i < numStrips; ++i)
        if (i != idxCue && ! strips[(size_t) i].disabled.load() && strips[(size_t) i].solo.load()) anySolo = true;
    const auto mode = soloMode.load();

    auto monitorAudible = [&] (int i, const ChannelStrip& s) -> bool
    {
        if (s.disabled.load()) return false;
        if (s.mute.load() && mode == SoloMode::SoloInPlace) return false;
        if (! anySolo) return ! s.mute.load();
        if (s.soloSafe.load()) return true;
        if (mode == SoloMode::SoloInPlace) return s.solo.load();
        return s.solo.load(); // AFL/PFL: only soloed (+ solo-safe) strips heard
    };

    // --- added buses: sum assigned strips + any sends routed to this bus,
    //     run bus strip processing, then route the bus's own sends.
    for (size_t bi = 0; bi < buses.size(); ++bi)
    {
        auto& acc = busWork[bi];
        acc.clear();
        for (int i = 0; i < numStrips; ++i)
        {
            if (i == idxCue) continue;
            auto& s = strips[(size_t) i];
            if (s.outputDest.load() == (int) StripDest::Bus
                && s.outputBus.load() == (int) bi && ! s.mute.load() && ! s.disabled.load())
                sumStrip (acc, s, 1.0);
        }
        if (bi < sendBusAcc.size())
        {
            for (int c = 0; c < 2; ++c)
            {
                auto* d = acc.getWritePointer (c);
                const auto* src = sendBusAcc[bi].getReadPointer (c);
                for (int k = 0; k < n; ++k) d[k] += src[k];
            }
            sendBusAcc[bi].clear();
        }
        // Run the bus strip's inserts/fader over the summed signal: feed acc
        // through the strip by processing a shim whose input is acc itself.
        auto& b = *buses[bi];
        if (b.disabled.load())
        {
            // An X-off bus (only reachable via a state file — the UI's X
            // removes a bus) swallows what is routed into it, silently.
            b.work.clear(); b.postFader.clear(); b.preFaderSend.clear();
            b.lastPeakL = 0.0; b.lastPeakR = 0.0;
            continue;
        }
        juce::AudioBuffer<double> shim (acc.getArrayOfWritePointers(), 2, n);
        b.inputChannelA = 0; b.inputChannelB = 1; b.stereo = true;
        // NOTE: process() reads from shim then writes b.work — shim aliases acc,
        // and process copies input into work first, so this is safe.
        b.process (shim, stripDryTap, n);
        routeSend (b, true,  false);
        routeSend (b, false, false);
        routeStripOutput (b, false);   // bus onward: Master is summed below; Virtual/Cue land here; Bus dest is impossible for a bus
    }

    // --- MIX sum (the print bus before the master fader): full chain,
    //     every strip (PRINT-ONLY strips included), no mono/dim.
    busD.clear();
    for (int i = 0; i < numStrips; ++i)
    {
        if (i == idxCue) continue;
        auto& s = strips[(size_t) i];
        if (s.mute.load() || s.disabled.load()) continue;
        if (s.outputDest.load() == (int) StripDest::Master)
            sumStrip (busD, s, 1.0);
    }
    for (auto& b : buses)
        if (! b->mute.load() && ! b->disabled.load()
            && b->outputDest.load() == (int) StripDest::Master)
            sumStrip (busD, *b, 1.0);
    // FX return at unity into the mix (the Virtual destination's return path)
    for (int c = 0; c < 2; ++c)
    {
        auto* d = busD.getWritePointer (c);
        const auto* src = fxReturn.getReadPointer (c);
        for (int k = 0; k < n; ++k) d[k] += src[k];
    }

    // --- MASTER sends: A taps the mix pre-master-fader, B post-fader.
    //     To Cue: added into the cue sum before the cue strip runs.
    //     To Virtual: added straight onto the DAW-bound pair at print-out
    //     time (masterFeedD). Bus is not offered (feedback cycle).
    {
        const double aLvl = masterSendA.load(), bLvl = masterSendB.load();
        if (aLvl > 0.0)
        {
            if (masterSendADest.load() == (int) SendDest::Cue)
                addTapScaled (cueSumD, busD, aLvl, n);
            else
                addTapScaled (masterFeedD, busD, aLvl, n);
        }
        if (bLvl > 0.0)
        {
            if (masterSendBDest.load() == (int) SendDest::Cue)
                addTapScaled (cueSumD, busD, bLvl * masterGain, n);
            else
                addTapScaled (masterFeedD, busD, bLvl * masterGain, n);
        }
    }

    // --- CH6 CUE strip processes the final cue sum (strips' cue sends,
    //     bus cue sends and master cue sends all land in cueSumD).
    {
        auto& cue = strips[(size_t) idxCue];
        if (cue.disabled.load())
        {
            // Channel X on the cue strip: the whole cue output is cut.
            cue.work.clear(); cue.postFader.clear(); cue.preFaderSend.clear();
            cue.lastPeakL = 0.0; cue.lastPeakR = 0.0;
            cueOutD.clear();
        }
        else
        {
        juce::AudioBuffer<double> shim (cueSumD.getArrayOfWritePointers(), 2, n);
        cue.inputChannelA = 0; cue.inputChannelB = 1;
        cue.process (shim, stripDryTap, n);
        // FIX (Dec 9 full control test): the cue strip's MUTE used to be a
        // no-op — cueOut was copied regardless. Mute now silences the cue
        // output; the cue fader already applied inside process().
        cueOutD.clear();
        if (! cue.mute.load())
        {
            cueOutD.copyFrom (0, 0, cue.postFader, 0, 0, n);
            cueOutD.copyFrom (1, 0, cue.postFader, 1, 0, n);
        }
        // The cue strip's own sends: Cue destination is guarded OFF (the
        // cue strip's input IS the cue sum — feeding it back would loop).
        // Virtual lands in fxLateD, added to the print pair below; Bus
        // lands in sendBusAcc and is consumed by the buses next block
        // (one block of delay on that one path, inaudible for a send).
        for (bool isA : { true, false })
        {
            const double lvl = isA ? cue.sendA.load() : cue.sendB.load();
            if (lvl <= 0.0) continue;
            if (! isA && cue.mute.load()) continue;
            const int dest   = isA ? cue.sendADest.load() : cue.sendBDest.load();
            const int busIdx = isA ? cue.sendABus.load()  : cue.sendBBus.load();
            const auto& tap  = isA ? cue.preFaderSend : cue.postFader;
            if (dest == (int) SendDest::Bus && busIdx >= 0 && busIdx < (int) sendBusAcc.size())
                addTapScaled (sendBusAcc[(size_t) busIdx], tap, lvl, n);
            else if (dest != (int) SendDest::Cue)
                addTapScaled (fxLateD, tap, lvl, n);
        }
        } // else (cue strip enabled)
    }

    // print tap for the print strip = its own post-fader signal (WET)
    // Checked for the same mono asymmetry as the dry tap (Duke Stage C §3):
    // none exists here — ChannelStrip builds postFader for a mono strip by
    // splitting the mono source through the constant-power pan law, so both
    // channels already carry the signal (identical at centre pan; a hard
    // pan's silent side is intentional pan placement, not the dry-tap bug).
    // No change: copying both postFader channels as-is preserves that.
    {
        auto& ps = strips[(size_t) printStripIndex];
        if (! ps.disabled.load())   // X-off print strip: both taps stay silent (cleared above)
        {
            printWetTap.copyFrom (0, 0, ps.postFader, 0, 0, n);
            printWetTap.copyFrom (1, 0, ps.postFader, 1, 0, n);
        }
    }

    // Master clip memory: count rising edges into clip on the print bus.
    {
        double pk = 0.0;
        for (int c = 0; c < 2; ++c)
        {
            const auto* d = busD.getReadPointer (c);
            for (int k = 0; k < n; ++k) pk = juce::jmax (pk, std::abs (d[k] * masterGain));
        }
        const bool clipped = pk >= 1.0;
        if (clipped && ! wasMasterClipped) masterOverCount = masterOverCount.load() + 1;
        if (clipped) masterClipFlag = true;
        wasMasterClipped = clipped;
    }

    // printOut = (mix + cue strip's Virtual sends) * masterGain
    //            + master sends destined for the Virtual pair
    for (int c = 0; c < juce::jmin (2, printOut.getNumChannels()); ++c)
    {
        auto* d = printOut.getWritePointer (c);
        const auto* s = busD.getReadPointer (c);
        const auto* late = fxLateD.getReadPointer (c);
        const auto* feed = masterFeedD.getReadPointer (c);
        for (int k = 0; k < n; ++k) d[k] = (float) ((s[k] + late[k]) * masterGain + feed[k]);
    }

    // Master meter peaks (Stage B additive: per-channel peak of the print
    // bus after the master fader, read by the face's master meters).
    {
        double pl = 0.0, pr = 0.0;
        if (printOut.getNumChannels() > 0)
        {
            const auto* d = printOut.getReadPointer (0);
            for (int k = 0; k < n; ++k) pl = juce::jmax (pl, (double) std::abs (d[k]));
        }
        if (printOut.getNumChannels() > 1)
        {
            const auto* d = printOut.getReadPointer (1);
            for (int k = 0; k < n; ++k) pr = juce::jmax (pr, (double) std::abs (d[k]));
        }
        masterPeakL = pl; masterPeakR = pr;
    }

    // --- MONITOR bus: like print, but PRINT-ONLY strips excluded, solo
    //     logic applied, then master MONO / DIM checks (monitor path only).
    monitorD.clear();
    for (int i = 0; i < numStrips; ++i)
    {
        if (i == idxCue) continue;
        auto& s = strips[(size_t) i];
        if (s.outputDest.load() == (int) StripDest::Bus) continue; // arrives via its bus below
        if (s.outputDest.load() != (int) StripDest::Master) continue; // routed away from the master: not in the monitor mix
        if (isPrintOnly (i)) continue;
        if (! monitorAudible (i, s)) continue;
        if (mode == SoloMode::PFL && anySolo && s.solo.load())
        {
            // PFL: hear the soloed strip pre-fader
            for (int c = 0; c < 2; ++c)
            {
                auto* d = monitorD.getWritePointer (c);
                const auto* src = s.preFaderSend.getReadPointer (c);
                for (int k = 0; k < n; ++k) d[k] += src[k];
            }
        }
        else
            sumStrip (monitorD, s, 1.0);
    }
    for (size_t bi = 0; bi < buses.size(); ++bi)
    {
        auto& b = *buses[bi];
        bool anyMemberSolo = false;
        for (int i = 0; i < numStrips; ++i)
            if (strips[(size_t) i].outputDest.load() == (int) StripDest::Bus
                && strips[(size_t) i].outputBus.load() == (int) bi
                && ! strips[(size_t) i].disabled.load() && strips[(size_t) i].solo.load()) anyMemberSolo = true;
        if (! b.mute.load() && ! b.disabled.load()
            && b.outputDest.load() == (int) StripDest::Master
            && (! anySolo || anyMemberSolo || b.solo.load()))
            sumStrip (monitorD, b, 1.0);
    }

    const double dimGain = monitorDim.load() ? dbToGain (-20.0) : 1.0;
    const bool mono = monitorMono.load();
    for (int k = 0; k < n; ++k)
    {
        double l = monitorD.getReadPointer (0)[k] * masterGain * dimGain;
        double r = monitorD.getReadPointer (1)[k] * masterGain * dimGain;
        if (mono) { const double m = (l + r) * 0.5; l = m; r = m; }
        if (monitorOut.getNumChannels() > 0) monitorOut.getWritePointer (0)[k] = (float) l;
        if (monitorOut.getNumChannels() > 1) monitorOut.getWritePointer (1)[k] = (float) r;
    }
    for (int c = 0; c < juce::jmin (2, cueOut.getNumChannels()); ++c)
    {
        auto* d = cueOut.getWritePointer (c);
        const auto* s = cueOutD.getReadPointer (c);
        for (int k = 0; k < n; ++k) d[k] = (float) s[k];
    }

    // --- print engine taps (lock-free push only, inside PrintEngine)
    if (printEngine != nullptr && printEngine->isPrinting())
        printEngine->pushBlock (printWetTap, printDryTap, n);

    // --- CPU: buffer-time fraction, smoothed (EMA) + peak-held with decay
    const double elapsed = juce::Time::highResolutionTicksToSeconds (
                               juce::Time::getHighResolutionTicks() - t0);
    const double budget = (double) n / sampleRate;
    if (budget > 0.0)
    {
        const double frac = juce::jlimit (0.0, 4.0, elapsed / budget);
        cpuSmoothed = cpuSmoothed.load() * 0.9 + frac * 0.1;
        cpuPeak = juce::jmax (frac, cpuPeak.load() * 0.999);
    }
}
