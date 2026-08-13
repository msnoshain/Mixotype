#pragma once
#include <JuceHeader.h>
#include "ChromeWindowBase.h"

// Modal progress window (UiDesign.md §5.13d): a ChromeWindowBase with the same
// slim unbranded title bar as PluginWindow (24px — "Mixotype" wordmark + the
// window name, no product icon) but NO close button: the running operation
// owns the window's lifetime, so the user cannot dismiss it early. The content
// shows one line of status text above a progress bar.
//
// Fire-and-forget singleton (message thread only): show() opens the modal
// window, update() moves the text/bar, dismiss() closes it (the window deletes
// itself on close, like MessageDialog). At most one progress window is open at
// a time — a show() with a different title replaces the current one. While
// modal, the other windows cannot be interacted with (JUCE modal state), so
// the dialog doubles as the "operation in progress" guard.
//
// The progress bar is a plain juce::ProgressBar drawn by
// MixotypeLookAndFeel::drawProgressBar (UiDesign.md §9.2).
//
// Cancellation (export window only): show(..., cancellable) adds a Cancel
// button below the bar. Clicking it latches cancelRequested (a cheap atomic,
// polled by the worker thread that runs the operation), disables the button
// and switches the status line to "Cancelling..." — the operation aborts and
// its controller dismisses the window once it has cleaned up.
class ProgressDialog : public ChromeWindowBase
{
public:
    // Opens a modal progress window (or replaces the open one when its title
    // differs). text is the initial status line. With cancellable, the window
    // shows a Cancel button (the export window; the plugin-load window stays
    // non-cancellable).
    static void show(const juce::String& title, const juce::String& text, bool cancellable = false);
    // Updates the status line and the bar (0..1, clamped) of the open window;
    // no-op when no window is open or it carries a different title — each
    // controller only touches the window it opened (the plugin-load controller
    // runs every 250 ms and must never write into an export window).
    static void update(const juce::String& title, const juce::String& text, double progress);
    // Closes the progress window if one is open; with a title, only when it
    // carries that title (a controller can dismiss its own window without
    // stealing another controller's). No-op otherwise.
    static void dismiss(const juce::String& title = {});
    // True once the Cancel button was clicked on the current window (cleared
    // when the window is replaced or dismissed). Polled from the worker thread
    // running the operation — lock-free, must stay cheap.
    static bool isCancelRequested();

    // Title bar height (same as PluginWindow — no icon, just brand + name)
    static constexpr int titleBarHeight = 24;

private:
    ProgressDialog(const juce::String& title, const juce::String& text, bool cancellable);
    ~ProgressDialog() override;

    static void requestCancel(); // latches the flag (Cancel button, message thread)

    class Content : public juce::Component
    {
    public:
        explicit Content(bool cancellable);
        void setStatusText(const juce::String& text);
        void setProgress(double value);
        void paint(juce::Graphics&) override;
        void resized() override;

    private:
        // progressBar monitors this value on its own 30 ms timer.
        double progressValue = 0.0;
        juce::Label statusLabel;
        juce::ProgressBar progressBar; // declared after progressValue: binds to it
        juce::TextButton cancelButton{"Cancel"}; // export window only

        static constexpr int statusLabelHeight = 24;
        static constexpr int progressBarHeight = 8;
        static constexpr int cancelButtonHeight = 24;
        static constexpr int cancelButtonWidth = 72;
    };

    // The one open dialog; auto-cleared when it deletes itself on dismiss.
    static juce::Component::SafePointer<ProgressDialog> current;
    // Latched by the Cancel button, read by the running operation's thread.
    static std::atomic<bool> cancelRequested;

    Content content; // declared last: the constructor enters modal state after building it

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProgressDialog)
};
