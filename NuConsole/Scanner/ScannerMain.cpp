//==============================================================================
// NuConsoleScanner — out-of-process plug-in scanner helper.
//
// Usage: NuConsoleScanner <plugin-file> <result-file>
//
// It tries to instantiate ONE plug-in file and writes a plain result file:
//   OK / name / maker / version / category / isInstrument(0|1)
// If the plug-in crashes or hangs, this helper dies with it — the console
// blacklists the file with a plain-language reason and never hangs.
// Exit code 0 = result file written with OK; anything else = failure.
//==============================================================================
#include <JuceHeader.h>

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 3) return 2;

    const juce::String filePath (argv[1]);
    const juce::File resultFile (argv[2]);

    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, filePath);
    if (types.isEmpty()) return 3;

    auto* desc = types.getFirst();
    juce::String error;
    auto instance = format.createInstanceFromDescription (*desc, 48000.0, 512, error);
    if (instance == nullptr) return 4;

    juce::String out = "OK\n" + desc->name + "\n" + desc->manufacturerName + "\n"
                     + desc->version + "\n" + desc->category + "\n"
                     + (desc->isInstrument ? "1" : "0") + "\n";
    // Stage B protocol extension: the full plug-in description as XML, so
    // the console can recreate the exact type (a hand-rebuilt description
    // loses the format's class IDs and the plug-in then refuses to load).
    if (auto xml = desc->createXml())
        out += xml->toString (juce::XmlElement::TextFormat().singleLine()) + "\n";
    instance.reset();
    return resultFile.replaceWithText (out) ? 0 : 5;
}
