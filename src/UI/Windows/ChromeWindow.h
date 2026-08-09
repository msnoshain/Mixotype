#pragma once
#include <JuceHeader.h>

// Custom-styled window (see UiDesign.md §5.13):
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

    // Routes title-bar hit-testing: DocumentWindow reports the title bar as
    // caption, which makes Windows drag the window in its own nested modal loop
    // (WM_NCHITTEST -> HTCAPTION). That loop keeps dispatching the app's 30 Hz
    // panel sync timers, so every tick stalls the drag (windows stutter whenever
    // a project is open). Treating the title bar as client area instead routes
    // the drag through JUCE (ResizableWindow's ComponentDragger) in the message
    // loop, where the panels can skip their per-tick sync while it runs.
    juce::Component::WindowControlKind findControlAtPoint(juce::Point<float> point) const override;

    // Set while a window's title bar is being dragged (mouse down on the window
    // component); the 30 Hz panel timers poll this and skip their sync work so
    // the drag stays smooth. A SafePointer so a window destroyed mid-drag (e.g.
    // a plugin window closed while its title bar is held) clears the flag
    // instead of leaving the panels paused forever.
    static bool isAnyWindowBeingDragged() noexcept { return windowBeingDragged != nullptr; }

    // Marks the drag in progress — used by ChromeWindow's own title-bar drags
    // and by FloatingPanel (its title-bar drag runs through the same JUCE
    // message loop and benefits from the same 30 Hz pause).
    static void setWindowBeingDragged(juce::Component* componentBeingDragged)
    {
        windowBeingDragged = componentBeingDragged;
    }

    // Title-bar drag coordination: the drag runs through JUCE (see
    // findControlAtPoint), so the mouse-down/up on the window component marks
    // the drag in progress for the 30 Hz panel timers (isAnyWindowBeingDragged).
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    static juce::Component::SafePointer<juce::Component> windowBeingDragged;

    std::function<void()> onCloseCallback;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChromeWindow)
};
