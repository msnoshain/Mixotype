#pragma once
#include <JuceHeader.h>
#include <functional>

// A window-like floating panel for hosting plugin editors (UiDesign.md §5.13b).
//
// The panel is a JUCE component with its OWN OS surface — on Windows it is
// created as a child window (WS_CHILD) of the main window via
// Component::addToDesktop(styleFlags, nativeWindowToAttachTo). Being an OS
// child window is what makes it behave like a DAW detached panel:
//   - always on top of the main window's content (child windows render above
//     the parent surface; the panel's whole window — chrome and editor alike —
//     moves as one unit, so nothing can partially cover its title bar),
//   - never in the taskbar / Alt+Tab (child windows have no taskbar entry),
//   - opening or clicking it never deactivates the main window (a child
//     window cannot be activated; the main window keeps focus),
//   - non-modal: the main UI stays fully operable while it is open,
//   - dragging is an atomic OS move of the whole window incl. native plugin
//     UI children — no repaint lag or trailing artifacts (a JUCE-painted
//     child component would repaint its surface and the editor's native HWND
//     separately, which drags apart while moving).
//
// Chrome: a slim title bar (24px — no product icon or brand wordmark, just
// the panel title), close button on the right and an optional maximise button;
// dragging the title bar moves the panel, dragging the edges resizes it.
// Maximise expands the panel to fill the host window (dragging the title bar
// of a maximised panel restores it first, Windows-style).
class FloatingPanel : public juce::Component,
                      private juce::ComponentListener
{
public:
    // host:      the main-window content component the panel floats over
    //            (used for centring, clamping and maximise bounds)
    // title:     panel title (drawn in the title bar, secondary colour)
    // onClose:   called when the close button is clicked; if null, the panel is hidden instead.
    //            Note: the callback is deferred via callAsync, so the caller can safely
    //            destroy this panel inside it (the plugin window host does exactly this).
    FloatingPanel(juce::Component& host, const juce::String& title,
                  std::function<void()> onClose = nullptr);
    ~FloatingPanel() override;

    // Title bar height (narrow; see the class comment)
    static constexpr int titleBarHeight = 24;

    // Content management, mirroring DocumentWindow::setContentOwned: the content
    // fills the panel below the title bar; with fitToContent=true the panel wraps
    // the content instead and follows its size changes (many VST3 plugins only
    // announce their UI size asynchronously after creation — PluginWindow relies
    // on this to match the plugin UI).
    void setContentOwned(juce::Component* content, bool fitToContent = false);
    juce::Component* getContentComponent() const noexcept { return contentComponent.get(); }

    // Whether the maximise button is shown (and the title bar double-click
    // toggles maximise). Default: maximisable. The close button is always shown.
    void setMaximizable(bool maximizable);

    // Creates the panel's OS surface as a child of the host window (see the
    // class comment) and shows it centred over the host. Called once by the
    // host after the content is in place.
    void showPanel();

    void paint(juce::Graphics&) override;
    void resized() override;
    void childBoundsChanged(juce::Component* child) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    // ComponentListener: keep the panel inside the host as it moves/resizes.
    void componentMovedOrResized(juce::Component&, bool wasMoved, bool wasResized) override;

    // Content area = panel minus the 1px frame border minus the title bar.
    juce::Rectangle<int> getContentArea() const;
    // Clamps a bounds rect (host-local coordinates, see showPanel) so the
    // panel stays fully inside the host window.
    juce::Rectangle<int> clampedToHost(juce::Rectangle<int> bounds) const;
    void closeButtonPressed();
    void toggleMaximized();
    void setMaximized(bool maximized);

    juce::Component& host;
    juce::String panelTitle;
    std::function<void()> onCloseCallback;

    std::unique_ptr<juce::Component> contentComponent;
    bool fitToContent = false;

    bool maximizable = true;
    bool maximized = false;
    juce::Rectangle<int> restoreBounds;

    // Title-bar drag state (manual drag, see mouseDown): the panel slides
    // from its position at mouse-down following the cursor deltas.
    bool dragging = false;
    juce::Point<int> dragStartPos;    // host-local coordinates at mouse-down
    juce::Point<int> mouseDownScreenPos;

    // Edge resizer + minimum-size constrainer (hit-test only traps the 4px
    // border zone, so it can sit on top of the content without stealing clicks).
    std::unique_ptr<juce::ComponentBoundsConstrainer> constrainer;
    std::unique_ptr<juce::ResizableBorderComponent> borderResizer;
    std::unique_ptr<juce::Button> closeButton;
    std::unique_ptr<juce::Button> maximiseButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FloatingPanel)
};
