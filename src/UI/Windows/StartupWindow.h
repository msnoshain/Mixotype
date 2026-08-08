#pragma once
#include <JuceHeader.h>

// Startup splash: a small window with a console-style text area. The startup
// sequence logs each initialisation step into it (audio devices, plugin scan,
// engine), so the user sees what the app is doing before the main window
// appears. Closes automatically when startup completes; closing it manually
// aborts startup (the app quits).
class StartupWindow : public juce::DocumentWindow
{
public:
    StartupWindow();
    ~StartupWindow() override;

    // Appends one line to the console and scrolls it into view.
    void log(const juce::String& line);

    // Fired when the user closes the window (aborts startup).
    std::function<void()> onAborted;

    void closeButtonPressed() override;

private:
    // Read-only multi-line editor used as the console display. Member so the
    // window owns it; styled dark with monospace-ish text.
    juce::TextEditor console;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StartupWindow)
};
