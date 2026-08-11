// The mixer strip's slot-level child components: InsertSlot (one per plugin
// in the chain), SendSlot (one per configured send), the transparent "+"
// AddButton, the SplitterBar height dividers and the splitter drag state on
// TrackStrip. Split out of MixerPanel.cpp so the strips file stays focused on
// strip-level layout and engine-state sync.
#include "MixerPanel.h"
#include "../Windows/PluginWindow.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"

MixerPanel::InsertSlot::InsertSlot(int idx, int parentTrackId, MixerPanel& panelOwner,
                                   bool isPostFader)
    : trackId(parentTrackId), pluginIndex(idx), postFader(isPostFader), owner(panelOwner)
{
    bypassBtn.setClickingTogglesState(true);
    bypassBtn.onClick = [this]
    {
        if (auto* track = owner.engine.getTrack(trackId))
        {
            ProjectManager::UndoScope scope(owner.projectManager);
            if (postFader)
                owner.engine.setPostFaderPluginBypass(trackId, pluginIndex,
                                                      bypassBtn.getToggleState());
            else
                owner.engine.setPluginBypass(trackId, pluginIndex,
                                             bypassBtn.getToggleState());
        }
    };
    // The label and the bypass button cover the whole slot and swallow mouse
    // events, so right-clicks would never reach this slot's context menu;
    // forward them (left-clicks on the button keep their bypass toggle, see
    // the eventComponent filter in mouseDown).
    bypassBtn.addMouseListener(this, false);
    addAndMakeVisible(bypassBtn);

    pluginNameLabel.setText("Plugin", juce::dontSendNotification);
    // §5.10 slot text 12px (monospace, consistent with the whole UI).
    // No horizontal compression: oversized text is clipped rather than
    // squeezed (matches the global minimum scale of 1.0; belt and braces).
    pluginNameLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs)); // 13px, UiDesign.md §5.9
    pluginNameLabel.setMinimumHorizontalScale(1.0f);
    // JUCE Labels default to a 5px internal border; zero it so the name
    // starts right after the bypass LED (UiDesign.md §5.9).
    pluginNameLabel.setBorderSize({});
    pluginNameLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textColour);
    pluginNameLabel.addMouseListener(this, false);
    addAndMakeVisible(pluginNameLabel);
}

MixerPanel::InsertSlot::~InsertSlot()
{
    bypassBtn.removeMouseListener(this);
    pluginNameLabel.removeMouseListener(this);
}

void MixerPanel::InsertSlot::paint(juce::Graphics& g)
{
    // Insert slot (§5.10): surface background + --border-default border,
    // 2px corner radius.
    g.setColour(MixotypeLookAndFeel::surfaceColour);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), MixotypeLookAndFeel::radiusSm);
    g.setColour(MixotypeLookAndFeel::borderColour);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), MixotypeLookAndFeel::radiusSm, 1.0f);
}

void MixerPanel::InsertSlot::resized()
{
    // Padding 2px 6px (§5.10); bypass LED: a 12px-wide, full-slot-height hit
    // area with the tiny dot centred inside; the name starts right after it
    // (the label's border is zeroed in the constructor) — UiDesign.md §5.9.
    auto area = getLocalBounds().reduced(2, 2).withTrimmedRight(4);
    bypassBtn.setBounds(area.removeFromLeft(12));
    pluginNameLabel.setBounds(area);
}

void MixerPanel::InsertSlot::mouseDown(const juce::MouseEvent& event)
{
    // Forwarded events from the bypass button: the button handles its own
    // left-clicks (toggle); right-clicks fall through to the context menu.
    if (event.eventComponent == &bypassBtn && !event.mods.isRightButtonDown())
        return;

    // Right-click: plugin context menu (bypass / reorder / remove) so every
    // plugin added via "+" has a discoverable remove path here too, not just
    // inside the "+" FX menu.
    if (event.mods.isRightButtonDown())
    {
        auto* track = owner.engine.getTrack(trackId);
        if (track == nullptr)
            return;
        const int numPlugins = postFader ? track->getNumPostFaderPlugins()
                                         : track->getNumPlugins();
        const int tid = trackId;
        const int idx = pluginIndex;
        const bool isPost = postFader;
        const bool bypassed = isPost ? track->isPostFaderPluginBypassed(idx)
                                     : track->isPluginBypassed(idx);

        // The menu runs asynchronously: capture the panel (which outlives
        // this slot) plus the ids, not `this` - the slot may be destroyed
        // (track removed) while the menu is open.
        juce::PopupMenu menu;
        const auto addAction = [&panel = owner, tid, idx, isPost](juce::PopupMenu& m, const juce::String& name,
                                                                  bool ticked, bool enabled,
                                                                  std::function<void(MixerPanel&, int, int)> action)
        {
            m.addItem(juce::PopupMenu::Item(name)
                          .setTicked(ticked)
                          .setEnabled(enabled)
                          .setAction([&panel, tid, idx, isPost, action]
                          {
                              ProjectManager::UndoScope scope(panel.projectManager);
                              action(panel, tid, idx);
                          }));
        };
        addAction(menu, "Bypass", bypassed, true, [isPost](MixerPanel& panel, int tid, int idx)
        {
            if (auto* t = panel.engine.getTrack(tid))
            {
                if (isPost)
                    panel.engine.setPostFaderPluginBypass(tid, idx, !t->isPostFaderPluginBypassed(idx));
                else
                    panel.engine.setPluginBypass(tid, idx, !t->isPluginBypassed(idx));
            }
        });
        addAction(menu, "Open Editor", false, true, [isPost](MixerPanel& panel, int tid, int idx)
        {
            if (auto* t = panel.engine.getTrack(tid))
            {
                auto* p = isPost ? t->getPostFaderPlugin(idx) : t->getPlugin(idx);
                if (p != nullptr)
                    panel.showPluginWindow(p);
            }
        });
        menu.addSeparator();
        addAction(menu, "Move Up", false, idx > 0, [isPost](MixerPanel& panel, int tid, int idx)
        {
            if (isPost)
                panel.engine.movePostFaderPluginOnTrack(tid, idx, -1);
            else
                panel.engine.movePluginOnTrack(tid, idx, -1);
        });
        addAction(menu, "Move Down", false, idx < numPlugins - 1, [isPost](MixerPanel& panel, int tid, int idx)
        {
            if (isPost)
                panel.engine.movePostFaderPluginOnTrack(tid, idx, 1);
            else
                panel.engine.movePluginOnTrack(tid, idx, 1);
        });
        menu.addSeparator();
        addAction(menu, "Remove", false, true, [isPost](MixerPanel& panel, int tid, int idx)
        {
            if (auto* t = panel.engine.getTrack(tid))
            {
                auto* p = isPost ? t->getPostFaderPlugin(idx) : t->getPlugin(idx);
                if (p != nullptr)
                    panel.pluginWindows.erase(p);
            }
            if (isPost)
                panel.engine.removePostFaderPluginFromTrack(tid, idx);
            else
                panel.engine.removePluginFromTrack(tid, idx);
        });
        // Anchor at the mouse position, not the slot's centre.
        UiHelpers::showMenuAtMouse(menu, event);
        return;
    }

    if (auto* track = owner.engine.getTrack(trackId))
    {
        auto* plugin = postFader ? track->getPostFaderPlugin(pluginIndex)
                                 : track->getPlugin(pluginIndex);
        if (plugin != nullptr)
            owner.showPluginWindow(plugin);
    }
}

MixerPanel::BypassDot::BypassDot()
    : juce::Button("bypass")
{
}

void MixerPanel::BypassDot::paintButton(juce::Graphics& g, bool isOver, bool isDown)
{
    // LED dot (UiDesign.md §5.9): lit green when the
    // plugin is enabled (toggle OFF = not bypassed), dimmed grey when
    // bypassed. A thin ring on hover/press marks the click target.
    const bool enabled = !getToggleState();
    auto bounds = getLocalBounds().toFloat();
    const float dotSize = 6.0f;
    g.setColour(enabled ? MixotypeLookAndFeel::stateSuccess
                        : MixotypeLookAndFeel::textTertiary.withAlpha(0.7f));
    g.fillEllipse(bounds.withSizeKeepingCentre(dotSize, dotSize));
    if (isOver || isDown)
    {
        g.setColour(isDown ? MixotypeLookAndFeel::accentColour
                           : MixotypeLookAndFeel::borderColour);
        g.drawEllipse(bounds.withSizeKeepingCentre(dotSize + 4.0f, dotSize + 4.0f), 1.0f);
    }
}

MixerPanel::TrackStrip::SendSlot::SendSlot(int idx, int parentTrackId, MixerPanel& panelOwner)
    : trackId(parentTrackId), sendIndex(idx), owner(panelOwner)
{
    // Send on/off LED (UiDesign.md §5.9, same dot as the insert bypass):
    // green = send active, dimmed = muted. Toggle ON means "muted" so the
    // LED drawing (lit when OFF) matches the insert slots' semantics.
    sendLed.setClickingTogglesState(true);
    sendLed.onClick = [this]
    {
        if (auto* track = owner.engine.getTrack(trackId))
        {
            ProjectManager::UndoScope scope(owner.projectManager);
            track->setSendMute(sendIndex, sendLed.getToggleState());
        }
    };
    // The LED covers a small hit area of the slot and would swallow right-
    // clicks; forward its events so right-clicks reach this slot's menu
    // (left-clicks keep their mute toggle, see the filter in mouseDown).
    sendLed.addMouseListener(this, false);
    addAndMakeVisible(sendLed);

    sendLabel.setText("Send", juce::dontSendNotification);
    // §5.10 slot text 12px (monospace, consistent with the whole UI).
    // No horizontal compression: oversized text is clipped rather than
    // squeezed (matches the global minimum scale of 1.0; belt and braces).
    sendLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs)); // 13px, UiDesign.md §5.9/#41
    sendLabel.setMinimumHorizontalScale(1.0f);
    // Zero the JUCE default 5px label border: the 6px slot inset should be
    // the only indent (same latent fix as the insert slots, deviation #42).
    sendLabel.setBorderSize({});
    sendLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textColour);
    // The label covers the whole slot and swallows mouse events, so forward
    // them to this slot (left-click = send control popup, right-click =
    // menu).
    sendLabel.addMouseListener(this, false);
    addAndMakeVisible(sendLabel);
}

MixerPanel::TrackStrip::SendSlot::~SendSlot()
{
    sendLed.removeMouseListener(this);
    sendLabel.removeMouseListener(this);
}

void MixerPanel::TrackStrip::SendSlot::setTargetName(const juce::String& name)
{
    sendLabel.setText(name, juce::dontSendNotification);
}

void MixerPanel::TrackStrip::SendSlot::paint(juce::Graphics& g)
{
    // Send slot (§5.10): surface background + border, 2px corner radius
    // (same as the insert slots).
    g.setColour(MixotypeLookAndFeel::surfaceColour);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), MixotypeLookAndFeel::radiusSm);
    g.setColour(MixotypeLookAndFeel::borderColour);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), MixotypeLookAndFeel::radiusSm, 1.0f);
}

void MixerPanel::TrackStrip::SendSlot::resized()
{
    // Send slot (UiDesign.md §5.9, same layout as the insert slots): padding
    // 2px 6px; the LED gets a 12px-wide, full-slot-height hit area with the
    // dot centred, the target name starts right after it.
    auto area = getLocalBounds().reduced(2, 2).withTrimmedRight(4);
    sendLed.setBounds(area.removeFromLeft(12));
    sendLabel.setBounds(area);
}

void MixerPanel::TrackStrip::SendSlot::mouseDown(const juce::MouseEvent& event)
{
    // Forwarded events from the LED: the button handles its own left-clicks
    // (mute toggle); right-clicks fall through to this slot's menu.
    if (event.eventComponent == &sendLed && !event.mods.isRightButtonDown())
        return;

    if (event.mods.isRightButtonDown())
    {
        // Right-click: retarget / remove menu. Capture the panel (outlives
        // this slot) plus the ids, not `this`.
        const int tid = trackId;
        const int sidx = sendIndex;
        juce::PopupMenu menu;
        menu.addItem(juce::PopupMenu::Item("Retarget...")
                         .setAction([&panel = owner, tid, sidx]
                         {
                             panel.showSendMenu(tid, sidx);
                         }));
        menu.addItem(juce::PopupMenu::Item("Remove Send")
                         .setAction([&panel = owner, tid, sidx]
                         {
                             ProjectManager::UndoScope scope(panel.projectManager);
                             panel.engine.removeSendFromTrack(tid, sidx);
                         }));
        // Anchor at the mouse position, not the slot's centre.
        UiHelpers::showMenuAtMouse(menu, event);
        return;
    }

    // Left-click: the send control popup (gain + pan, UiDesign.md §5.9).
    owner.showSendControlPopup(trackId, sendIndex, getScreenBounds());
}

MixerPanel::AddButton::AddButton()
    : juce::Button("+")
{
}

MixerPanel::UndockButton::UndockButton()
    : juce::Button("undock")
{
}

void MixerPanel::UndockButton::paintButton(juce::Graphics& g, bool isOver, bool isDown)
{
    // Header pop-out button (UiDesign.md §5.13c): background-less — only the
    // up-right arrow, accent-coloured on hover/press (no background tint).
    const auto side = jmin(getWidth(), getHeight()) * 0.42f;
    const auto cx = getWidth() * 0.5f, cy = getHeight() * 0.5f;
    g.setColour((isOver || isDown) ? MixotypeLookAndFeel::accentColour
                                   : MixotypeLookAndFeel::textSecondary);
    g.drawLine(cx - side * 0.5f, cy + side * 0.5f, cx + side * 0.5f, cy - side * 0.5f, 1.5f);
    g.drawLine(cx + side * 0.5f, cy - side * 0.5f, cx + side * 0.5f, cy - side * 0.18f, 1.5f);
    g.drawLine(cx + side * 0.5f, cy - side * 0.5f, cx + side * 0.18f, cy - side * 0.5f, 1.5f);
}

void MixerPanel::AddButton::paintButton(juce::Graphics& g, bool isOver, bool)
{
    // Add button (prototype .section-add-btn): 16×16; hover background +
    // primary colour on hover, no background at rest with the secondary
    // colour.
    if (isOver)
    {
        g.setColour(MixotypeLookAndFeel::hoverColour);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), MixotypeLookAndFeel::radiusSm);
    }
    g.setColour(isOver ? MixotypeLookAndFeel::textColour : MixotypeLookAndFeel::textSecondary);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
    g.drawText("+", getLocalBounds(), juce::Justification::centred);
}

MixerPanel::SplitterBar::SplitterBar(std::function<void(const juce::MouseEvent&)> onDown,
                                     std::function<void(const juce::MouseEvent&)> onDrag,
                                     std::function<void(const juce::MouseEvent&)> onUp)
    : onMouseDown(std::move(onDown)), onMouseDrag(std::move(onDrag)), onMouseUp(std::move(onUp))
{
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
}

void MixerPanel::SplitterBar::paint(juce::Graphics& g)
{
    // Drag splitter (§4.4): 4px --bg-hover, accent-muted on hover
    g.setColour(isMouseOver() ? MixotypeLookAndFeel::accentMuted(0.35f)
                              : MixotypeLookAndFeel::hoverColour);
    g.fillRect(getLocalBounds());
}

void MixerPanel::SplitterBar::mouseEnter(const juce::MouseEvent&) { repaint(); }
void MixerPanel::SplitterBar::mouseExit(const juce::MouseEvent&) { repaint(); }

void MixerPanel::SplitterBar::mouseDown(const juce::MouseEvent& e) { onMouseDown(e); }
void MixerPanel::SplitterBar::mouseDrag(const juce::MouseEvent& e) { onMouseDrag(e); }
void MixerPanel::SplitterBar::mouseUp(const juce::MouseEvent& e) { onMouseUp(e); }
