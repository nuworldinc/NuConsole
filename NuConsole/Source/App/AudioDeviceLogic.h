#pragma once
#include <JuceHeader.h>

//==============================================================================
// Audio device preference logic (Dec 9 pass, Finding 2) — pure functions,
// no device access, so the bench can test them with fake device lists.
//
// Sonny's rule: if an external interface is connected, it is the main
// source — automatically. The console must never sit on a laptop's
// built-in sound while an interface is plugged in. A saved/manual choice
// is respected as the override: an external saved choice wins over other
// externals, and any saved choice wins when no external device is present.
//==============================================================================
namespace AudioDeviceLogic
{
    // Heuristic: does this device name look like the machine's built-in
    // sound (as opposed to an external interface)? Matches the names the
    // common OS stacks report for onboard devices.
    inline bool isBuiltInDevice (const juce::String& name)
    {
        const auto n = name.toLowerCase();
        if (n.isEmpty()) return true;
        static const char* patterns[] = {
            "built-in", "builtin", "built in", "realtek", "internal",
            "microsoft sound mapper", "primary sound", "default",
            "macbook", "imac", "speakers (high definition audio",
            "high definition audio device", "conexant", "cirrus logic"
        };
        for (auto* p : patterns)
            if (n.contains (p)) return true;
        return false;
    }

    // Pick the device the console should use from a list of names.
    // savedChoice: the user's saved/manual choice (may be empty).
    //   1. a saved EXTERNAL choice that is still present wins (override);
    //   2. otherwise the first external (non-built-in) device wins —
    //      this is what overrides a stale saved laptop device;
    //   3. otherwise the saved choice, if present;
    //   4. otherwise the first device in the list.
    // Returns {} for an empty list.
    inline juce::String pickPreferredDevice (const juce::StringArray& devices,
                                             const juce::String& savedChoice)
    {
        if (devices.isEmpty()) return {};
        if (savedChoice.isNotEmpty() && devices.contains (savedChoice)
            && ! isBuiltInDevice (savedChoice))
            return savedChoice;
        for (auto& d : devices)
            if (! isBuiltInDevice (d)) return d;
        if (savedChoice.isNotEmpty() && devices.contains (savedChoice))
            return savedChoice;
        return devices[0];
    }

    // The buffer sizes the settings page offers.
    inline const int* bufferSizeChoices (int& count)
    {
        static const int choices[] = { 32, 64, 128, 256, 480, 512, 1024 };
        count = 7;
        return choices;
    }
}
