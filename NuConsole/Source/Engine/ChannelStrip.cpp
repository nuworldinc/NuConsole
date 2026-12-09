#include "ChannelStrip.h"

void ChannelStrip::updateHpfCoeffs()
{
    // RBJ high-pass, f = 80 Hz, Q = 1/sqrt(2)
    const double f = 80.0, q = 0.7071067811865476;
    const double w = 2.0 * juce::MathConstants<double>::pi * f / sampleRate;
    const double alpha = std::sin (w) / (2.0 * q);
    const double cw = std::cos (w);
    const double a0 = 1.0 + alpha;
    for (auto& b : hpf)
    {
        b.b0 =  ((1.0 + cw) * 0.5) / a0;
        b.b1 = (-(1.0 + cw))       / a0;
        b.b2 =  ((1.0 + cw) * 0.5) / a0;
        b.a1 = (-2.0 * cw)         / a0;
        b.a2 = (1.0 - alpha)       / a0;
    }
    hpfCoeffsDirty = false;
}

void ChannelStrip::setSampleRate (double sr)
{
    sampleRate = sr;
    hpfCoeffsDirty = true;
    for (auto& b : hpf) b.reset();
}

void ChannelStrip::prepare (double sr, int maxBlockSize)
{
    setSampleRate (sr);
    work.setSize (2, maxBlockSize);
    postFader.setSize (2, maxBlockSize);
    preFaderSend.setSize (2, maxBlockSize);
    for (auto& s : inserts)
        if (s.processor != nullptr)
            s.processor->prepare (sr, maxBlockSize);
}

void ChannelStrip::process (const juce::AudioBuffer<double>& engineInput,
                            juce::AudioBuffer<double>& dryTapOut, int numSamples)
{
    const int n = juce::jmin (numSamples, engineInput.getNumSamples());
    const bool isStereo = stereo.load();
    const int chA = juce::jlimit (0, engineInput.getNumChannels() - 1, inputChannelA.load());
    const int chBraw = inputChannelB.load();
    const int chB = (isStereo && chBraw >= 0)
                        ? juce::jlimit (0, engineInput.getNumChannels() - 1, chBraw) : chA;

    work.clear();
    auto* wL = work.getWritePointer (0);
    auto* wR = work.getWritePointer (1);
    const auto* inA = engineInput.getReadPointer (chA);
    const auto* inB = engineInput.getReadPointer (chB);
    for (int i = 0; i < n; ++i) { wL[i] = inA[i]; wR[i] = inB[i]; }

    // --- front end: TRIM -> PHASE -> 80 Hz HPF (input strips only)
    if (hasFrontEnd.load())
    {
        const double trim = dbToGain (trimDb.load());
        const double pol  = phaseInvert.load() ? -1.0 : 1.0;
        const double g = trim * pol;
        if (g != 1.0)
            for (int i = 0; i < n; ++i) { wL[i] *= g; wR[i] *= g; }

        if (hpfEnabled.load())
        {
            if (hpfCoeffsDirty) updateHpfCoeffs();
            for (int i = 0; i < n; ++i) { wL[i] = hpf[0].process (wL[i]); wR[i] = hpf[1].process (wR[i]); }
        }
    }

    // --- dry tap: pre-insert, post front-end (the print safety copy source)
    dryTapOut.clear();
    const int dryCh = isStereo ? 2 : 1;
    for (int c = 0; c < dryCh && c < dryTapOut.getNumChannels(); ++c)
        dryTapOut.copyFrom (c, 0, work, c, 0, n);

    // --- inserts
    for (auto& slot : inserts)
        if (slot.isActive())
            slot.processor->processBlock (work);

    // Denormal flush per strip (Engine Standard): anything under 1e-18 is zero.
    for (int i = 0; i < n; ++i)
    {
        if (std::abs (wL[i]) < 1e-18) wL[i] = 0.0;
        if (std::abs (wR[i]) < 1e-18) wR[i] = 0.0;
    }

    // SEND A source: post-insert, pre-fader.
    preFaderSend.copyFrom (0, 0, work, 0, 0, n);
    preFaderSend.copyFrom (1, 0, work, 1, 0, n);

    // --- fader / pan (mono: constant-power position; stereo: balance)
    const double fg = getFaderGain();
    const double p  = juce::jlimit (-1.0, 1.0, pan.load());
    double gL, gR;
    if (! isStereo)
    {
        const double ang = (p + 1.0) * juce::MathConstants<double>::pi * 0.25;
        gL = std::cos (ang); gR = std::sin (ang);
        if (std::abs (gL) < 1e-12) gL = 0.0;   // hard pan must be truly one-sided
        if (std::abs (gR) < 1e-12) gR = 0.0;
        // mono source is identical on both work channels; use L as the source
        auto* dL = postFader.getWritePointer (0);
        auto* dR = postFader.getWritePointer (1);
        for (int i = 0; i < n; ++i) { dL[i] = wL[i] * fg * gL; dR[i] = wL[i] * fg * gR; }
    }
    else
    {
        gL = p <= 0.0 ? 1.0 : 1.0 - p;
        gR = p >= 0.0 ? 1.0 : 1.0 + p;
        auto* dL = postFader.getWritePointer (0);
        auto* dR = postFader.getWritePointer (1);
        for (int i = 0; i < n; ++i) { dL[i] = wL[i] * fg * gL; dR[i] = wR[i] * fg * gR; }
    }

    // Peaks + clip memory (post-fader)
    double pkL = 0.0, pkR = 0.0;
    for (int i = 0; i < n; ++i)
    {
        pkL = juce::jmax (pkL, std::abs (postFader.getReadPointer (0)[i]));
        pkR = juce::jmax (pkR, std::abs (postFader.getReadPointer (1)[i]));
    }
    lastPeakL.store (pkL); lastPeakR.store (pkR);
    if (pkL >= 1.0 || pkR >= 1.0)
        clipFlag.store (true);
}
