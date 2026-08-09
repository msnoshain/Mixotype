#include "ChromeWindow.h"
#include "../MixotypeLookAndFeel.h"

ChromeWindow::ChromeWindow(const juce::String& title, bool resizable,
                           std::function<void()> onClose)
    : DocumentWindow(title, MixotypeLookAndFeel::panelColour,
                     DocumentWindow::closeButton),
      onCloseCallback(std::move(onClose))
{
    setUsingNativeTitleBar(false);   // custom title bar (drawn in MixotypeLookAndFeel)
    setTitleBarHeight(titleBarHeight);
    // Explicitly opaque: a non-opaque borderless window becomes a per-pixel
    // layered window on Windows (UpdateLayeredWindow), which drags and resizes
    // at a fraction of the frame rate of a plain window.
    setOpaque(true);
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

void ChromeWindow::paint(juce::Graphics& g)
{
    DocumentWindow::paint(g);
    g.setColour(MixotypeLookAndFeel::borderColour);
    g.drawRect(getLocalBounds(), 1);
}

void ChromeWindow::mouseDown(const juce::MouseEvent& e)
{
    setWindowBeingDragged(this); // panels pause their 30 Hz sync while it is set
    ResizableWindow::mouseDown(e);
}

void ChromeWindow::mouseUp(const juce::MouseEvent& e)
{
    setWindowBeingDragged(nullptr);
    ResizableWindow::mouseUp(e);
}

void ChromeWindow::activeWindowStatusChanged()
{
    DocumentWindow::activeWindowStatusChanged();
    // Keep the close button enabled at all times (see the header comment for why;
    // it must stay hoverable/clickable even when a plugin host is misdetected as inactive).
    if (auto* closeButton = getCloseButton())
        closeButton->setEnabled(true);
}

juce::Component::WindowControlKind ChromeWindow::findControlAtPoint(juce::Point<float> point) const
{
    // Everything DocumentWindow reports, except the title-bar caption zone:
    // the resize zones, the close button and the top resizer stay OS-driven,
    // but dragging runs through JUCE (see the header comment).
    const auto kind = DocumentWindow::findControlAtPoint(point);
    return kind == juce::Component::WindowControlKind::caption
               ? juce::Component::WindowControlKind::client
               : kind;
}

juce::Component::SafePointer<juce::Component> ChromeWindow::windowBeingDragged;
