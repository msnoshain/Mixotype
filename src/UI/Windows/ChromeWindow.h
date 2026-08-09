#pragma once
#include <JuceHeader.h>
#include "ChromeWindowBase.h"

// Custom-styled window (see UiDesign.md §5.13):
// a DocumentWindow without a native title bar - a slim title bar (26px) with the
// "Mixotype" brand wordmark in bold accent colour on the left and the close button
// on the far right; dragging the title bar moves the window.
//
// Window behaviour (title-bar dragging, the 30 Hz drag pause, the always-enabled
// close button, the 1px border) lives in ChromeWindowBase; this class adds the
// branded chrome - the product icon and the "Mixotype" wordmark next to the
// window name (drawn by MixotypeLookAndFeel::drawDocumentWindowTitleBar).
class ChromeWindow : public ChromeWindowBase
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

private:
    std::function<void()> onCloseCallback;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChromeWindow)
};
