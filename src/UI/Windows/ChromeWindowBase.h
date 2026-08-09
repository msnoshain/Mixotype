#pragma once
#include <JuceHeader.h>

// Shared behaviour of the custom-chrome windows (UiDesign.md §5.13): a
// DocumentWindow without a native title bar, implemented entirely with JUCE
// cross-platform mechanisms and no dependency on platform APIs. Subclasses add
// their own title-bar chrome and content:
//   - ChromeWindow:  the branded bar (product icon + "Mixotype" wordmark).
//   - PluginWindow:  an unbranded bar (plugin name only), plus taskbar and
//                    keyboard behaviour (UiDesign.md §5.13b).
//
// This base class provides the window behaviours both need:
//   - a 1px border around the window (--border-default): without a native
//     title bar the window has no system frame, so this self-drawn border -
//     echoing the 1px divider under the title bar - sets the window apart
//     from the desktop background;
//   - title-bar dragging routed through JUCE (the ComponentDragger inside
//     ResizableWindow) instead of Windows' own caption drag, and the 30 Hz
//     panel timers pause while any window is being dragged (see below);
//   - title-bar buttons that stay enabled regardless of the window's active
//     state: a plugin host editor is a native child window, so JUCE cannot
//     detect it when it gains keyboard focus and wrongly treats the window
//     as inactive - the close button would get disabled and hover/click
//     would stop working.
class ChromeWindowBase : public juce::DocumentWindow
{
public:
    ChromeWindowBase(const juce::String& title, juce::Colour backgroundColour,
                     int requiredButtons);
    ~ChromeWindowBase() override;

    void paint(juce::Graphics&) override;

    // The base class disables title bar buttons based on the window's active
    // state; a plugin host editor is a native child window, so JUCE cannot
    // detect it when it gains keyboard focus (hasKeyboardFocus only knows
    // JUCE components) and the window is wrongly treated as inactive - the
    // close button gets disabled and hover/click stops working. Buttons in
    // the custom chrome do not depend on the active state and stay enabled
    // at all times.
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

    // Marks the drag in progress — set by the window's own title-bar drags
    // (mouseDown/mouseUp below); the 30 Hz panels check
    // isAnyWindowBeingDragged and pause their sync while it is set.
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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChromeWindowBase)
};
