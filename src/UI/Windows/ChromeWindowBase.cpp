#include "ChromeWindowBase.h"
#include "../MixotypeLookAndFeel.h"

ChromeWindowBase::ChromeWindowBase(const juce::String& title, juce::Colour backgroundColour,
                                   int requiredButtons)
    : DocumentWindow(title, backgroundColour, requiredButtons)
{
    setUsingNativeTitleBar(false);   // custom title bar (drawn by each subclass)
    // Explicitly opaque: a non-opaque borderless window becomes a per-pixel
    // layered window on Windows (UpdateLayeredWindow), which drags and resizes
    // at a fraction of the frame rate of a plain window.
    setOpaque(true);
}

ChromeWindowBase::~ChromeWindowBase() = default;

void ChromeWindowBase::paint(juce::Graphics& g)
{
    DocumentWindow::paint(g);
    g.setColour(MixotypeLookAndFeel::borderColour);
    g.drawRect(getLocalBounds(), 1);
}

void ChromeWindowBase::mouseDown(const juce::MouseEvent& e)
{
    setWindowBeingDragged(this); // panels pause their 30 Hz sync while it is set
    ResizableWindow::mouseDown(e);
}

void ChromeWindowBase::mouseUp(const juce::MouseEvent& e)
{
    setWindowBeingDragged(nullptr);
    ResizableWindow::mouseUp(e);
}

void ChromeWindowBase::activeWindowStatusChanged()
{
    DocumentWindow::activeWindowStatusChanged();
    // Keep the close button enabled at all times (see the header comment for why;
    // it must stay hoverable/clickable even when a plugin host is misdetected as inactive).
    if (auto* closeButton = getCloseButton())
        closeButton->setEnabled(true);
}

juce::Component::WindowControlKind ChromeWindowBase::findControlAtPoint(juce::Point<float> point) const
{
    // Everything DocumentWindow reports, except the title-bar caption zone:
    // the resize zones, the close button and the top resizer stay OS-driven,
    // but dragging runs through JUCE (see the header comment).
    const auto kind = DocumentWindow::findControlAtPoint(point);
    return kind == juce::Component::WindowControlKind::caption
               ? juce::Component::WindowControlKind::client
               : kind;
}

juce::Component::SafePointer<juce::Component> ChromeWindowBase::windowBeingDragged;
