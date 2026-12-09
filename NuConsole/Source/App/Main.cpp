#include <JuceHeader.h>
#include "MainComponent.h"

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
            setContentOwned (new MainComponent(), true);
            centreWithSize (getWidth(), getHeight());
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
