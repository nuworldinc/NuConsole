#include <JuceHeader.h>
#include "MainComponent.h"

//==============================================================================
// Window sizing (fix, Dec 9 2026 — Sonny's report: the console opened
// "way too huge, overpowering" his Windows screen).
//
// Root cause: MainComponent is designed at a fixed 1920 x 1080 and the old
// MainWindow simply centred a window at exactly that size. On any display
// whose usable work area is smaller than 1920 x 1080 (a 1080p screen loses
// height to the Windows taskbar and the window's own title bar/borders; a
// smaller laptop panel loses far more) the window overflowed the screen on
// every side. There was no clamping to the display and no scaling.
//
// Fix: the window now opens at the largest 16:9 size that fits inside 92%
// of the primary display's work area (taskbar excluded, in JUCE's logical
// coordinates, which already account for Windows display scaling), centred
// on that work area. The board itself keeps its approved 1920 x 1080 design
// size untouched and is scaled proportionally to the window by
// ScaledContentComponent, so the v5 face is never cropped or reflowed —
// it simply renders smaller (or larger, if the user maximises). The window
// is resizable with a 960 x 540 minimum; below the design size everything
// scales down together, text and controls included.
//==============================================================================
namespace
{
constexpr int designWidth  = 1920;
constexpr int designHeight = 1080;

// Wraps the board and scales it (aspect-locked, centred, letterboxed) to
// whatever size the window is.
class ScaledContentComponent : public juce::Component
{
public:
    ScaledContentComponent()
    {
        board = std::make_unique<MainComponent>();
        addAndMakeVisible (*board);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0a0a0b));
    }

    void resized() override
    {
        const auto bounds = getLocalBounds();
        if (bounds.isEmpty())
            return;

        const double scale = juce::jmin ((double) bounds.getWidth()  / (double) designWidth,
                                         (double) bounds.getHeight() / (double) designHeight);
        const int scaledW = (int) std::floor (designWidth  * scale);
        const int scaledH = (int) std::floor (designHeight * scale);
        const int x = (bounds.getWidth()  - scaledW) / 2;
        const int y = (bounds.getHeight() - scaledH) / 2;

        board->setTransform (juce::AffineTransform::scale ((float) scale));
        board->setBounds (x, y, designWidth, designHeight);
    }

private:
    std::unique_ptr<MainComponent> board;
};

// Largest 16:9 window size that fits inside the given work area with a
// margin, never larger than the design size.
juce::Rectangle<int> initialWindowBounds (juce::Rectangle<int> workArea)
{
    if (workArea.isEmpty())
        workArea = { 0, 0, designWidth, designHeight };

    const int targetW = juce::jmin (designWidth,  (int) (workArea.getWidth()  * 0.92));
    const int targetH = juce::jmin (designHeight, (int) (workArea.getHeight() * 0.92));
    const double scale = juce::jmin ((double) targetW / (double) designWidth,
                                     (double) targetH / (double) designHeight);
    const int w = juce::jmax (320, (int) std::floor (designWidth  * scale));
    const int h = juce::jmax (180, (int) std::floor (designHeight * scale));
    return { workArea.getCentreX() - w / 2, workArea.getCentreY() - h / 2, w, h };
}
} // namespace

class NuConsoleApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "NuConsole"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String&) override
    {
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
    }
    void shutdown() override { mainWindow.reset(); }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const juce::String&) override {}

    struct MainWindow : public juce::DocumentWindow
    {
        explicit MainWindow (const juce::String& name)
            : DocumentWindow (name, juce::Colour (0xff111111), DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new ScaledContentComponent(), true);
            setResizable (true, true);
            setResizeLimits (960, 540, 8192, 8192);

            juce::Rectangle<int> workArea;
            if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
                workArea = display->userArea;

            setBounds (initialWindowBounds (workArea));
            setVisible (true);
        }
        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (NuConsoleApplication)
