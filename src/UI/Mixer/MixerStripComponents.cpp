// The mixer strip's slot-level child components: InsertSlot (one per plugin
// in the chain), SendSlot (one per configured send), the transparent "+"
// AddButton, the SplitterBar height dividers and the splitter drag state on
// TrackStrip. Split out of MixerPanel.cpp so the strips file stays focused on
// strip-level layout and engine-state sync.
#include "MixerPanel.h"
// Full type required by the pluginWindows.erase() calls in the slot context
// menus (map::erase destroys the unique_ptr).
#include "../Windows/PluginWindow.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"

MixerPanel::InsertSlotList::InsertSlotList(int parentTrackId, bool isPostFader,
                                           MixerPanel& panelOwner)
    : trackId(parentTrackId), postFader(isPostFader), owner(panelOwner)
{
}

//==============================================================================
// InsertSlotList: the plugin drop zone of a chain's slot list (see the class
// comment in MixerPanel.h) — the track strips' INSERT column and the master
// strip's PRE/POST columns.

bool MixerPanel::InsertSlotList::isInterestedInDragSource(
    const juce::DragAndDropTarget::SourceDetails& details)
{
    // Same drag payload as the mixer panel: plugins dragged from the side
    // panel's browser ("PLUGIN:<id>"). The list handles drops on its slots
    // and blank space (container-local coordinates, no panel-level mapping);
    // the panel still handles drops elsewhere on the strip.
    return UiHelpers::isPluginDrag(details);
}

void MixerPanel::InsertSlotList::itemDropped(
    const juce::DragAndDropTarget::SourceDetails& details)
{
    const auto pluginId = UiHelpers::pluginIdFromDrag(details);
    if (pluginId.isEmpty())
        return;

    // Drop callbacks run on the message thread, where VST3 creation is
    // valid (same precondition as the "+" button path).
    ProjectManager::UndoScope scope(owner.projectManager); // one undo step
    auto plugin = owner.pluginFactory.createPlugin(pluginId);
    if (plugin == nullptr)
        return;

    // The drop target's chain: post-fader on the master's POST list,
    // pre-fader everywhere else (track strips' INSERT and the master's PRE
    // list). The new slot appears through the panel's 30 Hz sync.
    if (postFader)
        owner.engine.addPostFaderPluginToTrack(trackId, std::move(plugin), pluginId);
    else
        owner.engine.addPluginInstanceToTrack(trackId, std::move(plugin), pluginId);
}

void MixerPanel::InsertSlotList::paintOverChildren(juce::Graphics& g)
{
    // Drag-to-reorder indicator (same pattern as the track list rows,
    // TrackPanel::paint): an accent line at the boundary where the dragged
    // slot would land, drawn over the slots (which would otherwise hide it).
    if (reorderDrag != nullptr && reorderDrag->moved)
    {
        g.setColour(MixotypeLookAndFeel::accentColour);
        g.fillRect(0, reorderDrag->insertY - 1, getWidth(), 2);
    }
}

void MixerPanel::InsertSlotList::updateReorderTarget(int containerY, int draggedIndex)
{
    if (reorderDrag == nullptr)
        return;

    // Uniform slot pitch (rowPitch): the target index = how many OTHER
    // slots' centres lie at/above the cursor (the same boundary rule as the
    // track list's row reorder, TrackPanel::updateReorderTarget); the dragged
    // slot is excluded, so dropping on its own position reads as a no-op.
    // The insertion line sits on the boundary above the target slot (its
    // top edge); at the extremes it is the first slot's top / the last
    // slot's top.
    const int slotCount = getNumChildComponents();
    int target = 0;
    for (int i = 0; i < slotCount; ++i)
    {
        if (i == draggedIndex)
            continue;
        if (containerY >= i * rowPitch + rowPitch / 2)
            ++target;
    }
    reorderDrag->targetIndex = target;
    reorderDrag->insertY = target * rowPitch;
}

MixerPanel::InsertSlot::InsertSlot(int idx, int parentTrackId, MixerPanel& panelOwner,
                                   InsertSlotList* list, bool isPostFader)
    : trackId(parentTrackId), pluginIndex(idx), postFader(isPostFader), owner(panelOwner),
      slotList(list)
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

    pluginNameLabel.setText(juce::translate("Plugin"), juce::dontSendNotification);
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

    // The slot being dragged to reorder: dimmed while the list's insertion
    // line shows where it would land (same affordance as the track list
    // rows, TrackPanel).
    if (slotList != nullptr && slotList->reorderDrag != nullptr
        && slotList->reorderDrag->moved
        && slotList->reorderDrag->pluginIndex == pluginIndex)
    {
        g.setColour(juce::Colours::black.withAlpha(0.25f));
        g.fillRoundedRectangle(getLocalBounds().toFloat(), MixotypeLookAndFeel::radiusSm);
    }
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

    // Right-click: plugin context menu (bypass / copy-paste params /
    // reorder / remove) so every plugin added via "+" has a discoverable
    // remove path here too, not just inside the "+" FX menu.
    if (event.mods.isRightButtonDown())
    {
        // Drop any armed left-click drag state (a plain click whose mouseUp
        // never reached this slot would otherwise linger until the next
        // drag arms over it).
        if (slotList != nullptr)
            slotList->reorderDrag.reset();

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
                                                                  std::function<void(MixerPanel&, int, int)> action,
                                                                  bool undoable = true)
        {
            m.addItem(juce::PopupMenu::Item(name)
                          .setTicked(ticked)
                          .setEnabled(enabled)
                          .setAction([&panel, tid, idx, isPost, action, undoable]
                          {
                              // Copy Parameters is not undoable: it changes no
                              // project state, and an UndoScope would push a
                              // no-op undo entry (it snapshots the whole
                              // project on every begin/end pair).
                              std::unique_ptr<ProjectManager::UndoScope> scope;
                              if (undoable)
                                  scope = std::make_unique<ProjectManager::UndoScope>(panel.projectManager);
                              action(panel, tid, idx);
                          }));
        };
        addAction(menu, juce::translate("Bypass"), bypassed, true, [isPost](MixerPanel& panel, int tid, int idx)
        {
            if (auto* t = panel.engine.getTrack(tid))
            {
                if (isPost)
                    panel.engine.setPostFaderPluginBypass(tid, idx, !t->isPostFaderPluginBypassed(idx));
                else
                    panel.engine.setPluginBypass(tid, idx, !t->isPluginBypassed(idx));
            }
        });
        addAction(menu, juce::translate("Open Editor"), false, true, [isPost](MixerPanel& panel, int tid, int idx)
        {
            if (auto* t = panel.engine.getTrack(tid))
            {
                auto* p = isPost ? t->getPostFaderPlugin(idx) : t->getPlugin(idx);
                if (p != nullptr)
                    panel.showPluginWindow(p);
            }
        });
        // Copy / Paste Parameters: migrate one effect's settings onto another
        // instance of the same effect (same plugin id, any track, either
        // chain). Paste is offered only when the clipboard holds a matching
        // effect; it applies all parameters in one undo gesture.
        addAction(menu, juce::translate("Copy Parameters"), false, true, [isPost](MixerPanel& panel, int tid, int idx)
        {
            panel.copyPluginParameters(tid, idx, isPost);
        }, false /* no undo: read-only action */);
        addAction(menu, juce::translate("Paste Parameters"), false,
                  owner.canPastePluginParameters(trackId, idx, isPost),
                  [isPost](MixerPanel& panel, int tid, int idx)
        {
            panel.pastePluginParameters(tid, idx, isPost);
        });
        menu.addSeparator();
        addAction(menu, juce::translate("Move Up"), false, idx > 0, [isPost](MixerPanel& panel, int tid, int idx)
        {
            if (isPost)
                panel.engine.movePostFaderPluginOnTrack(tid, idx, -1);
            else
                panel.engine.movePluginOnTrack(tid, idx, -1);
        });
        addAction(menu, juce::translate("Move Down"), false, idx < numPlugins - 1, [isPost](MixerPanel& panel, int tid, int idx)
        {
            if (isPost)
                panel.engine.movePostFaderPluginOnTrack(tid, idx, 1);
            else
                panel.engine.movePluginOnTrack(tid, idx, 1);
        });
        menu.addSeparator();
        addAction(menu, juce::translate("Remove"), false, true, [isPost](MixerPanel& panel, int tid, int idx)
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

    // Plain left-click on the slot body: arm a potential drag-to-reorder
    // (promoted past the 6px threshold in mouseDrag; a plain click opens the
    // plugin editor on release). The list owns the drag state so the
    // insertion line stays scoped to this list; Ctrl+click never drags.
    if (slotList != nullptr && !event.mods.isCtrlDown())
        slotList->reorderDrag = std::make_unique<InsertSlotList::ReorderDrag>(
            InsertSlotList::ReorderDrag{ pluginIndex, event.getScreenY(), false, -1, -1 });
}

void MixerPanel::InsertSlot::mouseDrag(const juce::MouseEvent& event)
{
    if (slotList == nullptr || slotList->reorderDrag == nullptr
        || slotList->reorderDrag->pluginIndex != pluginIndex)
        return;
    auto& drag = *slotList->reorderDrag;
    if (!drag.moved && std::abs(event.getScreenY() - drag.startScreenY) < 6)
        return; // still a potential click
    drag.moved = true;
    // Screen-space y: events forwarded from the name label carry the label's
    // coordinates, so the target is computed from the cursor's screen
    // position relative to the list.
    slotList->updateReorderTarget(event.getScreenY() - slotList->getScreenY(), pluginIndex);
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    slotList->repaint();
}

void MixerPanel::InsertSlot::mouseUp(const juce::MouseEvent&)
{
    if (slotList == nullptr || slotList->reorderDrag == nullptr
        || slotList->reorderDrag->pluginIndex != pluginIndex)
        return;
    // Reset the cursor and capture everything first: the commit below may
    // trigger a strip rebuild (destroying this slot) on the next timer tick,
    // so all further access goes through the captured ids.
    setMouseCursor(juce::MouseCursor::NormalCursor);
    auto* panel = &owner;
    const int tid = trackId;
    const int idx = pluginIndex;
    const bool isPost = postFader;
    auto drag = *slotList->reorderDrag;
    slotList->reorderDrag.reset();
    slotList->repaint(); // clear the insertion line right away

    if (drag.moved)
    {
        // Commit the reorder (one undo gesture, like the Move Up/Down menu
        // items). The 30 Hz engine sync (chain-change detection) rebuilds
        // this strip with the new order.
        ProjectManager::UndoScope scope(panel->projectManager);
        if (isPost ? panel->engine.reorderPostFaderPluginOnTrack(tid, idx, drag.targetIndex)
                   : panel->engine.reorderPluginOnTrack(tid, idx, drag.targetIndex))
            return;
    }
    else
    {
        // Plain click (the armed drag never moved): open the plugin's editor.
        if (auto* track = panel->engine.getTrack(tid))
        {
            auto* plugin = isPost ? track->getPostFaderPlugin(idx)
                                  : track->getPlugin(idx);
            if (plugin != nullptr)
                panel->showPluginWindow(plugin);
        }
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

    sendLabel.setText(juce::translate("Send"), juce::dontSendNotification);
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
        menu.addItem(juce::PopupMenu::Item(juce::translate("Retarget..."))
                         .setAction([&panel = owner, tid, sidx]
                         {
                             panel.showSendMenu(tid, sidx);
                         }));
        menu.addItem(juce::PopupMenu::Item(juce::translate("Remove Send"))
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

//==============================================================================
// SendSlotList: the send section's drop zone (see the class comment in
// MixerPanel.h)

bool MixerPanel::TrackStrip::SendSlotList::isInterestedInDragSource(
    const juce::DragAndDropTarget::SourceDetails& details)
{
    // Same drag payload as the mixer panel: plugins dragged from the side
    // panel's browser ("PLUGIN:<id>"). Only this section's blank space acts
    // on them - the panel handles drops elsewhere on the strip.
    return UiHelpers::isPluginDrag(details);
}

void MixerPanel::TrackStrip::SendSlotList::itemDropped(
    const juce::DragAndDropTarget::SourceDetails& details)
{
    // Only the BLANK space of the send section creates an FX track: a drop
    // directly on an existing send slot is ignored (its clicks handle
    // retarget/remove - a drop there is most likely a misplaced insert
    // drag). The slots are children of this container, so their bounds are
    // container-local like the drop position.
    for (auto& slot : strip.sendSlots)
        if (slot->getBounds().contains(details.localPosition.x, details.localPosition.y))
            return;

    const auto pluginId = UiHelpers::pluginIdFromDrag(details);
    if (pluginId.isEmpty())
        return;

    // Drop callbacks run on the message thread, where VST3 creation is
    // valid (same precondition as the "+" button path).
    ProjectManager::UndoScope scope(strip.owner.projectManager); // one undo step
    auto plugin = strip.owner.pluginFactory.createPlugin(pluginId);
    if (plugin == nullptr)
        return;

    // One gesture: create the FX track (appended at the end of the track
    // order, named so the type stays visible until renamed), insert the
    // effect into its chain, and route this strip's track into it. The new
    // strip / send slot appear through the panel's 30 Hz sync.
    auto* fxTrack = strip.owner.engine.addTrack(Track::Type::FX);
    if (fxTrack == nullptr)
        return;
    fxTrack->setName("FX " + juce::String(fxTrack->getId()));

    strip.owner.engine.addPluginInstanceToTrack(fxTrack->getId(), std::move(plugin), pluginId);
    strip.owner.engine.addSendToTrack(strip.trackId, fxTrack->getId());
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

MixerPanel::CloseButton::CloseButton()
    : juce::Button("close")
{
}

void MixerPanel::CloseButton::paintButton(juce::Graphics& g, bool isOver, bool isDown)
{
    // Header close button (UiDesign.md §6.6): background-less — only the X
    // cross, accent-coloured on hover/press (no background tint).
    const auto side = jmin(getWidth(), getHeight()) * 0.42f;
    const auto cx = getWidth() * 0.5f, cy = getHeight() * 0.5f;
    g.setColour((isOver || isDown) ? MixotypeLookAndFeel::accentColour
                                   : MixotypeLookAndFeel::textSecondary);
    g.drawLine(cx - side * 0.5f, cy - side * 0.5f, cx + side * 0.5f, cy + side * 0.5f, 1.5f);
    g.drawLine(cx + side * 0.5f, cy - side * 0.5f, cx - side * 0.5f, cy + side * 0.5f, 1.5f);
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
