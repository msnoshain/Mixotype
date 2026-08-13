#include "MixerWindow.h"
#include "../Mixer/MixerPanel.h"
#include "../MainContent.h"
#include "../MixotypeLookAndFeel.h"

MixerWindow::MixerWindow(MixerPanel& panel, MainContent& mainContent_,
                         std::function<void()> onDock, std::function<void()> onHide)
    : ChromeWindowBase(juce::translate("Mixer"), MixotypeLookAndFeel::backgroundColour,
                       DocumentWindow::closeButton | DocumentWindow::maximiseButton),
      mixerPanel(panel),
      mainContent(mainContent_),
      onDockCallback(std::move(onDock)),
      onHideCallback(std::move(onHide))
{
    setTitleBarHeight(titleBarHeight);
    setResizable(true, true);
    // Below this the mixer strips would be unusably cramped (fader minimum
    // alone is 130px of the panel's height budget).
    setResizeLimits(320, 240, 8000, 8000);
    // The mixer stays above the app's other windows while open (HWND_TOPMOST
    // on Windows; the X11 peer recreates the window with the topmost hint).
    setAlwaysOnTop(true);

    // The dock button sits left of the standard buttons (resized() positions
    // it; the close/maximise buttons are positioned by the look-and-feel).
    dockButton.setTooltip(juce::translate("Dock Mixer"));
    // The down-left arrow re-docks the mixer to the bottom bar. Deferred like
    // the close callback: the caller destroys this window inside it.
    dockButton.onClick = [this] { runCallbackDeferred(onDockCallback); };
    addAndMakeVisible(&dockButton); // pointer form: ResizableWindow hides Component's by-ref overload

    // Host the docked panel: reparented from MainContent into this window's
    // content (non-owned — the panel is a MainContent member and returns to
    // its layout when this window closes).
    setContentNonOwned(&mixerPanel, false);

    // Open at a moderate fixed size, centred over the main window like the
    // plugin editors (the floating mixer need not match the docked footprint).
    setSize(720, 420);
    if (auto* mainTopLevel = mainContent.getTopLevelComponent())
        centreAroundComponent(mainTopLevel, getWidth(), getHeight());
    setVisible(true);
}

MixerWindow::~MixerWindow() = default;

void MixerWindow::refreshTexts()
{
    setName(juce::translate("Mixer"));
    dockButton.setTooltip(juce::translate("Dock Mixer"));
}

void MixerWindow::resized()
{
    DocumentWindow::resized(); // positions the standard buttons (close rightmost)

    // Dock button: title-bar row, same size as the standard buttons
    // (LookAndFeel_V4 uses titleBarH * 1.2), left of them.
    const int buttonW = (int) (getTitleBarHeight() * 1.2);
    dockButton.setBounds(getWidth() - 3 * buttonW, 0, buttonW, getTitleBarHeight());
}

void MixerWindow::closeButtonPressed()
{
    runCallbackDeferred(onHideCallback);
}

void MixerWindow::runCallbackDeferred(const std::function<void()>& callback)
{
    if (callback != nullptr)
    {
        // Defer the callback to the next message-loop iteration: after the
        // click handler returns, the caller may destroy this window (it
        // re-docks / hides the mixer and erases the window), so calling back
        // immediately would run the destructor while this window is still
        // alive and risk a dangling access.
        const auto cb = callback;
        juce::MessageManager::callAsync(cb);
    }
    else
    {
        setVisible(false);
    }
}

bool MixerWindow::keyPressed(const juce::KeyPress& key)
{
    // See PluginWindow::keyPressed: this override runs last in the focus
    // chain, so no control inside this window accepted the key. Hand it to
    // the main window's content so the global shortcuts (Space,
    // Ctrl+S/O/N/Z/Y, Home/End) keep working while the floating mixer has
    // focus.
    return mainContent.keyPressed(key, this);
}

int MixerWindow::getDesktopWindowStyleFlags() const
{
    // Tool window: drop the taskbar entry (see the header comment). Keep the
    // base flags (drop shadow, resizable).
    return ChromeWindowBase::getDesktopWindowStyleFlags()
           & ~juce::ComponentPeer::windowAppearsOnTaskbar;
}

void MixerWindow::DockButton::paintButton(juce::Graphics& g, bool isMouseOverButton,
                                          bool isButtonDown)
{
    // No background — the same style as the mixer header's up-right arrow
    // (MixerPanel::UndockButton, §5.13c): just the down-left arrow, accent on
    // hover/press, no background tint.
    const auto side = jmin(getWidth(), getHeight()) * 0.42f;
    const auto cx = getWidth() * 0.5f, cy = getHeight() * 0.5f;
    g.setColour((isMouseOverButton || isButtonDown)
                    ? MixotypeLookAndFeel::accentColour
                    : MixotypeLookAndFeel::textSecondary);
    g.drawLine(cx - side * 0.5f, cy - side * 0.5f, cx + side * 0.5f, cy + side * 0.5f, 1.5f);
    g.drawLine(cx - side * 0.5f, cy + side * 0.5f, cx - side * 0.5f, cy + side * 0.18f, 1.5f);
    g.drawLine(cx - side * 0.5f, cy + side * 0.5f, cx - side * 0.18f, cy + side * 0.5f, 1.5f);
}

MixerWindow::DockButton::DockButton()
    : juce::Button("dock")
{
}
