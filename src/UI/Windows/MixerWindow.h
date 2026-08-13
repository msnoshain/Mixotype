#pragma once
#include <JuceHeader.h>
#include <functional>
#include "ChromeWindowBase.h"
#include "../UiHelpers.h"

class MixerPanel;
class MainContent;

// A real window hosting the mixer panel (UiDesign.md §5.13c). Clicking the
// undock button on the docked mixer's header (MixerPanel) pops the panel out
// of the bottom bar into this window. The dock button (down-left arrow)
// returns the panel to the docked bottom bar; the close button hides the
// mixer panel entirely instead (same as the transport-bar mixer toggle — the
// mixer returns to the docked bottom bar via that toggle).
//
// Chrome: the same unbranded bar as PluginWindow (§5.13b) — the bold
// accent-coloured "Mixotype" wordmark + "Mixer" title (drawn by
// MixotypeLookAndFeel::drawDocumentWindowTitleBar; no setIcon call, so no
// product icon), 24px bar. The right side carries, right-to-left: the close
// button, the maximise/restore button (ChromeMaxButton), and the dock button
// (down-left arrow, left of the standard buttons — a custom child positioned
// in resized(), JUCE 9's title-bar slot mechanism holds only the three
// standard buttons).
//
// Window behaviour matches PluginWindow: always on top of other windows
// (setAlwaysOnTop), never in the taskbar / Alt+Tab (the peer is created
// without the windowAppearsOnTaskbar style flag), and keys that no control
// inside the window accepts are forwarded to the main window's content
// (MainContent), so the global shortcuts keep working while the floating
// mixer has focus.
class MixerWindow : public ChromeWindowBase, public TextRefreshable
{
public:
    // mixerPanel: the docked mixer panel. It is reparented into this window's
    //              content while floating (setContentNonOwned — the panel is
    //              not owned; it returns to its host's layout on close).
    // mainContent: the main window's content — key presses no control in this
    //              window accepted are forwarded to its global shortcut handler.
    // onDock:      called when the dock button (down-left arrow) is clicked;
    //              the caller re-docks the panel to the bottom bar.
    // onHide:      called when the window is closed (close button); the
    //              caller hides the mixer panel.
    // Both callbacks are deferred via callAsync so the caller can safely
    // destroy this window inside them.
    MixerWindow(MixerPanel& mixerPanel, MainContent& mainContent,
                std::function<void()> onDock, std::function<void()> onHide);
    ~MixerWindow() override;

    // Title bar height (narrower than ChromeWindow's 26px — no icon to make
    // room for, same as PluginWindow)
    static constexpr int titleBarHeight = 24;

    void closeButtonPressed() override;
    // Forwards unaccepted key presses to the main window (see the class comment).
    bool keyPressed(const juce::KeyPress&) override;
    // Positions the custom dock button left of the standard buttons (which the
    // look-and-feel positions in DocumentWindow::resized()).
    void resized() override;

    // TextRefreshable: re-applies the window title (drawn from getName() by
    // the look-and-feel) and the dock button tooltip.
    void refreshTexts() override;

private:
    // Tool window: never on the taskbar / Alt+Tab (see the class comment).
    int getDesktopWindowStyleFlags() const override;

    // Down-left-arrow button: re-docks the mixer to the bottom bar.
    class DockButton : public juce::Button
    {
    public:
        DockButton();
        void paintButton(juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;
    };

    // Runs a close/dock callback on the next message-loop iteration (see the
    // constructor comment for why).
    void runCallbackDeferred(const std::function<void()>& callback);

    MixerPanel& mixerPanel;
    MainContent& mainContent;
    std::function<void()> onDockCallback;
    std::function<void()> onHideCallback;
    DockButton dockButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerWindow)
};
