#pragma once
#include <JuceHeader.h>
#include <functional>
#include "ChromeWindowBase.h"
#include "../MainContent.h"
#include "../UiHelpers.h"

// A real window hosting a plugin's editor UI (UiDesign.md §5.13b). The editor
// is an OS child window, so the previous FloatingPanel (a Component with a
// hand-managed child OS surface) was replaced by this DocumentWindow subclass:
// the platform window behaviour (moving, resizing, z-order, focus) comes from
// the window class itself instead of being re-implemented around a Component.
//
// Chrome: the same branded bar as ChromeWindow minus the product icon — the
// bold accent-coloured "Mixotype" wordmark on the left (drawn by
// MixotypeLookAndFeel::drawDocumentWindowTitleBar; no setIcon call, so no icon
// appears) followed by the window title, and on the right, right-to-left: the
// close button and the pin button (a custom child positioned in resized(),
// JUCE 9's title-bar slot mechanism holds only the three standard buttons),
// on a 24px bar (narrower than ChromeWindow's 26px). The title reads
// "Insert - <plugin name>".
//
// A tool window: always on top of other windows (setAlwaysOnTop), never in the
// taskbar / Alt+Tab (the peer is created without the windowAppearsOnTaskbar
// style flag — WS_EX_TOOLWINDOW on Windows, _NET_WM_STATE_SKIP_TASKBAR on X11).
//
// Singleton rule: at most one unpinned editor at a time. Opening an editor for
// another plugin closes the previously open unpinned windows; a pinned window
// (pin button active) stays open so several editors can be compared side by
// side. The host (MixerPanel) enforces this via isPinned() before opening.
//
// Keyboard: keys that no control inside the window accepts are forwarded to
// the main window's content (MainContent), so the global shortcuts
// (Space, Ctrl+S/O/N/Z/Y, Home/End) keep working while the editor has focus —
// the way a DAW's detached plugin windows behave: the focused window is asked
// first, the host gets what it does not want.
class PluginWindow : public ChromeWindowBase, public TextRefreshable
{
public:
    // processor:   the plugin whose editor is hosted (one editor per processor)
    // mainContent: the main window's content — key presses no control in this
    //              window accepted are forwarded to its global shortcut handler
    // onClose:     called when the close button is clicked; if null, the window
    //              is hidden instead. Deferred via callAsync so the caller can
    //              safely destroy this window inside it.
    PluginWindow(juce::AudioProcessor& processor, MainContent& mainContent,
                 std::function<void()> onClose = nullptr);
    ~PluginWindow() override;

    // Title bar height (narrower than ChromeWindow's 26px — no icon to make
    // room for, just the brand wordmark and the title)
    static constexpr int titleBarHeight = 24;

    void closeButtonPressed() override;
    // Forwards unaccepted key presses to the main window (see the class comment).
    bool keyPressed(const juce::KeyPress&) override;
    // Positions the custom pin button left of the close button (which the
    // look-and-feel positions in DocumentWindow::resized()).
    void resized() override;

    // Whether the pin button is active: the window stays open when an editor
    // for another plugin is opened (the singleton rule — see the class comment).
    bool isPinned() const noexcept { return pinButton.getToggleState(); }

    // TextRefreshable: re-applies the window title (drawn from getName() by
    // the look-and-feel) and the pin button tooltip.
    void refreshTexts() override;

private:
    // Tool window: never on the taskbar / Alt+Tab (see the class comment).
    int getDesktopWindowStyleFlags() const override;

    // Pin button (UiDesign.md §5.13b): a toggling button left of the close
    // button; active windows are exempt from the singleton rule.
    class PinButton : public juce::Button
    {
    public:
        PinButton();
        void paintButton(juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;
    };

    juce::AudioProcessor& processor;
    MainContent& mainContent;
    std::function<void()> onCloseCallback;
    PinButton pinButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginWindow)
};
