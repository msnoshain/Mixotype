#include "PluginWindow.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"

PluginWindow::PluginWindow(juce::AudioProcessor& proc, MainContent& mainContent_,
                           std::function<void()> onClose)
    : ChromeWindowBase(juce::translate("Insert - {1}")
                           .replace("{1}", proc.getName()),
                       MixotypeLookAndFeel::backgroundColour,
                       DocumentWindow::closeButton),
      processor(proc),
      mainContent(mainContent_),
      onCloseCallback(std::move(onClose))
{
    setTitleBarHeight(titleBarHeight);
    setResizable(true, true);
    // Below this the chrome (title bar + frame) would crowd the editor; the
    // plugin UI itself usually enforces its own minimum anyway.
    setResizeLimits(160, 120, 8000, 8000);
    // The editor stays above the app's other windows while open (HWND_TOPMOST
    // on Windows; the X11 peer recreates the window with the topmost hint).
    setAlwaysOnTop(true);

    // The pin button sits left of the close button (resized() positions it;
    // the close button is positioned by the look-and-feel). A pinned window
    // stays open when an editor for another plugin is opened (UiDesign.md
    // §5.13b — the host MixerPanel enforces the singleton rule via isPinned()).
    pinButton.setClickingTogglesState(true);
    pinButton.onClick = [this]
    {
        // The tooltip follows the state: what a click would do next.
        pinButton.setTooltip(pinButton.getToggleState()
                                 ? juce::translate("Unpin window (closes when another editor opens)")
                                 : juce::translate("Pin window (stays open when another editor opens)"));
    };
    pinButton.setTooltip(juce::translate("Pin window (stays open when another editor opens)"));
    addAndMakeVisible(&pinButton); // pointer form: ResizableWindow hides Component's by-ref overload

    // resizeToFit=true makes the window keep its size around the editor: it
    // snaps to the editor's size at creation and follows later size changes —
    // many VST3 plugins only announce their UI size asynchronously after
    // creation, so without this the window would stay at its default size
    // instead of matching the plugin UI.
    if (auto* editor = processor.getActiveEditor())
        setContentOwned(editor, true);
    else if (auto* editor = processor.createEditorAndMakeActive())
        setContentOwned(editor, true);

    if (getContentComponent() == nullptr)
    {
        // No editor available; show a placeholder
        auto* placeholder = new juce::Label({}, processor.getName());
        placeholder->setJustificationType(juce::Justification::centred);
        setContentOwned(placeholder, true);
    }

    // Editors that have not reported a size yet (0x0) would shrink the
    // window to nothing; give it a usable fallback until the plugin
    // announces its real size.
    if (auto* content = getContentComponent())
        if (content->getWidth() < 50 || content->getHeight() < 50)
            setSize(400, 300);

    // Open over the main window (the DAW convention for plugin editors).
    if (auto* mainTopLevel = mainContent.getTopLevelComponent())
        centreAroundComponent(mainTopLevel, getWidth(), getHeight());
    setVisible(true);
}

PluginWindow::~PluginWindow()
{
    // The editor is owned content, so it is deleted right after this
    // destructor (by ResizableWindow's content cleanup); notify the processor
    // first so its active-editor pointer is cleared (the editor's destructor
    // asserts on this).
    if (auto* editor = processor.getActiveEditor())
        processor.editorBeingDeleted(editor);
}

void PluginWindow::closeButtonPressed()
{
    if (onCloseCallback != nullptr)
    {
        // Defer the callback to the next message-loop iteration: after
        // closeButtonPressed returns, the caller may destroy this window (e.g.
        // the plugin window host erases it), so calling back immediately would
        // run the destructor while this window is still alive and risk a
        // dangling access.
        const auto callback = onCloseCallback;
        juce::MessageManager::callAsync(callback);
    }
    else
    {
        setVisible(false);
    }
}

void PluginWindow::refreshTexts()
{
    setName(juce::translate("Insert - {1}").replace("{1}", processor.getName()));
    pinButton.setTooltip(pinButton.getToggleState()
                             ? juce::translate("Unpin window (closes when another editor opens)")
                             : juce::translate("Pin window (stays open when another editor opens)"));
}

void PluginWindow::resized()
{
    DocumentWindow::resized(); // positions the standard buttons (close rightmost)

    // Pin button: title-bar row, same size as the standard buttons
    // (LookAndFeel_V4 uses titleBarH * 1.2), left of the close button.
    const int buttonW = (int) (getTitleBarHeight() * 1.2);
    pinButton.setBounds(getWidth() - 2 * buttonW, 0, buttonW, getTitleBarHeight());
}

bool PluginWindow::keyPressed(const juce::KeyPress& key)
{
    // JUCE's peer dispatch has already offered the key to the focused
    // component and every ancestor — this override runs last in that chain,
    // so no control inside this window accepted it (its own key mappings, if
    // one ever attaches a KeyPressMappingSet, are consulted by
    // KeyPressMappingSet::keyPressed via the focused component's chain before
    // the key reaches here). Hand it to the main window's content so the
    // global shortcuts (Space, Ctrl+S/O/N/Z/Y, Home/End) keep working while a
    // plugin editor has focus — a modal dialog never reaches this point: its
    // peer routes every key to the modal component.
    return mainContent.keyPressed(key, this);
}

void PluginWindow::PinButton::paintButton(juce::Graphics& g, bool isMouseOverButton,
                                          bool isButtonDown)
{
    const bool pinned = getToggleState();
    if (pinned)
    {
        // Active state: accent-muted background + accent icon (like the
        // enabled switches, §5.6 — a functional-colour background; the accent
        // button's rest colour is the accent itself).
        g.setColour(MixotypeLookAndFeel::accentMuted());
        g.fillRect(getLocalBounds());
    }

    // The slanted thumbtack glyph from pin.svg (UiHelpers::pinPath, §7.5
    // delivery convention: 24×24 canvas, 2px stroke that scales with the
    // icon). Sized like the close button's X glyph (~60% of the bar height).
    const float size = jmin(getWidth(), getHeight()) * 0.6f;
    const float scale = size / 24.0f;
    juce::Path path = UiHelpers::pinPath();
    path.applyTransform(juce::AffineTransform::scale(scale)
                            .translated((getWidth() - size) * 0.5f,
                                        (getHeight() - size) * 0.5f));
    g.setColour(pinned
                    ? (isMouseOverButton || isButtonDown ? MixotypeLookAndFeel::accentHover()
                                                         : MixotypeLookAndFeel::accentColour)
                    : (isMouseOverButton || isButtonDown ? MixotypeLookAndFeel::accentColour
                                                         : MixotypeLookAndFeel::textSecondary));
    g.strokePath(path, juce::PathStrokeType(2.0f * scale,
                                            juce::PathStrokeType::curved,
                                            juce::PathStrokeType::rounded));
}

PluginWindow::PinButton::PinButton()
    : juce::Button("pin")
{
}

int PluginWindow::getDesktopWindowStyleFlags() const
{
    // Tool window: drop the taskbar entry (see the header comment). Keep the
    // base flags (drop shadow, resizable).
    return ChromeWindowBase::getDesktopWindowStyleFlags()
           & ~juce::ComponentPeer::windowAppearsOnTaskbar;
}
