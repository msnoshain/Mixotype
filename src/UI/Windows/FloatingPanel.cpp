#include "FloatingPanel.h"
#include "ChromeWindow.h" // shared "a window is being dragged" flag (30 Hz pause)
#include "../MixotypeLookAndFeel.h"

FloatingPanel::FloatingPanel(juce::Component& hostComponent, const juce::String& title,
                             std::function<void()> onClose)
    : host(hostComponent),
      panelTitle(title),
      onCloseCallback(std::move(onClose)),
      constrainer(std::make_unique<juce::ComponentBoundsConstrainer>()),
      borderResizer(std::make_unique<juce::ResizableBorderComponent>(this, constrainer.get())),
      closeButton(std::make_unique<MixotypeLookAndFeel::ChromeCloseButton>()),
      maximiseButton(std::make_unique<MixotypeLookAndFeel::ChromeMaximiseButton>())
{
    // We paint every pixel of the panel (title bar + content backdrop + frame).
    setOpaque(true);
    constrainer->setMinimumSize(160, 120);

    // Edge resizer: covers the panel but its hit-test only traps the 4px
    // border zone, so it can sit on top of the content and the buttons
    // without stealing their clicks. Everything is added VISIBLE (JUCE
    // components default to hidden — addChildComponent alone would leave the
    // buttons and the resizer invisible).
    borderResizer->setBorderThickness(juce::BorderSize<int>(4));
    borderResizer->setAlwaysOnTop(true);
    addAndMakeVisible(borderResizer.get());

    closeButton->setAlwaysOnTop(true);
    closeButton->onClick = [this] { closeButtonPressed(); };
    addAndMakeVisible(closeButton.get());

    maximiseButton->setAlwaysOnTop(true);
    maximiseButton->onClick = [this] { toggleMaximized(); };
    addAndMakeVisible(maximiseButton.get());

    // Clamp the panel inside the host whenever the main window moves/resizes.
    host.addComponentListener(this);
}

FloatingPanel::~FloatingPanel()
{
    host.removeComponentListener(this);
}

void FloatingPanel::setContentOwned(juce::Component* content, bool shouldFitToContent)
{
    contentComponent.reset(content);
    fitToContent = shouldFitToContent;
    if (contentComponent != nullptr)
        addAndMakeVisible(contentComponent.get());

    if (fitToContent)
        childBoundsChanged(contentComponent.get());

    resized();
}

void FloatingPanel::setMaximizable(bool shouldBeMaximizable)
{
    maximizable = shouldBeMaximizable;
    maximiseButton->setVisible(shouldBeMaximizable);
}

void FloatingPanel::showPanel()
{
    // Own OS surface as a child of the host window (see the class comment:
    // atomic moves, no taskbar entry, never activates, real z-order). On
    // non-Windows platforms the second argument is not usable the same way,
    // so fall back to a plain top-level window.
    //
    // Note on coordinates: for a child-window peer (Windows WS_CHILD), JUCE
    // treats the component's bounds as relative to the PARENT window's client
    // area, not to the screen. The host is the main window's content
    // component, whose local origin IS the main window's client origin, so
    // the panel is positioned in host-local coordinates throughout.
   #if JUCE_WINDOWS
    addToDesktop(0, host.getWindowHandle());
   #else
    addToDesktop(0);
   #endif

    // Centre the panel over the host before showing it.
    setBounds(jmax(0, (host.getWidth() - getWidth()) / 2),
              jmax(0, (host.getHeight() - getHeight()) / 2),
              getWidth(), getHeight());
    setVisible(true);
}

juce::Rectangle<int> FloatingPanel::getContentArea() const
{
    // The 1px frame border is drawn over the panel's edges; the title bar
    // occupies the top row (its bottom divider doubles as the top edge of the
    // content area).
    return getLocalBounds().reduced(1).withTop(titleBarHeight);
}

juce::Rectangle<int> FloatingPanel::clampedToHost(juce::Rectangle<int> bounds) const
{
    // A panel wider/taller than the host pins its top-left to the origin
    // (jmax keeps the limit range valid); the rest would be clipped anyway.
    bounds.setX(juce::jlimit(0, juce::jmax(0, host.getWidth() - bounds.getWidth()), bounds.getX()));
    bounds.setY(juce::jlimit(0, juce::jmax(0, host.getHeight() - bounds.getHeight()), bounds.getY()));
    return bounds;
}

void FloatingPanel::closeButtonPressed()
{
    if (onCloseCallback != nullptr)
    {
        // Defer the callback to the next message-loop iteration: the caller
        // may destroy this panel inside it (e.g. the plugin window host
        // erases it), so calling back immediately would run the destructor
        // while this panel is still handling the click.
        const auto callback = onCloseCallback;
        juce::MessageManager::callAsync(callback);
    }
    else
    {
        setVisible(false);
    }
}

void FloatingPanel::toggleMaximized()
{
    if (maximizable)
        setMaximized(!maximized);
}

void FloatingPanel::setMaximized(bool shouldBeMaximized)
{
    if (maximized == shouldBeMaximized)
        return;
    maximized = shouldBeMaximized;

    if (maximized)
    {
        // Remember where to restore to; fill the host window (host-local
        // coordinates, see showPanel). Edge resizing makes no sense while
        // maximised.
        restoreBounds = getBounds();
        setBounds(0, 0, host.getWidth(), host.getHeight());
        borderResizer->setVisible(false);
    }
    else
    {
        // Keep the restored size, clamped inside the host (it may have been
        // resized while the panel was maximised).
        setBounds(clampedToHost(restoreBounds));
        borderResizer->setVisible(true);
    }
    maximiseButton->setToggleState(maximized, juce::dontSendNotification);
}

void FloatingPanel::paint(juce::Graphics& g)
{
    // Content-area backdrop (a plugin editor may be transparent)
    g.setColour(MixotypeLookAndFeel::backgroundColour);
    g.fillRect(getContentArea());

    // Title bar (chrome style lives in the look and feel, UiDesign.md §5.13b)
    MixotypeLookAndFeel::drawFloatingPanelTitleBar(g, getWidth(), titleBarHeight, panelTitle);

    // 1px frame around the panel (--border-default): the panel floats over
    // the main window's content, so the frame sets it apart from the panels
    // behind.
    g.setColour(MixotypeLookAndFeel::borderColour);
    g.drawRect(getLocalBounds(), 1);
}

void FloatingPanel::resized()
{
    if (contentComponent != nullptr)
        contentComponent->setBounds(getContentArea());

    // Buttons flush against the title bar's right edge (same sizing rule as
    // the DocumentWindow chrome: width = title-bar height × 7/8, the close
    // button rightmost with a quarter-button right margin).
    const int buttonW = titleBarHeight - titleBarHeight / 8;
    auto titleArea = getLocalBounds().removeFromTop(titleBarHeight);
    closeButton->setBounds(titleArea.getRight() - buttonW - buttonW / 4, titleArea.getY(),
                           buttonW, titleBarHeight);
    maximiseButton->setBounds(closeButton->getX() - buttonW, titleArea.getY(),
                              buttonW, titleBarHeight);

    borderResizer->setBounds(getLocalBounds());
}

void FloatingPanel::childBoundsChanged(juce::Component* child)
{
    // The content is always resized to fill the content area in resized(), so
    // this fires with an unchanged size on every panel resize (no-op). When
    // the content resizes ITSELF (a plugin editor announcing its real UI
    // size), the panel follows: re-derive the panel size from the chrome
    // (title bar + frame), keeping the top-left corner fixed.
    if (child == contentComponent.get() && fitToContent && !maximized)
    {
        const auto area = getContentArea();
        setSize(child->getWidth() + getWidth() - area.getWidth(),
                child->getHeight() + getHeight() - area.getHeight());
    }
}

void FloatingPanel::componentMovedOrResized(juce::Component&, bool, bool)
{
    if (!isVisible())
        return;

    if (maximized)
    {
        setBounds(0, 0, host.getWidth(), host.getHeight());
        return;
    }

    // Keep the panel fully inside the (possibly shrunk) host: it is a child
    // window of the main window, so anything beyond the host's edges would be
    // clipped and unreachable.
    const auto clamped = clampedToHost(getBounds());
    if (clamped != getBounds())
        setBounds(clamped);
}

void FloatingPanel::mouseDown(const juce::MouseEvent& e)
{
    // Only the title bar drags the panel (the buttons and the content cover
    // their own areas; the edge zones belong to the border resizer). Clicking
    // the title bar also raises the panel: child windows are not raised by
    // the OS on click, unlike top-level windows.
    if (!getLocalBounds().removeFromTop(titleBarHeight).contains(e.getPosition()))
        return;

    toFront(false);

    if (maximized)
        setMaximized(false); // Windows-style: dragging a maximised panel restores it first

    dragging = true;
    // The grab state must be captured AFTER the restore above (the panel just
    // moved, so e.getPosition() against the maximised bounds would be stale):
    // the panel slides from its restored position following the cursor deltas.
    dragStartPos = getPosition(); // host-local coordinates (see showPanel)
    mouseDownScreenPos = e.getScreenPosition();

    ChromeWindow::setWindowBeingDragged(this); // 30 Hz panels pause their sync while dragging
}

void FloatingPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (!dragging)
        return;

    // Standard grab-and-follow drag: screen deltas applied to the position
    // captured at mouse-down (the screen delta equals the host-local delta —
    // the main window does not move while this panel is dragged). Clamped to
    // keep the panel fully inside the host (child windows are clipped to the
    // parent).
    auto pos = dragStartPos + (e.getScreenPosition() - mouseDownScreenPos).toInt();
    pos.x = juce::jlimit(0, juce::jmax(0, host.getWidth() - getWidth()), pos.x);
    pos.y = juce::jlimit(0, juce::jmax(0, host.getHeight() - getHeight()), pos.y);
    setTopLeftPosition(pos);
}

void FloatingPanel::mouseUp(const juce::MouseEvent&)
{
    dragging = false;
    ChromeWindow::setWindowBeingDragged(nullptr);
}

void FloatingPanel::mouseDoubleClick(const juce::MouseEvent& e)
{
    // Title-bar double-click toggles maximise (Windows convention); the
    // buttons handle their own clicks, so only bare title-bar hits land here.
    if (getLocalBounds().removeFromTop(titleBarHeight).contains(e.getPosition()))
        toggleMaximized();
}
