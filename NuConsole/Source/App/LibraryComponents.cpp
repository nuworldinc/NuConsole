#include "LibraryComponents.h"
#include "AudioDeviceLogic.h"

using namespace ncstyle;

// The library's three columns, split the same way in paint() and resized().
static std::array<juce::Rectangle<int>, 3> splitLibraryCols (juce::Rectangle<int> area)
{
    auto col1 = area.removeFromLeft ((area.getWidth() - 24) * 28 / 100);
    area.removeFromLeft (12);
    auto col2 = area.removeFromLeft ((area.getWidth() - 12) * 55 / 100);
    area.removeFromLeft (12);
    return { col1, col2, area };
}

static void styleRowButton (juce::TextButton& b, bool goldFill = false)
{
    b.setColour (juce::TextButton::buttonColourId, goldFill ? gold() : juce::Colour (0xff1d1d21));
    b.setColour (juce::TextButton::buttonOnColourId, goldFill ? goldLight() : juce::Colour (0xff2c2c31));
    b.setColour (juce::TextButton::textColourOffId, goldFill ? juce::Colour (0xff2a1e05) : creamText());
    b.setColour (juce::TextButton::textColourOnId, goldFill ? juce::Colour (0xff2a1e05) : creamText());
}

//==============================================================================
// LibraryComponent
//==============================================================================
LibraryComponent::LibraryComponent (ConsoleServices& services,
                                    std::function<void()> onBack, std::function<void()> onSaveTpl)
    : svc (services), backToMixer (std::move (onBack)), saveTemplateRequested (std::move (onSaveTpl))
{
    styleRowButton (backBtn);
    backBtn.onClick = [this] { if (backToMixer) backToMixer(); };
    addAndMakeVisible (backBtn);

    titleLabel.setText ("PLUGIN LIBRARY", juce::dontSendNotification);
    titleLabel.setFont (boldFont (40.0f));
    titleLabel.setColour (juce::Label::textColourId, goldText());
    addAndMakeVisible (titleLabel);
    subTitleLabel.setText ("BROWSE & INSERT PLUGINS", juce::dontSendNotification);
    subTitleLabel.setFont (boldFont (13.0f));
    subTitleLabel.setColour (juce::Label::textColourId, dimText());
    addAndMakeVisible (subTitleLabel);

    loadingIntoLabel.setFont (boldFont (13.0f));
    loadingIntoLabel.setColour (juce::Label::textColourId, creamText());
    loadingIntoLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff1d1d21));
    loadingIntoLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (loadingIntoLabel);

    wordmarkLabel.setText ("NUCONSOLE", juce::dontSendNotification);
    wordmarkLabel.setFont (boldFont (30.0f));
    wordmarkLabel.setColour (juce::Label::textColourId, goldText());
    addAndMakeVisible (wordmarkLabel);
    bylineLabel.setText ("BY NU LEGACY", juce::dontSendNotification);
    bylineLabel.setFont (boldFont (10.0f));
    bylineLabel.setColour (juce::Label::textColourId, dimText());
    addAndMakeVisible (bylineLabel);

    for (auto* cap : { &presetCaption, &cpuCaption, &latencyCaption })
    {
        cap->setFont (boldFont (9.0f));
        cap->setColour (juce::Label::textColourId, dimText());
        cap->setJustificationType (juce::Justification::centred);
        addAndMakeVisible (*cap);
    }
    presetCaption.setText ("SESSION PRESET", juce::dontSendNotification);
    cpuCaption.setText ("CPU", juce::dontSendNotification);
    latencyCaption.setText ("ROUND-TRIP LATENCY", juce::dontSendNotification);

    auto styleChip = [] (juce::Label& chip)
    {
        chip.setFont (boldFont (15.0f));
        chip.setColour (juce::Label::textColourId, creamText());
        chip.setColour (juce::Label::backgroundColourId, lcdBg());
        chip.setJustificationType (juce::Justification::centred);
    };
    styleChip (presetChip);
    styleChip (cpuChip);
    styleChip (latencyChip);
    addAndMakeVisible (presetChip);
    addAndMakeVisible (cpuChip);
    addAndMakeVisible (latencyChip);

    // PRINT is the red PRINT control, as on the mixer and in the design —
    // a red filled pill with light text, not red text on black (SB-5).
    styleRowButton (printBtn);
    printBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff9e1b1b));
    printBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc22a2a));
    printBtn.setColour (juce::TextButton::textColourOffId, creamText());
    printBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    printBtn.onClick = [this] { if (svc.togglePrint) svc.togglePrint(); };
    addAndMakeVisible (printBtn);

    searchHeading.setFont (boldFont (13.0f));
    searchHeading.setColour (juce::Label::textColourId, goldText());
    addAndMakeVisible (searchHeading);

    searchBox.setTextToShowWhenEmpty ("SEARCH PLUGINS", goldText().withAlpha (0.55f));
    searchBox.setFont (boldFont (14.0f));
    searchBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff101012));
    searchBox.onTextChange = [this] { rebuildPluginRows(); };
    addAndMakeVisible (searchBox);

    typeHeading.setFont (boldFont (15.0f));
    typeHeading.setColour (juce::Label::textColourId, goldText());
    typeHeading.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (typeHeading);

    const juce::StringArray types { "ALL PLUGINS", "OUR PLUGINS", "EQ", "COMPRESSOR", "REVERB",
                                    "DELAY", "VOCAL CHAIN", "INSTRUMENTS", "OTHER" };
    for (auto t : types)
    {
        auto b = std::make_unique<juce::TextButton> (t);
        styleRowButton (*b, t == activeType);
        b->onClick = [this, t]
        {
            activeType = t;
            for (auto& tb : typeButtons) styleRowButton (*tb, tb->getButtonText() == activeType);
            rebuildPluginRows();
        };
        addAndMakeVisible (*b);
        typeButtons.push_back (std::move (b));
    }

    styleRowButton (rescanBtn, true);
    rescanBtn.onClick = [this]
    {
        if (svc.rescanPlugins) { svc.rescanPlugins(); setStatus ("Scanning your plug-in folders again..."); }
        else setStatus ("Scanning is not available in this view.");
    };
    addAndMakeVisible (rescanBtn);

    vettedNoteLabel.setText ("At launch the console loads plug-ins on its checked list.",
                             juce::dontSendNotification);
    vettedNoteLabel.setFont (plainFont (11.5f));
    vettedNoteLabel.setColour (juce::Label::textColourId, dimText());
    vettedNoteLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (vettedNoteLabel);

    emptyNoteLabel.setText (juce::String::fromUTF8 ("No plug-ins found yet \u2014 the console scans your VST3 folders when it starts. Press RESCAN PLUG-INS to look again."),
                            juce::dontSendNotification);
    emptyNoteLabel.setFont (plainFont (13.5f));
    emptyNoteLabel.setColour (juce::Label::textColourId, creamText());
    emptyNoteLabel.setJustificationType (juce::Justification::centredTop);
    emptyNoteLabel.setVisible (false);
    addAndMakeVisible (emptyNoteLabel);

    pluginsHeading.setFont (boldFont (15.0f));
    pluginsHeading.setColour (juce::Label::textColourId, goldText());
    pluginsHeading.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (pluginsHeading);
    pluginViewport.setViewedComponent (&pluginListHolder, false);
    pluginViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (pluginViewport);

    templatesHeading.setFont (boldFont (15.0f));
    templatesHeading.setColour (juce::Label::textColourId, goldText());
    templatesHeading.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (templatesHeading);

    styleRowButton (saveTemplateBtn, true);
    saveTemplateBtn.onClick = [this] { if (saveTemplateRequested) saveTemplateRequested(); };
    addAndMakeVisible (saveTemplateBtn);
    templateViewport.setViewedComponent (&templateListHolder, false);
    templateViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (templateViewport);

    styleRowButton (recallBtn);
    recallBtn.onClick = [this]
    {
        if (selectedTemplateName.isEmpty()) { setStatus ("Choose a template first, then press RECALL."); return; }
        auto file = svc.templatesDir.getChildFile (selectedTemplateName + ".xml");
        ConsoleStateData data;
        if (! ConsoleState::loadFromFile (data, file)) { setStatus ("That template could not be read."); return; }
        auto missing = svc.applyState (data);
        setStatus (missing.isEmpty()
            ? "Template recalled: " + data.stateName
            : "Template recalled: " + data.stateName + juce::String::fromUTF8 (" \u2014 missing plug-ins are marked on the board, never a crash."));
        rebuildTemplateRows();
    };
    addAndMakeVisible (recallBtn);
    styleRowButton (deleteBtn);
    deleteBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe05555));
    deleteBtn.onClick = [this]
    {
        if (selectedTemplateName.isEmpty()) { setStatus ("Choose a template first, then press DELETE."); return; }
        svc.templatesDir.getChildFile (selectedTemplateName + ".xml").deleteFile();
        setStatus ("Template deleted: " + selectedTemplateName);
        selectedTemplateName.clear();
        rebuildTemplateRows();
    };
    addAndMakeVisible (deleteBtn);

    missingNoteLabel.setText ("Missing plugin slots are marked, never crash.", juce::dontSendNotification);
    missingNoteLabel.setFont (plainFont (11.0f));
    missingNoteLabel.setColour (juce::Label::textColourId, dimText());
    missingNoteLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (missingNoteLabel);

    statusLabel.setFont (plainFont (12.5f));
    statusLabel.setColour (juce::Label::textColourId, goldText());
    addAndMakeVisible (statusLabel);

    refreshLibrary();
    startTimerHz (2);
}

LibraryComponent::~LibraryComponent() { stopTimer(); }

void LibraryComponent::setTargetStrip (int stripId)
{
    targetStripId = stripId;
    loadingIntoLabel.setText (loadingIntoText(), juce::dontSendNotification);
}

juce::String LibraryComponent::loadingIntoText() const
{
    auto* st = svc.stripForId (targetStripId);
    juce::String ch = "CH " + juce::String (targetStripId + 1);
    if (ncid::isBusId (targetStripId)) ch = "BUS " + juce::String (ncid::busIndex (targetStripId) + 1);
    return "LOADING INTO: " + ch + (st != nullptr ? juce::String::fromUTF8 (" \u00B7 ") + st->name.toUpperCase() : "");
}

void LibraryComponent::setStatus (const juce::String& msg)
{
    statusMessage = msg;
    statusLabel.setText (msg, juce::dontSendNotification);
}

juce::String LibraryComponent::categoryFor (const juce::PluginDescription& d)
{
    const auto cat = d.category.toLowerCase();
    const auto name = d.name.toLowerCase();
    if (name.contains ("numic") || name.contains ("nuvox")) return "VOCAL CHAIN";
    if (cat.contains ("eq") || name.contains ("pro-q")) return "EQ";
    if (cat.contains ("dynamics") || cat.contains ("compress")) return "COMPRESSOR";
    if (cat.contains ("reverb")) return "REVERB";
    if (cat.contains ("delay")) return "DELAY";
    if (cat.contains ("instrument") || d.isInstrument) return "INSTRUMENTS";
    return "OTHER";
}

void LibraryComponent::refreshLibrary()
{
    rebuildPluginRows();
    rebuildTemplateRows();
}

void LibraryComponent::updateHeaderChips()
{
    presetChip.setText (svc.currentStateName, juce::dontSendNotification);
    const double cpu = ncreadout::clampCpuPercent (svc.engine.getCpuLoadPercent());
    cpuChip.setText ("CPU " + juce::String ((int) std::round (cpu)) + "%", juce::dontSendNotification);
    cpuChip.setColour (juce::Label::textColourId, cpu >= 80.0 ? ledRed() : lcdGreen());
    const double ms = svc.engine.getRoundTripLatencyMs();
    const int buf = svc.engine.bufferSizeSamples.load();
    const double sr = svc.engine.getSampleRate();
    latencyChip.setText (ms > 0.0
        ? juce::String (ms, 1) + juce::String::fromUTF8 (" ms \u00B7 ") + juce::String (buf) + " @ "
              + juce::String ((int) sr / 1000) + " kHz"
        : juce::String::fromUTF8 ("\u2014"), juce::dontSendNotification);
    latencyChip.setColour (juce::Label::textColourId, ms > 12.0 ? amber() : creamText());
    const bool printing = svc.isPrinting != nullptr && svc.isPrinting();
    printBtn.setButtonText (printing ? juce::String::fromUTF8 ("PRINTING \u2014 TAP TO STOP")
                                     : juce::String::fromUTF8 ("PRINT \u00B7 WET + DRY"));
}

void LibraryComponent::rebuildPluginRows()
{
    pluginRows.clear();
    auto& known = svc.host.getKnownList();
    const auto query = searchBox.getText().trim().toLowerCase();
    int y = 0;
    const int rowW = juce::jmax (300, pluginViewport.getWidth() - 14);

    auto matches = [&] (const juce::String& name, const juce::String& maker, const juce::String& cat)
    {
        if (activeType == "OUR PLUGINS"
            && ! (maker.containsIgnoreCase ("NuWorld") || maker.containsIgnoreCase ("Nu Legacy")
                  || name.startsWithIgnoreCase ("Nu")))
            return false;
        if (activeType != "ALL PLUGINS" && activeType != "OUR PLUGINS" && cat != activeType) return false;
        if (query.isNotEmpty()
            && ! (name.toLowerCase().contains (query) || maker.toLowerCase().contains (query)
                  || cat.toLowerCase().contains (query)))
            return false;
        return true;
    };

    for (int i = 0; i < known.getNumTypes(); ++i)
    {
        auto d = known.getType (i);
        if (d == nullptr) continue;
        juce::PluginDescription desc = *d;
        if (! svc.host.isVetted (desc)) continue;   // vetted-list-only at launch
        const auto cat = categoryFor (desc);
        if (! matches (desc.name, desc.manufacturerName, cat)) continue;
        auto row = std::make_unique<PluginRow>();
        row->name = desc.name; row->maker = desc.manufacturerName;
        row->category = cat; row->version = desc.version;
        row->note = desc.descriptiveName;
        row->desc = std::make_unique<juce::PluginDescription> (desc);
        row->onClick = [this] (PluginRow* r) { loadRowIntoTarget (r); };
        row->setBounds (0, y, rowW, 64);
        pluginListHolder.addAndMakeVisible (*row);
        pluginRows.push_back (std::move (row));
        y += 70;
    }

    // Rows for plug-ins the board is currently missing (design shows this state).
    std::vector<ChannelStrip*> allStrips;
    for (int i = 0; i < ConsoleEngine::numStrips; ++i) allStrips.push_back (&svc.engine.strip (i));
    for (int b = 0; b < svc.engine.getNumBuses(); ++b) allStrips.push_back (svc.engine.bus (b));
    juce::StringArray seenMissing;
    for (auto* st : allStrips)
    {
        if (st == nullptr) continue;
        for (auto& slot : st->inserts)
        {
            if (slot.state.load() != SlotState::Missing) continue;
            if (seenMissing.contains (slot.missingName)) continue;
            seenMissing.add (slot.missingName);
            if (! matches (slot.missingName, slot.pluginMaker, "OTHER")) continue;
            auto row = std::make_unique<PluginRow>();
            row->missing = true;
            row->name = slot.missingName;
            row->maker = slot.pluginMaker; row->version = slot.pluginVersion;
            row->category = "OTHER";
            row->onClick = [this] (PluginRow*)
            {
                setStatus (juce::String::fromUTF8 ("That plug-in is not installed, so its slot loads empty \u2014 signal passes dry."));
            };
            row->setBounds (0, y, rowW, 64);
            pluginListHolder.addAndMakeVisible (*row);
            pluginRows.push_back (std::move (row));
            y += 70;
        }
    }

    pluginListHolder.setSize (rowW, juce::jmax (y, pluginViewport.getHeight()));
    pluginsHeading.setText (juce::String::fromUTF8 ("PLUGINS \u00B7 ") + juce::String ((int) pluginRows.size()) + " RESULTS",
                            juce::dontSendNotification);
    // Never a silently empty list (Finding 5): zero results say so, in words.
    emptyNoteLabel.setVisible (pluginRows.empty());
    if (pluginRows.empty()) emptyNoteLabel.toFront (false);
}

void LibraryComponent::PluginRow::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (0.5f);
    juce::Colour bg = missing ? juce::Colour (0xff241c10) : juce::Colour (0xff17171a);
    juce::ColourGradient grad (bg.brighter (0.13f), area.getX(), area.getY(),
                               bg.darker (0.25f), area.getX(), area.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (area, 5.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (area, 5.0f, 1.0f);
    drawScrew (g, area.getX() + 9.0f, area.getCentreY(), 3.2f);
    drawScrew (g, area.getRight() - 9.0f, area.getCentreY(), 3.2f);

    g.setColour (missing ? amber() : ledGreen());
    g.fillEllipse (22.0f, area.getCentreY() - 4.0f, 8.0f, 8.0f);

    auto text = getLocalBounds().withX (44).reduced (30, 5);
    if (missing)
    {
        g.setColour (amber());
        g.setFont (boldFont (15.0f));
        g.drawFittedText (juce::String::fromUTF8 ("MISSING \u2014 ") + name, text.removeFromTop (19), juce::Justification::centredLeft, 1);
        g.setColour (creamText().withAlpha (0.85f));
        g.setFont (plainFont (11.5f));
        g.drawFittedText (juce::String::fromUTF8 ("Slot loads empty \u2014 signal passes dry."), text.removeFromTop (15), juce::Justification::centredLeft, 1);
        g.setColour (dimText());
        g.drawFittedText (maker + juce::String::fromUTF8 (" \u00B7 ") + category + (version.isNotEmpty() ? juce::String::fromUTF8 (" \u00B7 v") + version : ""),
                          text, juce::Justification::centredLeft, 1);
    }
    else
    {
        g.setColour (creamText());
        g.setFont (boldFont (15.5f));
        g.drawFittedText (name + juce::String::fromUTF8 (" \u2014 ") + maker, text.removeFromTop (20), juce::Justification::centredLeft, 1);
        g.setColour (goldText());
        g.setFont (plainFont (12.0f));
        g.drawFittedText (category, text.removeFromTop (15), juce::Justification::centredLeft, 1);
        g.setColour (dimText());
        g.drawFittedText (maker + juce::String::fromUTF8 (" \u00B7 ") + category + (version.isNotEmpty() ? juce::String::fromUTF8 (" \u00B7 v") + version : "")
                          + (note.isNotEmpty() ? juce::String::fromUTF8 (" \u00B7 ") + note : ""),
                          text, juce::Justification::centredLeft, 1);
    }
}

void LibraryComponent::rebuildTemplateRows()
{
    templateRows.clear();
    int y = 0;
    const int rowW = juce::jmax (260, templateViewport.getWidth() - 14);
    auto files = svc.templatesDir.findChildFiles (juce::File::findFiles, false, "*.xml");
    files.sort();
    for (auto& file : files)
    {
        ConsoleStateData data;
        juce::String detail;
        int missing = 0;
        if (ConsoleState::loadFromFile (data, file))
        {
            int pluginCount = 0;
            auto countSlots = [&] (const StripStateData& sd)
            {
                for (auto& sl : sd.slots)
                {
                    if (sl.wantedState == SlotState::Empty || sl.pluginName.isEmpty()) continue;
                    ++pluginCount;
                    if (svc.host.findDescription (sl.pluginName, sl.pluginIdentifier) == nullptr) ++missing;
                }
            };
            for (auto& sd : data.strips) countSlots (sd);
            for (auto& sd : data.buses) countSlots (sd);
            const auto modTime = file.getLastModificationTime();
            juce::String when = modTime.formatted ("%d %b %Y");
            if (modTime.formatted ("%Y-%m-%d") == juce::Time::getCurrentTime().formatted ("%Y-%m-%d"))
                when = "Today";
            detail = juce::String (pluginCount) + (pluginCount == 1 ? " plugin" : " plugins")
                     + juce::String::fromUTF8 (" \u00B7 Last used: ") + when;
        }
        auto row = std::make_unique<TemplateRow>();
        row->name = file.getFileNameWithoutExtension();
        row->detail = detail;
        row->missingCount = missing;
        row->selected = (row->name == selectedTemplateName);
        row->onClick = [this] (TemplateRow* r)
        {
            selectedTemplateName = r->name;
            for (auto& tr : templateRows) { tr->selected = (tr.get() == r); tr->repaint(); }
        };
        row->setBounds (0, y, rowW, 58);
        templateListHolder.addAndMakeVisible (*row);
        templateRows.push_back (std::move (row));
        y += 64;
    }
    templateContentHeight = y;
    templateListHolder.setSize (rowW, juce::jmax (y, templateViewport.getHeight()));
    layoutTemplateColumn();
}

void LibraryComponent::layoutTemplateColumn()
{
    if (templateArea.isEmpty()) return;
    // SB-6 fix round: the viewport hugs the template rows and RECALL /
    // DELETE sit directly under them with the missing-plugin note, as
    // designed — not at the bottom of the column a screen-height away.
    // Runs on every rebuild too, so a recall/save re-anchors the buttons
    // to the row count that is actually on disk.
    auto area = templateArea;
    const int viewH = juce::jlimit (58, juce::jmax (58, area.getHeight() - 62),
                                    juce::jmax (58, templateContentHeight - 6));
    templateViewport.setBounds (area.removeFromTop (viewH));
    area.removeFromTop (6);
    auto recallRow = area.removeFromTop (32);
    recallBtn.setBounds (recallRow.removeFromLeft (recallRow.getWidth() / 2 - 3));
    recallRow.removeFromLeft (6);
    deleteBtn.setBounds (recallRow);
    area.removeFromTop (5);
    missingNoteLabel.setBounds (area.removeFromTop (16));
}

void LibraryComponent::TemplateRow::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (0.5f);
    juce::Colour bg = selected ? juce::Colour (0xff2c2410) : juce::Colour (0xff17171a);
    juce::ColourGradient grad (bg.brighter (0.13f), area.getX(), area.getY(),
                               bg.darker (0.25f), area.getX(), area.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (area, 5.0f);
    g.setColour (selected ? gold() : juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (area, 5.0f, 1.0f);
    drawScrew (g, area.getX() + 9.0f, area.getCentreY(), 3.2f);
    drawScrew (g, area.getRight() - 9.0f, area.getCentreY(), 3.2f);

    auto text = getLocalBounds().reduced (24, 6);
    if (missingCount > 0)
    {
        auto tag = text.removeFromRight (86).withHeight (30).translated (6, 6);
        g.setColour (amber());
        g.fillRoundedRectangle (tag.toFloat(), 4.0f);
        g.setColour (juce::Colour (0xff2a1e05));
        g.setFont (boldFont (9.5f));
        g.drawFittedText (juce::String (missingCount) + (missingCount == 1 ? " PLUGIN" : " PLUGINS") + "\nMISSING",
                          tag, juce::Justification::centred, 2);
    }
    g.setColour (creamText());
    g.setFont (boldFont (15.5f));
    g.drawFittedText (name, text.removeFromTop (22), juce::Justification::centredLeft, 1);
    g.setColour (dimText());
    g.setFont (plainFont (11.5f));
    g.drawFittedText (detail, text, juce::Justification::centredLeft, 1);
}

void LibraryComponent::loadRowIntoTarget (PluginRow* row)
{
    if (row == nullptr || row->desc == nullptr) return;
    auto* st = svc.stripForId (targetStripId);
    if (st == nullptr) { setStatus ("Pick a channel strip on the mixer first."); return; }

    // Already loaded on the target strip? Select that slot and open its editor.
    for (int i = 0; i < ChannelStrip::numInsertSlots; ++i)
    {
        auto& slot = st->inserts[(size_t) i];
        if (slot.state.load() == SlotState::Loaded
            && slot.pluginIdentifier == row->desc->fileOrIdentifier)
        {
            if (svc.requestSlotEditor) svc.requestSlotEditor (targetStripId, i);
            setStatus (row->name + juce::String::fromUTF8 (" is already on this strip \u2014 its editor is open."));
            return;
        }
    }
    int freeSlot = -1;
    for (int i = 0; i < ChannelStrip::numInsertSlots; ++i)
        if (st->inserts[(size_t) i].state.load() == SlotState::Empty) { freeSlot = i; break; }
    if (freeSlot < 0)
    {
        setStatus (juce::String::fromUTF8 ("All four insert slots on this strip are full \u2014 clear a slot on the mixer first."));
        return;
    }
    juce::String err;
    if (svc.host.loadPluginIntoStripSlot (*st, freeSlot, *row->desc, svc.sampleRate, svc.maxBlockSize, err))
    {
        setStatus (row->name + " loaded into slot " + juce::String (freeSlot + 1) + ".");
        if (svc.requestSlotEditor) svc.requestSlotEditor (targetStripId, freeSlot);
        if (svc.stateRebuilt) svc.stateRebuilt();
    }
    else
    {
        setStatus (err.isNotEmpty() ? err : "That plug-in could not be loaded.");
        if (svc.stateRebuilt) svc.stateRebuilt();
    }
}

void LibraryComponent::paint (juce::Graphics& g)
{
    // SB-5 fix round: the library is the same board as the mixer — gold
    // chassis frame, brushed header panel with the pulse line, dark brushed
    // column panels with corner screws, and the padded armrest + footer.
    drawChassis (g, getLocalBounds().toFloat());
    auto inner = getLocalBounds().reduced (7).toFloat();
    g.setColour (juce::Colour (0xff17171a));
    g.fillRoundedRectangle (inner, 8.0f);
    drawBrushedPanel (g, headerArea.reduced (8, 6).toFloat(), panelDark(), 6.0f);
    drawPulseLine (g, pulseArea.toFloat(), gold());
    for (auto col : splitLibraryCols (colsArea))
    {
        drawBrushedPanel (g, col.toFloat(), juce::Colour (0xff1b1b1f), 6.0f);
        drawCornerScrews (g, col.toFloat());
    }
    drawArmrest (g, getLocalBounds().removeFromBottom (34).reduced (7, 2).toFloat());
    g.setColour (goldText().withAlpha (0.85f));
    g.setFont (boldFont (10.5f));
    g.drawFittedText (juce::String::fromUTF8 ("NUWORLD INC \u00B7 WORKING TITLE \u2014 PENDING CLEARANCE \u00B7 INSERTS TAKE ANY PLUG-IN"),
                      getLocalBounds().removeFromBottom (34).reduced (60, 2), juce::Justification::centred, 1);
}

void LibraryComponent::resized()
{
    auto full = getLocalBounds();
    headerArea = full.removeFromTop (92);
    auto area = full.reduced (14, 0);

    // header, mirroring the mixer's: back button, wordmark + byline, pulse
    // line, captioned chips, red PRINT on the right
    auto h = headerArea.reduced (16, 0);
    backBtn.setBounds (h.removeFromLeft (190).withSizeKeepingCentre (190, 40));
    h.removeFromLeft (10);
    auto left = h.removeFromLeft (212);
    wordmarkLabel.setBounds (left.removeFromTop (36).withTrimmedTop (16));
    bylineLabel.setBounds (left.removeFromTop (16));
    pulseArea = juce::Rectangle<int> (h.getX(), headerArea.getY() + 26, 74, 30);
    h.removeFromLeft (84);
    auto chipCol = [&] (int w, juce::Label& caption, juce::Component& chip)
    {
        auto col = h.removeFromLeft (w);
        caption.setBounds (col.removeFromTop (26).withTrimmedTop (14));
        chip.setBounds (col.removeFromTop (34));
        h.removeFromLeft (10);
    };
    chipCol (196, presetCaption, presetChip);
    chipCol (104, cpuCaption, cpuChip);
    chipCol (218, latencyCaption, latencyChip);
    printBtn.setBounds (h.removeFromRight (180).withSizeKeepingCentre (170, 44));

    auto titleRow = area.removeFromTop (48);
    titleLabel.setBounds (titleRow.removeFromLeft (560));
    loadingIntoLabel.setBounds (titleRow.removeFromRight (300).withSizeKeepingCentre (300, 26));
    subTitleLabel.setBounds (area.removeFromTop (18));
    area.removeFromTop (6);
    statusLabel.setBounds (juce::Rectangle<int> (14, getHeight() - 60, getWidth() - 28, 20));

    colsArea = area.withTrimmedBottom (66);
    auto cols = splitLibraryCols (colsArea);
    auto col1 = cols[0], col2 = cols[1], col3 = cols[2];

    auto c1 = col1.reduced (12, 10);
    searchHeading.setBounds (c1.removeFromTop (18));
    c1.removeFromTop (4);
    searchBox.setBounds (c1.removeFromTop (30));
    c1.removeFromTop (8);
    typeHeading.setBounds (c1.removeFromTop (20));
    c1.removeFromTop (4);
    for (auto& b : typeButtons)
    {
        b->setBounds (c1.removeFromTop (34));
        c1.removeFromTop (5);
    }
    c1.removeFromTop (10);
    rescanBtn.setBounds (c1.removeFromTop (36));
    c1.removeFromTop (8);
    vettedNoteLabel.setBounds (c1.removeFromTop (30));

    auto c2 = col2.reduced (12, 10);
    pluginsHeading.setBounds (c2.removeFromTop (22));
    c2.removeFromTop (4);
    pluginViewport.setBounds (c2);
    emptyNoteLabel.setBounds (c2.reduced (18, 12).removeFromTop (90));
    rebuildPluginRows();

    auto c3 = col3.reduced (12, 10);
    templatesHeading.setBounds (c3.removeFromTop (22));
    c3.removeFromTop (4);
    saveTemplateBtn.setBounds (c3.removeFromTop (36));
    c3.removeFromTop (8);
    templateArea = c3;
    templateViewport.setBounds (juce::Rectangle<int> (c3.getX(), c3.getY(), c3.getWidth(), c3.getHeight()));
    rebuildTemplateRows();   // ends with layoutTemplateColumn()
    layoutTemplateColumn();
}

//==============================================================================
// SoundCheckComponent
//==============================================================================
SoundCheckComponent::SoundCheckComponent (ConsoleServices& services,
                                          std::function<juce::String()> getDeviceDesc,
                                          std::function<void (const juce::String&)> onFinished,
                                          std::function<juce::StringArray()> listInputDevices,
                                          std::function<juce::String()> currentInputDevice,
                                          std::function<void (const juce::String&)> chooseInputDevice)
    : svc (services), deviceDescription (std::move (getDeviceDesc)), finished (std::move (onFinished)),
      listInputDevicesFn (std::move (listInputDevices)),
      currentInputDeviceFn (std::move (currentInputDevice)),
      chooseInputDeviceFn (std::move (chooseInputDevice))
{
    // Step 1's chooser: a REAL ComboBox over the machine's input devices,
    // wired to the same device state as the Audio Settings page. It is
    // VISIBLE IN EVERY STATE (fix round 2026-12-09, Nia Item 5): with no
    // device list available (offline bench renders) it still renders as a
    // chooser — same styling as the Audio Settings page's device boxes,
    // chevron included — carrying the current device description as its
    // selected item, never as a plain read-only bar.
    deviceBox.setTextWhenNothingSelected ("Choose your interface");
    deviceBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff101012));
    deviceBox.setColour (juce::ComboBox::textColourId, creamText());
    deviceBox.setColour (juce::ComboBox::outlineColourId, gold().withAlpha (0.45f));
    deviceBox.setColour (juce::ComboBox::arrowColourId, goldText());
    deviceBox.onChange = [this]
    {
        if (chooseInputDeviceFn && deviceBox.getSelectedId() > 0)
            chooseInputDeviceFn (deviceBox.getText());
    };
    addAndMakeVisible (deviceBox);
    refreshDeviceBox();
    styleRowButton (saveBtn, true);
    saveBtn.onClick = [this]
    {
        auto data = svc.captureState ("My First Template");
        svc.templatesDir.createDirectory();
        ConsoleState::saveToFile (data, svc.templatesDir.getChildFile ("My First Template.xml"));
        if (finished) finished ("My First Template");
    };
    addAndMakeVisible (saveBtn);
    styleRowButton (skipBtn);
    skipBtn.onClick = [this] { if (finished) finished ({}); };
    addAndMakeVisible (skipBtn);
    startTimerHz (15);
}

SoundCheckComponent::~SoundCheckComponent() { stopTimer(); }

void SoundCheckComponent::refreshDeviceBox()
{
    // Step 1's chooser, kept in sync with the real device list + selection
    // — and PRESENT in every state. When the machine reports no devices
    // (the offline bench render), the box falls back to a single selected
    // item: the current device description, or the honest no-device line.
    // The chooser chrome (border, highlight, chevron) is drawn by the
    // ComboBox itself, so the fallback reads as a chooser at a glance and
    // clicking it opens the same device menu the control always opens;
    // the moment a real device list exists it takes over the same box.
    juce::StringArray names;
    if (listInputDevicesFn) names = listInputDevicesFn();
    if (names.isEmpty())
    {
        juce::String fallback = deviceDescription != nullptr ? deviceDescription() : juce::String();
        if (fallback.isEmpty()) fallback = "No audio device found yet";
        juce::StringArray fallbackItems; fallbackItems.add (fallback);
        if (deviceBoxItems != fallbackItems)
        {
            deviceBoxItems = fallbackItems;
            deviceBox.clear (juce::dontSendNotification);
            deviceBox.addItem (fallback, 1);
        }
        if (deviceBox.getSelectedId() != 1)
            deviceBox.setSelectedId (1, juce::dontSendNotification);
        deviceBox.setVisible (true);
        return;
    }
    if (names != deviceBoxItems)
    {
        deviceBoxItems = names;
        deviceBox.clear (juce::dontSendNotification);
        for (int i = 0; i < names.size(); ++i) deviceBox.addItem (names[i], i + 1);
    }
    deviceBox.setVisible (true);
    if (currentInputDeviceFn)
    {
        const int idx = names.indexOf (currentInputDeviceFn());
        if (idx >= 0 && deviceBox.getSelectedId() != idx + 1)
            deviceBox.setSelectedId (idx + 1, juce::dontSendNotification);
    }
}

void SoundCheckComponent::timerCallback()
{
    // A sound check measures the mic at the input, before the insert chain.
    const float peak = (float) svc.engine.getLastInputPeak (0);
    displayPeak = juce::jmax (peak, displayPeak * 0.88f);
    peakSeen = juce::jmax (peakSeen, peak);
    deviceText = deviceDescription != nullptr ? deviceDescription() : juce::String();
    deviceOk = deviceText.isNotEmpty();
    refreshDeviceBox();
    micOk = peakSeen > 0.002f;                    // any real signal on input 1
    levelOk = peakSeen > 0.25f && peakSeen < 1.0f; // a healthy loud note, not clipping
    const double ms = svc.engine.getRoundTripLatencyMs();
    const int buf = svc.engine.bufferSizeSamples.load();
    const double sr = svc.engine.getSampleRate();
    latencyText = (ms > 0.0 ? juce::String (ms, 1) + juce::String::fromUTF8 (" ms \u00B7 ") + juce::String (buf) + " @ "
                              + juce::String (sr / 1000.0, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".")
                              + juce::String::fromUTF8 (" kHz \u2014 ") + (ms <= 12.0 ? "GOOD FOR TRACKING" : juce::String::fromUTF8 ("HIGH \u2014 TRY A SMALLER BUFFER"))
                          : juce::String::fromUTF8 ("No audio device yet \u2014 connect your interface, then run Sound Check again."));
    repaint();
}

void SoundCheckComponent::drawStep (juce::Graphics& g, int x, int y, int width, int number,
                                    const juce::String& title, bool done)
{
    auto row = juce::Rectangle<int> (x, y, width, 24);
    // check disc
    g.setColour (done ? juce::Colour (0xff2fbf4f) : juce::Colour (0xff3a3a40));
    g.fillEllipse ((float) row.getX(), (float) y, 24.0f, 24.0f);
    if (done)
    {
        g.setColour (juce::Colours::white);
        juce::Path tick;
        tick.startNewSubPath ((float) row.getX() + 6.0f, (float) y + 12.5f);
        tick.lineTo ((float) row.getX() + 10.5f, (float) y + 17.0f);
        tick.lineTo ((float) row.getX() + 18.5f, (float) y + 6.5f);
        g.strokePath (tick, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (creamText());
    g.setFont (boldFont (16.0f));
    g.drawFittedText (juce::String (number) + "  " + title,
                      row.withX (row.getX() + 36), juce::Justification::centredLeft, 1);
}

void SoundCheckComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    auto panel = getLocalBounds().withSizeKeepingCentre (juce::jmin (640, getWidth() - 40),
                                                         juce::jmin (600, getHeight() - 40)).toFloat();
    drawBrushedPanel (g, panel, panelMid().darker (0.1f), 8.0f);
    g.setColour (gold().withAlpha (0.7f));
    g.drawRoundedRectangle (panel.reduced (0.5f), 8.0f, 1.5f);
    drawCornerScrews (g, panel, 14.0f);

    const int px = (int) panel.getX();
    g.setColour (goldText());
    g.setFont (boldFont (30.0f));
    g.drawFittedText ("SOUND CHECK", juce::Rectangle<int> (px, (int) panel.getY() + 18, (int) panel.getWidth(), 38),
                      juce::Justification::centred, 1);
    g.setColour (dimText());
    g.setFont (plainFont (13.0f));
    g.drawFittedText (juce::String::fromUTF8 ("First-run setup \u2014 please complete these steps"),
                      juce::Rectangle<int> (px, (int) panel.getY() + 56, (int) panel.getWidth(), 18),
                      juce::Justification::centred, 1);

    const int left = px + 56;
    const int width = (int) panel.getWidth() - 112;
    int y = (int) panel.getY() + 92;
    auto valueBox = [&] (int boxY, const juce::String& text)
    {
        auto box = juce::Rectangle<float> ((float) left + 36.0f, (float) boxY, (float) width - 36.0f, 30.0f);
        g.setColour (juce::Colour (0xff101012));
        g.fillRoundedRectangle (box, 5.0f);
        g.setColour (gold().withAlpha (0.45f));
        g.drawRoundedRectangle (box, 5.0f, 1.0f);
        g.setColour (creamText());
        g.setFont (plainFont (13.5f));
        g.drawFittedText (text, box.toNearestInt().reduced (10, 0), juce::Justification::centredLeft, 1);
    };

    drawStep (g, left, y, width, 1, "CHOOSE YOUR INTERFACE", deviceOk);
    // Step 1's bar is ALWAYS the real device chooser (deviceBox, positioned
    // by resized() over exactly this slot) — in the fallback state too, so
    // nothing read-only is drawn here.
    y += 82;
    drawStep (g, left, y, width, 2, "PLUG IN YOUR MIC", micOk);
    valueBox (y + 30, juce::String::fromUTF8 ("CH 1 \u00B7 MIC \u00B7 IN 1"));
    y += 82;
    drawStep (g, left, y, width, 3, "SET YOUR LEVEL", levelOk);
    // level bar
    levelBarArea = juce::Rectangle<int> (left + 36, y + 32, width - 36, 16);
    g.setColour (juce::Colour (0xff101012));
    g.fillRoundedRectangle (levelBarArea.toFloat(), 4.0f);
    {
        const float db = displayPeak <= 0.000001f ? -60.0f : (float) gainToDb (displayPeak);
        const float frac = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);
        auto fill = levelBarArea.toFloat().withWidth (levelBarArea.getWidth() * frac);
        juce::ColourGradient grad (ledGreen(), fill.getX(), fill.getY(),
                                   ledYellow(), fill.getRight(), fill.getY(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (fill, 4.0f);
        if (displayPeak >= 1.0f)
        {
            g.setColour (ledRed());
            g.fillRoundedRectangle (levelBarArea.toFloat().removeFromRight (10.0f), 4.0f);
        }
    }
    g.setColour (dimText());
    g.setFont (plainFont (11.5f));
    g.drawFittedText (juce::String::fromUTF8 ("Sing your loudest note \u2014 aim for the green"),
                      juce::Rectangle<int> (left + 36, y + 52, width - 36, 14), juce::Justification::centredLeft, 1);
    y += 92;
    drawStep (g, left, y, width, 4, "LATENCY CHECK", deviceOk && svc.engine.getRoundTripLatencyMs() > 0.0);
    valueBox (y + 30, latencyText);
}

void SoundCheckComponent::resized()
{
    auto panel = getLocalBounds().withSizeKeepingCentre (juce::jmin (640, getWidth() - 40),
                                                         juce::jmin (600, getHeight() - 40));
    // Step 1's chooser box, at exactly the box paint() draws for step 1:
    // panel top + 92 (first step row) + 30 (its value box), inset like it.
    deviceBox.setBounds (juce::Rectangle<int> (panel.getX() + 56 + 36, panel.getY() + 92 + 30,
                                               panel.getWidth() - 112 - 36, 30));
    auto buttons = panel.removeFromBottom (64).reduced (56, 10);
    saveBtn.setBounds (buttons.removeFromLeft (buttons.getWidth() - 130));
    buttons.removeFromLeft (8);
    skipBtn.setBounds (buttons);
}

//==============================================================================
// AudioSettingsComponent (Dec 9 pass, Finding 2)
//==============================================================================
AudioSettingsComponent::AudioSettingsComponent (
    std::function<juce::StringArray (bool)> listDevices,
    std::function<juce::String (bool)> currentDevice,
    std::function<int()> currentBuffer,
    std::function<double()> currentSampleRate,
    std::function<bool (const juce::String&, const juce::String&, int)> applySetup,
    std::function<void()> onClose)
    : listDevicesFn (std::move (listDevices)), currentDeviceFn (std::move (currentDevice)),
      currentBufferFn (std::move (currentBuffer)), currentSampleRateFn (std::move (currentSampleRate)),
      applyFn (std::move (applySetup)), closedFn (std::move (onClose))
{
    titleLabel.setFont (boldFont (30.0f));
    titleLabel.setColour (juce::Label::textColourId, goldText());
    titleLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleLabel);
    for (auto* cap : { &inputCaption, &outputCaption, &bufferCaption, &rateCaption })
    {
        cap->setFont (boldFont (13.0f));
        cap->setColour (juce::Label::textColourId, goldText());
        addAndMakeVisible (*cap);
    }
    for (auto* box : { &inputBox, &outputBox, &bufferBox })
    {
        box->setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff101012));
        box->setColour (juce::ComboBox::textColourId, creamText());
        addAndMakeVisible (*box);
    }
    inputBox.setTextWhenNothingSelected ("No input device found");
    outputBox.setTextWhenNothingSelected ("No output device found");
    int count = 0; const int* sizes = AudioDeviceLogic::bufferSizeChoices (count);
    for (int i = 0; i < count; ++i) bufferBox.addItem (juce::String (sizes[i]), sizes[i]);
    bufferBox.setTextWhenNothingSelected ("—");
    auto onAnyChange = [this] { applyCurrentChoices(); };
    inputBox.onChange = onAnyChange;
    outputBox.onChange = onAnyChange;
    bufferBox.onChange = onAnyChange;

    rateLabel.setFont (boldFont (15.0f));
    rateLabel.setColour (juce::Label::textColourId, creamText());
    addAndMakeVisible (rateLabel);

    autoNoteLabel.setText (juce::String::fromUTF8 ("When an external interface is connected, the console switches to it automatically \u2014 it will never sit on the laptop's built-in sound while an interface is plugged in. Your choices here override that until the device list changes."),
                           juce::dontSendNotification);
    autoNoteLabel.setFont (plainFont (12.5f));
    autoNoteLabel.setColour (juce::Label::textColourId, creamText().withAlpha (0.9f));
    autoNoteLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (autoNoteLabel);

    restartNoteLabel.setText (juce::String::fromUTF8 ("Changes apply live, with no restart. If a driver refuses a live switch, restart the console after choosing and your choice will be kept."),
                              juce::dontSendNotification);
    restartNoteLabel.setFont (plainFont (12.5f));
    restartNoteLabel.setColour (juce::Label::textColourId, dimText());
    restartNoteLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (restartNoteLabel);

    statusLabel.setFont (plainFont (12.5f));
    statusLabel.setColour (juce::Label::textColourId, goldText());
    addAndMakeVisible (statusLabel);

    styleRowButton (closeBtn, true);
    closeBtn.onClick = [this] { if (closedFn) closedFn(); };
    addAndMakeVisible (closeBtn);

    refreshLists (true);
    startTimerHz (2);
}

AudioSettingsComponent::~AudioSettingsComponent() { stopTimer(); }

void AudioSettingsComponent::refreshLists (bool force)
{
    if (! listDevicesFn) return;
    auto ins = listDevicesFn (true);
    auto outs = listDevicesFn (false);
    auto syncBox = [] (juce::ComboBox& box, const juce::StringArray& items,
                       juce::StringArray& stored, const juce::String& current)
    {
        if (items == stored && ! current.isEmpty() && box.getText() == current) return;
        stored = items;
        box.clear (juce::dontSendNotification);
        for (int i = 0; i < items.size(); ++i) box.addItem (items[i], i + 1);
        const int idx = items.indexOf (current);
        if (idx >= 0) box.setSelectedId (idx + 1, juce::dontSendNotification);
    };
    if (currentDeviceFn)
    {
        syncBox (inputBox, ins, inputItems, currentDeviceFn (true));
        syncBox (outputBox, outs, outputItems, currentDeviceFn (false));
    }
    if (currentBufferFn)
    {
        const int buf = currentBufferFn();
        if (buf > 0 && bufferBox.getSelectedId() != buf)
            bufferBox.setSelectedId (buf, juce::dontSendNotification);
    }
    if (currentSampleRateFn)
    {
        const double sr = currentSampleRateFn();
        rateLabel.setText (sr > 0.0 ? juce::String (sr / 1000.0, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " kHz"
                                    : juce::String::fromUTF8 ("\u2014 no device yet"),
                           juce::dontSendNotification);
    }
    juce::ignoreUnused (force);
}

void AudioSettingsComponent::applyCurrentChoices()
{
    if (! applyFn) { statusLabel.setText ("Device switching is not available in this view.", juce::dontSendNotification); return; }
    const auto inName = inputBox.getText();
    const auto outName = outputBox.getText();
    const int buf = bufferBox.getSelectedId();
    if (inName.isEmpty() && outName.isEmpty()) return;
    const bool ok = applyFn (inName, outName, buf);
    statusLabel.setText (ok ? juce::String::fromUTF8 ("Applied live \u2014 ") + inName
                                + juce::String::fromUTF8 (" \u2192 ") + outName
                                + (buf > 0 ? juce::String::fromUTF8 (" \u00B7 ") + juce::String (buf) + " samples" : juce::String())
                            : juce::String::fromUTF8 ("That switch could not be applied \u2014 the driver refused it. Your choice is saved; restart the console to use it."),
                         juce::dontSendNotification);
    refreshLists (true);
}

void AudioSettingsComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    auto panel = getLocalBounds().withSizeKeepingCentre (juce::jmin (720, getWidth() - 40),
                                                         juce::jmin (700, getHeight() - 40)).toFloat();
    drawBrushedPanel (g, panel, panelMid().darker (0.1f), 8.0f);
    g.setColour (gold().withAlpha (0.7f));
    g.drawRoundedRectangle (panel.reduced (0.5f), 8.0f, 1.5f);
    drawCornerScrews (g, panel, 14.0f);
}

void AudioSettingsComponent::resized()
{
    auto panel = getLocalBounds().withSizeKeepingCentre (juce::jmin (720, getWidth() - 40),
                                                         juce::jmin (700, getHeight() - 40));
    auto area = panel.reduced (56, 26);
    titleLabel.setBounds (area.removeFromTop (38));
    area.removeFromTop (18);
    auto row = [&] (juce::Label& cap, juce::Component& field)
    {
        cap.setBounds (area.removeFromTop (18));
        area.removeFromTop (4);
        field.setBounds (area.removeFromTop (32));
        area.removeFromTop (16);
    };
    row (inputCaption, inputBox);
    row (outputCaption, outputBox);
    row (bufferCaption, bufferBox);
    rateCaption.setBounds (area.removeFromTop (18));
    area.removeFromTop (4);
    rateLabel.setBounds (area.removeFromTop (24));
    area.removeFromTop (14);
    autoNoteLabel.setBounds (area.removeFromTop (52));
    restartNoteLabel.setBounds (area.removeFromTop (34));
    statusLabel.setBounds (area.removeFromTop (20));
    closeBtn.setBounds (panel.removeFromBottom (64).reduced (56, 10).removeFromRight (150));
}

//==============================================================================
// TemplateSaveDialog
//==============================================================================
TemplateSaveDialog::TemplateSaveDialog (ConsoleServices& services, std::function<void()> onClosed)
    : svc (services), closed (std::move (onClosed))
{
    titleLabel.setFont (boldFont (27.0f));
    titleLabel.setColour (juce::Label::textColourId, goldText());
    titleLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleLabel);
    nameCaption.setFont (boldFont (13.0f));
    nameCaption.setColour (juce::Label::textColourId, goldText());
    addAndMakeVisible (nameCaption);
    nameEditor.setFont (plainFont (17.0f));
    nameEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff101012));
    nameEditor.setText ("Sonny Lead Vocal", false);
    addAndMakeVisible (nameEditor);
    capturedHeading.setFont (boldFont (15.0f));
    capturedHeading.setColour (juce::Label::textColourId, goldText());
    addAndMakeVisible (capturedHeading);
    capturedLines.setText (juce::String::fromUTF8 ("\u2713   Plugins in every insert + all their settings\n"
                           "\u2713   Faders, pans & track names\n"
                           "\u2713   Print + monitor setup\n"
                           "\u2713   Output routing"), juce::dontSendNotification);
    capturedLines.setFont (plainFont (15.0f));
    capturedLines.setColour (juce::Label::textColourId, creamText());
    capturedLines.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (capturedLines);
    styleRowButton (saveBtn, true);
    saveBtn.onClick = [this]
    {
        const auto name = nameEditor.getText().trim();
        if (name.isEmpty()) { errorLabel.setText ("Give the template a name first.", juce::dontSendNotification); return; }
        auto data = svc.captureState (name);
        svc.templatesDir.createDirectory();
        if (ConsoleState::saveToFile (data, svc.templatesDir.getChildFile (name + ".xml")))
        { if (closed) closed(); }
        else errorLabel.setText (juce::String::fromUTF8 ("The template could not be saved \u2014 check the disk."), juce::dontSendNotification);
    };
    addAndMakeVisible (saveBtn);
    styleRowButton (cancelBtn);
    cancelBtn.onClick = [this] { if (closed) closed(); };
    addAndMakeVisible (cancelBtn);
    errorLabel.setFont (plainFont (12.0f));
    errorLabel.setColour (juce::Label::textColourId, ledRed());
    addAndMakeVisible (errorLabel);
}

void TemplateSaveDialog::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.45f));
    auto panel = getLocalBounds().withSizeKeepingCentre (juce::jmin (620, getWidth() - 40),
                                                         juce::jmin (520, getHeight() - 40)).toFloat();
    drawBrushedPanel (g, panel, panelMid().darker (0.1f), 8.0f);
    g.setColour (gold());
    g.drawRoundedRectangle (panel.reduced (0.5f), 8.0f, 2.0f);
    drawCornerScrews (g, panel, 14.0f);
}

void TemplateSaveDialog::resized()
{
    auto panel = getLocalBounds().withSizeKeepingCentre (juce::jmin (620, getWidth() - 40),
                                                         juce::jmin (520, getHeight() - 40));
    auto area = panel.reduced (44, 26);
    titleLabel.setBounds (area.removeFromTop (36));
    area.removeFromTop (16);
    nameCaption.setBounds (area.removeFromTop (18));
    area.removeFromTop (4);
    nameEditor.setBounds (area.removeFromTop (38));
    area.removeFromTop (20);
    capturedHeading.setBounds (area.removeFromTop (20));
    area.removeFromTop (6);
    capturedLines.setBounds (area.removeFromTop (96));
    errorLabel.setBounds (area.removeFromTop (18));
    auto buttons = area.removeFromBottom (42);
    saveBtn.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2 - 6));
    buttons.removeFromLeft (12);
    cancelBtn.setBounds (buttons);
}
