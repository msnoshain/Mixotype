// The mixer panel: a row of channel strips (one per track) plus the master
// strip. This file holds the panel itself - layout, the 30 Hz engine-state
// loop, the height-drag handle, plugin editor windows, the send menu and the
// plugin drag & drop target. The strips and their slot components live in:
//   - MixerStrips.cpp        — TrackStrip / MasterStrip implementation
//   - MixerStripComponents.cpp — insert/send slots, add buttons, splitter bars
#include "MixerPanel.h"
#include "../Browser/PluginBrowser.h"
#include "../Windows/PluginWindow.h"
#include "../MixotypeLookAndFeel.h"
#include "../Windows/ChromeWindow.h"
#include "../Windows/MessageDialog.h"
#include "../MainContent.h"
#include "../UiHelpers.h"
#include "../../Utils/AppLogger.h"
#include "../../Utils/TrackListSync.h"
#include <algorithm>

MixerPanel::MixerPanel(Engine& e, PluginFactory& pf, ProjectManager& pm)
    : engine(e), pluginFactory(pf), projectManager(pm)
{
    rebuildStrips(); // creates the track strips AND the master strip

    // Header undock button: pops the mixer out of the bottom bar into a
    // floating window (MainContent wires the callback and owns the window).
    undockButton.setTooltip(juce::translate("Undock Mixer"));
    undockButton.onClick = [this]
    {
        if (onUndockRequested != nullptr)
            onUndockRequested();
    };
    addAndMakeVisible(undockButton);

    // Header close button: hides the mixer — the same path as the
    // transport-bar mixer toggle (MainContent wires the callback).
    closeButton.setTooltip(juce::translate("Hide Mixer"));
    closeButton.onClick = [this]
    {
        if (onCloseRequested != nullptr)
            onCloseRequested();
    };
    addAndMakeVisible(closeButton);

    // Track strips scroll horizontally when they overflow the panel; the
    // master strip stays fixed at the right edge (UiDesign.md §6.6).
    stripsViewport.setScrollBarsShown(false, true); // horizontal only
    stripsViewport.setScrollBarThickness(scrollBarThickness);
    stripsViewport.setViewedComponent(&stripsContainer, false);
    addAndMakeVisible(stripsViewport);

    // JUCE delivers mouse events only to the topmost hit-tested component,
    // not to a parent chain: right-clicks on the container's blank area
    // (where no strip is laid out) would otherwise vanish. Forwarding makes
    // this panel the handler for the blank area (right-click = add-track
    // menu) while the strips keep their own handlers. The header stays
    // handler-less, so the menu never pops there.
    stripsContainer.addMouseListener(this, false);

    startTimerHz(30);
}

MixerPanel::~MixerPanel() { stopTimer(); }

void MixerPanel::refreshTexts()
{
    undockButton.setTooltip(juce::translate("Undock Mixer"));
    closeButton.setTooltip(juce::translate("Hide Mixer"));
    repaint(); // the "MIXER" header is drawn in paint(); strips refresh themselves
}

void MixerPanel::paint(juce::Graphics& g)
{
    // Mixer header (prototype .mixer-header): 24px, 12px monospace SemiBold
    // secondary colour + bottom divider.
    g.fillAll(MixotypeLookAndFeel::panelColour);
    g.setColour(MixotypeLookAndFeel::textSecondary);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::labelFontSize, juce::Font::bold));
    // The text rect ends where the header's two buttons start (close + undock,
    // right-aligned with the same 4px margins).
    const int headerButtonRowW = 2 * (undockButtonSize + MixotypeLookAndFeel::space1);
    g.drawText(juce::translate("MIXER"), juce::Rectangle<int>(MixotypeLookAndFeel::space3, 4,
                                                              getWidth() - headerButtonRowW, 16),
               juce::Justification::centredLeft);
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(0, 23, getWidth(), 1);

    // Master boundary (UiDesign.md §6.6): the divider between the scrollable
    // track area and the fixed master strip. Drawn only when the scrolled
    // content actually reaches the viewport's right edge — few strips, or
    // scrolled fully to the end; while scrolled mid-way the last strip is far
    // off-screen and there is no line. (The dividers between adjacent track
    // strips are painted by the strips container, which owns their layout.)
    if (!strips.empty())
    {
        const int viewportRight = stripsViewport.getRight();
        if (stripsViewport.getX() + stripsContainer.getWidth() - viewportRight <= 8)
        {
            g.setColour(MixotypeLookAndFeel::dividerColour);
            g.fillRect(viewportRight, 24, 1, stripsViewport.getHeight());
        }
    }

    // Hover hint on the top drag handle (prototype
    // .mixer-resize-handle:hover accent-muted)
    if (isMouseOver())
    {
        g.setColour(MixotypeLookAndFeel::accentMuted(0.35f));
        g.fillRect(0, 0, getWidth(), 3);
    }
}

void MixerPanel::resized()
{
    // Track strips are fixed width, never stretched (UiDesign.md
    // §6.6: blank space on the right); the master sits fixed on the right.
    auto area = getLocalBounds();
    area.removeFromTop(24);

    // Header close / undock buttons: right-aligned in the 24px header row —
    // close at the right edge, undock to its left (UiDesign.md §5.13c/§6.6).
    closeButton.setBounds(getWidth() - undockButtonSize - MixotypeLookAndFeel::space1,
                          2, undockButtonSize, undockButtonSize);
    undockButton.setBounds(closeButton.getX() - undockButtonSize - MixotypeLookAndFeel::space1,
                           2, undockButtonSize, undockButtonSize);

    // Master strip fixed at the right edge; the track strips scroll in the
    // remaining space (UiDesign.md §6.6).
    const int stripWidth = 94; // fixed strip width (UiDesign.md §6.6)
    masterStrip->setBounds(area.removeFromRight(stripWidth).reduced(2));
    stripsViewport.setBounds(area);
    layoutStrips();
}

void MixerPanel::layoutStrips()
{
    const int stripWidth = 94; // fixed strip width (UiDesign.md §6.6)
    const int totalStripWidth = (int) strips.size() * stripWidth;

    // Container width: the visible width, or the strips' total width when
    // they overflow (the viewport then shows its horizontal scrollbar).
    const int contentW = jmax(stripsViewport.getWidth(), totalStripWidth);
    // Reserve the scrollbar row up-front — the viewport shrinks its visible
    // area by the scrollbar thickness when the content overflows, and the
    // strips must fill exactly the visible height (a taller container would
    // be clipped at the bottom, with no vertical scrolling).
    const bool overflow = totalStripWidth > stripsViewport.getWidth();
    // jmax guards the pre-layout state (the panel has no size yet while the
    // strips are first built in the constructor).
    const int contentH = jmax(0, stripsViewport.getHeight() - (overflow ? scrollBarThickness : 0));

    stripsContainer.setBounds(0, 0, contentW, contentH);
    auto stripArea = stripsContainer.getLocalBounds();
    for (auto& strip : strips)
        strip->setBounds(stripArea.removeFromLeft(stripWidth).reduced(2));
}

void MixerPanel::StripsContainer::paint(juce::Graphics& g)
{
    // 1px dividers between adjacent track strips (UiDesign.md §6.6): each
    // strip is laid out with a 2px margin, so a line centred in the 4px gap
    // separates neighbouring channels; blank space (few tracks) gets no line.
    // The master boundary is drawn by MixerPanel::paint — the master strip
    // lives outside this container, and the line depends on the scroll state.
    g.setColour(MixotypeLookAndFeel::dividerColour);
    for (int i = 0; i + 1 < getNumChildComponents(); ++i)
    {
        const auto& left = *getChildComponent(i);
        const auto& right = *getChildComponent(i + 1);
        if (right.getX() - left.getRight() > 8)
            continue;
        g.fillRect((left.getRight() + right.getX()) / 2, 0, 1, left.getHeight());
    }
}

void MixerPanel::mouseDown(const juce::MouseEvent& event)
{
    // Right-click on the strips' blank area - the container background, where
    // no strip is laid out - pops the same add-track menu as the track list.
    // Only clicks whose target is the container itself (reached through the
    // listener registered in the constructor) count: the header and the
    // strips handle their own clicks, so the menu never pops there.
    if (event.mods.isRightButtonDown())
    {
        if (event.eventComponent == &stripsContainer)
        {
            // Menu content + track creation shared with the track list blank
            // area (UiHelpers::showAddTrackMenu) so both stay in sync; this
            // panel only rebuilds its strips (the 30 Hz sync loop would pick
            // the new track up on its own - rebuilding now is just instant
            // feedback).
            UiHelpers::showAddTrackMenu(engine, projectManager, event,
                                        [this](Track* track)
            {
                if (track != nullptr)
                    rebuildStrips();
            });
        }
        return;
    }

    // The drag state is a projection of THIS press: any press outside the top
    // border cancels a leftover flag (a previous press there had no mouseUp
    // to clear it - without this, an interior press would immediately resize
    // the panel on drag). 6px hit area (the prototype's
    // .mixer-resize-handle is 6px tall). Only presses on the panel itself
    // count - container presses arrive through the listener with
    // container-local coordinates, which must not drive the panel's border.
    isDraggingTopEdge = (event.eventComponent == this && event.position.y < 6);
    if (isDraggingTopEdge)
    {
        dragStartY = event.getScreenPosition().y;
        dragStartHeight = mixerHeight;
    }
}

void MixerPanel::mouseDrag(const juce::MouseEvent& event)
{
    if (isDraggingTopEdge)
    {
        int deltaY = dragStartY - event.getScreenPosition().y;
        int newHeight = juce::jlimit(minMixerHeight, maxMixerHeight, dragStartHeight + deltaY);
        setMixerHeight(newHeight);
    }
}

void MixerPanel::mouseUp(const juce::MouseEvent&)
{
    isDraggingTopEdge = false;
}

void MixerPanel::mouseMove(const juce::MouseEvent& event)
{
    if (event.position.y < 6)
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    else
        setMouseCursor(juce::MouseCursor::NormalCursor);
    repaint(); // refresh the top drag handle's hover hint
}

void MixerPanel::setMixerHeight(int newHeight)
{
    mixerHeight = juce::jlimit(minMixerHeight, maxMixerHeight, newHeight);
    if (auto* parent = getParentComponent())
        parent->resized();
}

int MixerPanel::getMixerHeight() const
{
    return mixerHeight;
}

void MixerPanel::setHeaderButtonsVisible(bool visible)
{
    undockButton.setVisible(visible);
    closeButton.setVisible(visible);
}

void MixerPanel::setSelectedTrack(int trackId)
{
    setSelectedTracks({ trackId });
    // The selection can arrive from the track list or the arrangement view,
    // where this strip may be scrolled out of the viewport: jump the
    // horizontal scroller to it (UiDesign.md §6.6).
    scrollStripIntoView(trackId);
}

void MixerPanel::setSelectedTracks(const std::vector<int>& ids)
{
    if (ids == selectedTracks)
        return; // nothing changed (30 Hz sync: no repaint churn)
    selectedTracks = ids;
    selectedTrackId = selectedTracks.empty() ? -1 : selectedTracks.back();
    // Only the strips draw the highlight; repaint them directly (a parent
    // repaint does not reliably reach children inside the viewport).
    for (auto& strip : strips)
        strip->repaint();

    // The primary track's strip may be scrolled out of the horizontal
    // viewport (the selection arrived from the track list / arrangement
    // view): jump the scroller to it (UiDesign.md §6.6).
    scrollStripIntoView(selectedTrackId);
}

bool MixerPanel::isTrackSelected(int trackId) const
{
    return std::find(selectedTracks.begin(), selectedTracks.end(), trackId)
           != selectedTracks.end();
}

void MixerPanel::scrollStripIntoView(int trackId)
{
    TrackStrip* strip = nullptr;
    for (auto& s : strips)
        if (s->trackId == trackId)
        {
            strip = s.get();
            break;
        }
    if (strip == nullptr)
        return;

    // The strip's bounds are in the container's coordinates (the container
    // is the viewport's content); the visible x-range is the viewport
    // position + width.
    const auto rect = strip->getBounds();
    const int vpX = stripsViewport.getViewPositionX();
    const int vpW = stripsViewport.getViewWidth();
    if (rect.getX() >= vpX && rect.getRight() <= vpX + vpW)
        return; // already fully visible

    // Scroll the smallest amount that makes the strip fully visible (left
    // edge when the strip sits left of the view, right edge when it sits
    // right; a strip wider than the viewport aligns its left edge).
    const int newX = rect.getWidth() <= vpW
                         ? (rect.getX() < vpX ? rect.getX() : rect.getRight() - vpW)
                         : rect.getX();
    stripsViewport.setViewPosition(newX, stripsViewport.getViewPositionY());
}

void MixerPanel::timerCallback()
{
    // Skip the per-tick sync while a window drag runs in the message loop:
    // this tick work is what made OS-driven window drags stutter.
    if (ChromeWindow::isAnyWindowBeingDragged())
        return;

    const auto tracks = engine.getAllTracks();
    if (trackListChanged(tracks, strips,
                         [](const Track* t) { return t->getId(); },
                         [](const auto& strip) { return strip->trackId; }))
        rebuildStrips();

    bool needsStripRebuild = false;
    for (auto& strip : strips)
    {
        strip->updateFromTrack();
        strip->updateMeter();
        needsStripRebuild |= strip->needsRebuild;
    }
    masterStrip->refreshFromEngine();
    masterStrip->updateMeter();
    needsStripRebuild |= masterStrip->needsRebuild;

    // Track plugin-window lifetime against every live instance: pre-fader and
    // post-fader chains, plus the master bus (a Track like any other).
    juce::Array<juce::AudioProcessor*> liveInstances;
    for (auto* track : engine.getAllTracksIncludingMaster())
    {
        for (int i = 0; i < track->getNumPlugins(); ++i)
            if (auto* plugin = track->getPlugin(i))
                liveInstances.add(plugin);
        for (int i = 0; i < track->getNumPostFaderPlugins(); ++i)
            if (auto* plugin = track->getPostFaderPlugin(i))
                liveInstances.add(plugin);
    }

    for (auto it = pluginWindows.begin(); it != pluginWindows.end();)
    {
        if (!liveInstances.contains(it->first))
            it = pluginWindows.erase(it);
        else
            ++it;
    }

    // Rebuild only AFTER the loop: strips signal layout drift via
    // needsRebuild, and rebuilding here (outside the iteration) avoids
    // destroying a strip while updateFromTrack is still executing on it.
    if (needsStripRebuild)
        rebuildStrips();

    repaint();
}

void MixerPanel::rebuildStrips()
{
    strips.clear();
    for (auto* track : engine.getAllTracks())
    {
        auto strip = std::make_unique<TrackStrip>(track->getId(), *this);
        stripsContainer.addAndMakeVisible(strip.get());
        strips.push_back(std::move(strip));
    }
    // The master strip is rebuilt too (its chains may have changed); it is a
    // member, so rebuild in place rather than recreate.
    masterStrip = std::make_unique<MasterStrip>(*this);
    addAndMakeVisible(masterStrip.get());
    resized();
}

void MixerPanel::refreshStripLayouts()
{
    for (auto& strip : strips)
        strip->resized();
    if (masterStrip != nullptr)
        masterStrip->resized();
}

MixerPanel::StripHeightBudget MixerPanel::computeStripHeightBudget(int availableH,
                                                                    int userInsertH,
                                                                    int userFaderH)
{
    // Shared by both strip types (UiDesign.md §6.6): the fader keeps its
    // minimum at any panel height, then pan/mutes/labels/splitters are fixed,
    // and the insert + send/post lists split the remainder (the send/post
    // list defaults to at most 2 visible rows; the insert list takes the
    // rest). User-dragged splitter values override the automatic split.
    static constexpr int minFaderHeight = 130;
    static constexpr int maxPostVisibleRows = 2;
    static constexpr int maxListRows = 5 + maxPostVisibleRows; // visible rows cap

    StripHeightBudget b;
    // The pan value readout is a fixed row like pan and mutes (the fader
    // readout lives inside the fader area's bottom edge, see the strips'
    // resized); reserving it here keeps the fader's minimum at any height.
    const int fixedBetween = panHeight + mutesHeight + labelHeight
                             + 2 * MixerPanel::splitterThickness
                             + MixerPanel::readoutHeight;
    const int maxListH = maxListRows * rowPitch;

    // faderHigh keeps jlimit's range valid even on very short strips.
    const int faderHigh = juce::jmax(minFaderHeight, availableH - fixedBetween);
    if (userFaderH >= 0)
        b.faderHeight = juce::jlimit(minFaderHeight, faderHigh, userFaderH);
    else
        b.faderHeight = juce::jlimit(minFaderHeight, faderHigh,
                                     availableH - fixedBetween - maxListH);

    b.listTotalH = juce::jmax(0, availableH - fixedBetween - b.faderHeight);

    if (userInsertH >= 0)
    {
        b.insertViewH = juce::jlimit(0, b.listTotalH, userInsertH);
        b.postViewH = b.listTotalH - b.insertViewH;
    }
    else
    {
        b.postViewH = juce::jmin(maxPostVisibleRows * rowPitch, b.listTotalH);
        b.insertViewH = b.listTotalH - b.postViewH;
    }
    return b;
}

void MixerPanel::startSplitterDrag(int insertViewH, int faderViewH, bool isInsertSplitter,
                                   const juce::MouseEvent& e)
{
    draggingSplitter = true;
    dragIsInsertSplitter = isInsertSplitter;
    splitterDragStartY = e.getScreenPosition().y;
    splitterDragStartInsertH = insertViewH;
    splitterDragStartFaderH = faderViewH;
}

void MixerPanel::dragSplitter(bool isInsertSplitter, const juce::MouseEvent& e)
{
    if (!draggingSplitter || isInsertSplitter != dragIsInsertSplitter)
        return;

    const int deltaY = e.getScreenPosition().y - splitterDragStartY;
    if (isInsertSplitter)
    {
        // Redistribute between the insert and send/post viewports only
        // (shared across all strips, so the channels stay aligned).
        userInsertH = splitterDragStartInsertH + deltaY;
    }
    else
    {
        // Move height between the send/post viewport and the fader below;
        // dragging down shrinks the fader. resized() clamps both to the
        // strip's current budget.
        userFaderH = splitterDragStartFaderH - deltaY;
    }
    // Relayout every strip (the heights are shared) without rebuilding the
    // strip components - rebuilding would destroy the SplitterBar that is
    // currently receiving this mouse event.
    refreshStripLayouts();
}

void MixerPanel::endSplitterDrag()
{
    draggingSplitter = false;
}

void MixerPanel::showPluginWindow(juce::AudioProcessor* plugin)
{
    if (plugin == nullptr)
        return;

    auto it = pluginWindows.find(plugin);
    if (it != pluginWindows.end())
    {
        // Bring the editor window to the front and give it focus (a real
        // top-level window; re-opening an editor focuses it, as in any DAW).
        it->second->toFront(true);
        return;
    }

    // Singleton rule (UiDesign.md §5.13b): at most one unpinned editor at a
    // time — opening an editor for another plugin closes the previously open
    // unpinned windows. Pinned windows (pin button active) stay open so
    // several editors can be compared side by side.
    for (auto other = pluginWindows.begin(); other != pluginWindows.end();)
    {
        if (other->second->isPinned())
        {
            ++other;
        }
        else
        {
            // Erasing destroys the window; ~PluginWindow releases the editor.
            other = pluginWindows.erase(other);
        }
    }

    // The editor is a real top-level window (UiDesign.md §5.13b); keys it does
    // not accept are forwarded to the main window's content (this mixer
    // panel's parent) so the global shortcuts keep working.
    auto* mainContent = getParentComponent();
    if (mainContent == nullptr)
        mainContent = this; // never happens while the main window is up
    auto window = std::make_unique<PluginWindow>(
        *plugin, static_cast<MainContent&>(*mainContent),
        [this, plugin]
        {
            pluginWindows.erase(plugin);
        });
    pluginWindows[plugin] = std::move(window);
}

void MixerPanel::copyPluginParameters(int trackId, int pluginIndex, bool postFader)
{
    auto* track = engine.getTrack(trackId);
    if (track == nullptr)
        return;
    auto* plugin = postFader ? track->getPostFaderPlugin(pluginIndex)
                             : track->getPlugin(pluginIndex);
    if (plugin == nullptr)
        return; // still loading (deferred instantiation): no params to read

    auto clip = std::make_unique<PluginParamClipboard>();
    clip->pluginId = postFader ? track->getPostFaderPluginId(pluginIndex)
                               : track->getPluginId(pluginIndex);
    const auto& parameters = plugin->getParameters();
    clip->values.reserve(parameters.size());
    for (auto* parameter : parameters)
        clip->values.push_back(parameter->getValue());
    pluginParamClipboard = std::move(clip);
}

void MixerPanel::pastePluginParameters(int trackId, int pluginIndex, bool postFader)
{
    // Also re-checked here, not just in the menu's enabled state: the
    // clipboard or the target can change while the menu is open.
    if (!canPastePluginParameters(trackId, pluginIndex, postFader))
        return;

    auto* track = engine.getTrack(trackId);
    auto* plugin = postFader ? track->getPostFaderPlugin(pluginIndex)
                             : track->getPlugin(pluginIndex);
    const auto& parameters = plugin->getParameters();
    const int count = juce::jmin(parameters.size(),
                                 static_cast<int>(pluginParamClipboard->values.size()));
    for (int i = 0; i < count; ++i)
        // setValueNotifyingHost (not plain setValue): also sends the change
        // to the parameter listeners, so an open editor reflects the paste.
        parameters[i]->setValueNotifyingHost(pluginParamClipboard->values[i]);
}

bool MixerPanel::canPastePluginParameters(int trackId, int pluginIndex, bool postFader)
{
    if (pluginParamClipboard == nullptr)
        return false;
    auto* track = engine.getTrack(trackId);
    if (track == nullptr)
        return false;
    const auto targetId = postFader ? track->getPostFaderPluginId(pluginIndex)
                                    : track->getPluginId(pluginIndex);
    if (targetId != pluginParamClipboard->pluginId)
        return false;
    auto* plugin = postFader ? track->getPostFaderPlugin(pluginIndex)
                             : track->getPlugin(pluginIndex);
    return plugin != nullptr; // a still-loading skeleton cannot receive values
}

void MixerPanel::showPluginBrowserFor(int trackId, const juce::Rectangle<int>& anchorBounds,
                                      bool postFader)
{
    // The "+" button pops the plugin browser so the user can search / browse
    // by vendor or type and add a plugin to the requested chain. Existing
    // plugins are managed via the right-click menu on their insert slot
    // (bypass, editor, reorder, remove), so the popup only deals with adding.
    auto browser = std::make_unique<PluginBrowser>(pluginFactory);
    browser->setSize(PluginBrowser::preferredWidth, 380);
    browser->onPluginSelected = [&panel = *this, trackId, postFader](const juce::PluginDescription& desc)
    {
        const auto id = desc.createIdentifierString();

        // Plugin instances MUST be created on the message thread: JUCE's VST3
        // initialisation is only valid there (see VST3PluginFormatImpl.h). The
        // CallOutBox callback runs on the message thread, so we are safe (the
        // browser also guarantees the description outlives this callback).
        ProjectManager::UndoScope scope(panel.projectManager);
        auto plugin = panel.pluginFactory.createPlugin(id);
        if (plugin == nullptr)
        {
            MessageDialog::showWarning(juce::translate("Plugin load failed"),
                                       juce::translate("Could not load plugin:\n{1}")
                                           .replace("{1}", id));
            return;
        }

        const int newIndex = postFader
            ? panel.engine.addPostFaderPluginToTrack(trackId, std::move(plugin), id)
            : panel.engine.addPluginInstanceToTrack(trackId, std::move(plugin), id);
        if (newIndex >= 0)
        {
            if (auto* t = panel.engine.getTrack(trackId))
            {
                auto* instance = postFader ? t->getPostFaderPlugin(newIndex)
                                           : t->getPlugin(newIndex);
                panel.showPluginWindow(instance);
            }
        }
    };

    juce::CallOutBox::launchAsynchronously(std::move(browser), anchorBounds, nullptr);
}

//==============================================================================

void MixerPanel::showSendMenu(int trackId, int sendIndex)
{
    auto* track = engine.getTrack(trackId);
    if (track == nullptr)
        return;

    // Destination list: <None> / Master / group & FX tracks, minus the
    // track's own output target (a send there would double the signal into
    // one bus) and the track itself (the engine rejects self-sends; listing
    // them would only add dead menu entries).
    const int outputTarget = track->getOutputTarget();
    const auto sendTargets = track->getSendTargets();
    const int currentTarget = (sendIndex >= 0 && sendIndex < (int) sendTargets.size())
                              ? sendTargets[sendIndex] : -99;

    juce::PopupMenu menu;
    std::vector<int> targets;
    menu.addItem(juce::PopupMenu::Item(juce::translate("<None>")).setID(1));
    targets.push_back(-2); // sentinel: cancel on add, remove on edit
    if (outputTarget != -1)
    {
        menu.addItem(juce::PopupMenu::Item(juce::translate("Master")).setID(2)
                         .setTicked(currentTarget == -1));
        targets.push_back(-1);
    }
    for (auto* t : engine.getAllTracks())
    {
        if (t->getType() != Track::Type::Group && t->getType() != Track::Type::FX)
            continue;
        if (t->getId() == outputTarget || t->getId() == trackId)
            continue;
        menu.addItem(juce::PopupMenu::Item(t->getName()).setID((int) targets.size() + 1)
                         .setTicked(t->getId() == currentTarget));
        targets.push_back(t->getId());
    }

    menu.showMenuAsync(juce::PopupMenu::Options(),
                       [this, trackId, sendIndex, targets](int result)
    {
        if (result == 0)
            return;

        ProjectManager::UndoScope scope(projectManager);
        if (result == 1) // <None>: cancel an add, remove an existing send
        {
            if (sendIndex >= 0)
                engine.removeSendFromTrack(trackId, sendIndex);
            return;
        }

        const int target = targets[result - 1];
        if (sendIndex < 0)
            engine.addSendToTrack(trackId, target);
        else
            engine.setSendTargetOnTrack(trackId, sendIndex, target);
    });
}

//==============================================================================
// DragAndDropTarget: plugins dragged from the side panel's plugin browser
// ("PLUGIN:<id>") are added to the strip the drop landed on.

bool MixerPanel::isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails)
{
    return UiHelpers::isPluginDrag(dragSourceDetails);
}

void MixerPanel::itemDragEnter(const juce::DragAndDropTarget::SourceDetails&) {}
void MixerPanel::itemDragExit(const juce::DragAndDropTarget::SourceDetails&) {}

void MixerPanel::itemDropped(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails)
{
    const auto& dropPosition = dragSourceDetails.localPosition;

    // Drops land on a track strip or the master strip. The chain lists
    // (INSERT on track strips, PRE/POST on the master) handle drops on their
    // own slots and blank space through InsertSlotList; this handler covers
    // the strips' remaining areas (section label rows, M/S, fader, name
    // area) and routes them to the pre-fader chain — except on the master
    // strip, where a drop on the POST-FADER section goes to the post-fader
    // chain.
    int targetTrackId = -1;
    bool postFader = false;
    for (auto& strip : strips)
    {
        // The strips live inside the scrolled viewport: map each strip's
        // bounds into this panel's coordinates before the hit test.
        const auto stripPanelBounds = strip->getBounds().withPosition(
            getLocalPoint(strip.get(), juce::Point<int>(0, 0)));
        if (stripPanelBounds.contains(dropPosition.x, dropPosition.y))
        {
            targetTrackId = strip->trackId;
            break;
        }
    }
    if (targetTrackId < 0 && masterStrip != nullptr
        && masterStrip->getBounds().contains(dropPosition.x, dropPosition.y))
    {
        targetTrackId = Engine::masterTrackId;
        const auto localInMaster = masterStrip->getLocalPoint(this, dropPosition);
        postFader = masterStrip->getPostFaderArea().contains(localInMaster);
    }
    if (targetTrackId < 0)
        return;

    const auto pluginId = UiHelpers::pluginIdFromDrag(dragSourceDetails);
    if (pluginId.isEmpty())
        return;

    // Plugin instances MUST be created on the message thread (VST3
    // requirement); the drop callback runs there, so we are safe.
    ProjectManager::UndoScope scope(projectManager);
    auto plugin = pluginFactory.createPlugin(pluginId);
    if (plugin == nullptr)
        return;

    MIXO_LOG("mixer: plugin dropped on track " << targetTrackId
             << (postFader ? " post-fader" : " pre-fader") << ": " << pluginId);
    if (postFader)
        engine.addPostFaderPluginToTrack(targetTrackId, std::move(plugin), pluginId);
    else
        engine.addPluginInstanceToTrack(targetTrackId, std::move(plugin), pluginId);
}
