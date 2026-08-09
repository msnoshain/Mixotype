#include "ChromeWindow.h"
#include "../MixotypeLookAndFeel.h"

ChromeWindow::ChromeWindow(const juce::String& title, bool resizable,
                           std::function<void()> onClose)
    : ChromeWindowBase(title, MixotypeLookAndFeel::panelColour,
                       DocumentWindow::closeButton),
      onCloseCallback(std::move(onClose))
{
    setTitleBarHeight(titleBarHeight);
    // Product icon at the far left of the title bar (drawn by
    // MixotypeLookAndFeel::drawDocumentWindowTitleBar before the brand text)
    setIcon(MixotypeLookAndFeel::getAppIcon());
    setResizable(resizable, resizable);  // built into ResizableWindow: drag edges/corners to resize
}

ChromeWindow::~ChromeWindow() = default;

void ChromeWindow::closeButtonPressed()
{
    if (onCloseCallback != nullptr)
    {
        // Defer the callback to the next message-loop iteration: after
        // closeButtonPressed returns, the caller may destroy this window (e.g. the
        // plugin window host erases it), so calling back immediately would run the
        // destructor while this window is still alive and risk a dangling access.
        const auto callback = onCloseCallback;
        juce::MessageManager::callAsync(callback);
    }
    else
    {
        setVisible(false);
    }
}
