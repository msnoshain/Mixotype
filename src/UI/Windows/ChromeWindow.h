#pragma once
#include <JuceHeader.h>

// Custom-styled window (see UI_DESIGN.md §5.13 / §10 difference record #18):
// a DocumentWindow without a native title bar - a slim title bar (26px) with the
// "Mixotype" brand wordmark in bold accent colour on the left and the close button
// on the far right; dragging the title bar moves the window.
//
// Implemented entirely with JUCE cross-platform mechanisms (dragging via the
// ComponentDragger used in ResizableWindow::mouseDown/mouseDrag; button layout via
// DocumentWindow + LookAndFeel), with no dependency on platform APIs.
// Styling is concentrated in MixotypeLookAndFeel::drawDocumentWindowTitleBar /
// createDocumentWindowButton (spec §9.2); this class only handles window behaviour.
class ChromeWindow : public juce::DocumentWindow
{
public:
    // title:     window title (displayed after the brand wordmark, secondary colour)
    // resizable: whether the window can be resized (including the bottom-right resize handle)
    // onClose:   called when the close button is clicked; if null, the window is hidden instead.
    //            Note: the callback is deferred via callAsync, so the caller can safely
    //            destroy this window inside it (the plugin window host does exactly this).
    ChromeWindow(const juce::String& title, bool resizable,
                 std::function<void()> onClose = nullptr);
    ~ChromeWindow() override;

    // Title bar height (slim, on a par with the 28px menu bar)
    static constexpr int titleBarHeight = 26;

    void closeButtonPressed() override;

    // 1px border around the window (--border-default): without a native title bar
    // the window has no system frame, so this self-drawn border - echoing the 1px
    // divider under the title bar - sets the window apart from the desktop background.
    void paint(juce::Graphics&) override;

    // The base class disables title bar buttons based on the window's active state;
    // a plugin host editor is a native child window, so JUCE cannot detect it when
    // it gains keyboard focus (hasKeyboardFocus only knows JUCE components) and the
    // window is wrongly treated as inactive - the close button gets disabled and
    // hover/click stops working. Buttons in the custom chrome do not depend on the
    // active state and stay enabled at all times.
    void activeWindowStatusChanged() override;

private:
    std::function<void()> onCloseCallback;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChromeWindow)
};
