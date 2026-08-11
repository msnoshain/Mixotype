#include "TrackPanel.h"
#include "../Arrangement/ArrangementView.h"
#include "../Arrangement/AutomationParamPicker.h"
#include "ColorPicker.h"
#include "../Windows/ChromeWindow.h"
#include "../Windows/MessageDialog.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"
#include "../../Utils/TrackListSync.h"

TrackPanel::TrackPanel(Engine& e, ProjectManager& pm) : engine(e), projectManager(pm)
{
    // Rows live in rowsHost (below the header) which is buffered so rows
    // scrolling out of it — up into the header or past the bottom — are
    // clipped. The panel itself must NOT be buffered: buffering it would
    // clip any child drawn outside its bounds, including the colour picker
    // CallOutBox that TrackRow launches.
    addAndMakeVisible(rowsHost);
    rowsHost.setBufferedToImage(true);
    // JUCE delivers mouse events only to the topmost hit-tested component,
    // not to its parent chain: clicks on the list background would otherwise
    // land on rowsHost (which has no handlers) and vanish. Forwarding makes
    // this panel the handler for background clicks (right-click = add-track
    // menu) while rows keep their own handlers.
    rowsHost.addMouseListener(this, false);

    rebuildRows();
    // 30 Hz: matches the arrangement view's tick so the rows stay glued to
    // their lanes while scrolling.
    startTimerHz(30);
}

TrackPanel::~TrackPanel() { stopTimer(); }

//==============================================================================
// Automation-curve deletion window: a multi-select list of the track's
// enabled automation params; the user deletes any subset in one action.
// Display names are resolved once at open time (no raw Track* is held), so
// the window is safe even if the track is deleted while it is open.

namespace
{
    // One list row = {paramId, display name}; names are pre-resolved so the
    // model never dereferences a track pointer.
    struct AutomationParamRow
    {
        juce::String paramId;
        juce::String displayName;
    };

    std::vector<AutomationParamRow> buildAutomationParamRows(
        int trackId, Engine& engine, const std::vector<juce::String>& paramIds)
    {
        std::vector<AutomationParamRow> rows;
        rows.reserve(paramIds.size());
        auto* track = engine.getTrack(trackId);
        for (const auto& id : paramIds)
        {
            juce::String name = id;
            if (track != nullptr)
                name = automationParamDisplayName(engine, *track, id);
            rows.push_back({id, name});
        }
        return rows;
    }

    // Content background of the delete window: elevated colour (UiDesign.md
    // §2.1 --bg-elevated is the dialog/popup layer).
    class DeleteWindowPanel : public juce::Component
    {
    public:
        void paint(juce::Graphics& g) override
        {
            g.fillAll(MixotypeLookAndFeel::elevatedColour);
        }
    };
}

class AutomationDeleteWindow : public ChromeWindow
{
public:
    AutomationDeleteWindow(int trackId_, Engine& engine_, ProjectManager& pm,
                           const std::vector<juce::String>& paramIds,
                           std::function<void()> onClose)
        : ChromeWindow("Delete Automation Curves", false),
          trackId(trackId_), engine(engine_), projectManager(pm),
          onCloseCb(std::move(onClose)),
          model(buildAutomationParamRows(trackId_, engine_, paramIds))
    {
        // Content area is 492px tall: the window is 320x520 total (UiDesign.md
        // §8.5) minus the 26px title bar and 1px borders, so the list must
        // leave room for the button row below it.
        // NOTE: setContentOwned(..., true) resizes the window to the content
        // component's CURRENT size, so the panel must be sized BEFORE it is
        // set (a 0x0 panel would collapse the window); the setSize after
        // setContentOwned is a belt-and-braces override.
        auto* panel = new DeleteWindowPanel();
        panel->setSize(320, 492);

        auto* hint = new juce::Label({}, "Select the automation curves to delete:");
        hint->setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
        hint->setJustificationType(juce::Justification::centredLeft);
        hint->setBounds(8, 8, 304, 20);
        panel->addAndMakeVisible(hint);

        listBox.setModel(&model);
        listBox.setMultipleSelectionEnabled(true);
        listBox.setClickingTogglesRowSelection(true);
        listBox.setRowHeight(24);
        listBox.setColour(juce::ListBox::backgroundColourId, MixotypeLookAndFeel::panelColour);
        listBox.setColour(juce::ListBox::textColourId, MixotypeLookAndFeel::textColour);
        listBox.setBounds(8, 32, 304, 410);
        panel->addAndMakeVisible(listBox);

        deleteBtn.setBounds(8, 452, 140, 26);
        deleteBtn.onClick = [this] { deleteSelected(); };
        panel->addAndMakeVisible(deleteBtn);

        closeBtn.setBounds(156, 452, 70, 26);
        closeBtn.onClick = [this] { dismiss(); };
        panel->addAndMakeVisible(closeBtn);

        setContentOwned(panel, true);
        // Re-assert the size after the content is attached (see the note
        // above: resize-to-fit may have adjusted it against the content).
        setSize(320, 520);
        centreWithSize(320, 520);
        setVisible(true);
    }

    void closeButtonPressed() override { dismiss(); }

private:
    class ParamsModel : public juce::ListBoxModel
    {
    public:
        explicit ParamsModel(std::vector<AutomationParamRow> rows) : rows(std::move(rows)) {}
        int getNumRows() override { return static_cast<int>(rows.size()); }
        void paintListBoxItem(int row, juce::Graphics& g, int width, int height,
                              bool rowIsSelected) override
        {
            if (rowIsSelected)
            {
                g.setColour(MixotypeLookAndFeel::accentColour.withAlpha(0.3f));
                g.fillRect(0, 0, width, height);
            }
            g.setColour(MixotypeLookAndFeel::textColour);
            g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
            g.drawText(rows[row].displayName, 6, 0, width - 12, height,
                       juce::Justification::centredLeft);
        }
        const std::vector<AutomationParamRow>& getRows() const { return rows; }
    private:
        std::vector<AutomationParamRow> rows;
    };

    void deleteSelected()
    {
        const auto selected = listBox.getSelectedRows();
        if (selected.isEmpty())
            return;

        // The track may have been deleted while this window was open; its
        // curves are already gone with it, so there is nothing to clear.
        auto* track = engine.getTrack(trackId);
        if (track == nullptr)
        {
            dismiss();
            return;
        }

        ProjectManager::UndoScope scope(projectManager);
        const auto& rows = model.getRows();
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            if (!selected.contains(i))
                continue;
            // Curve data via the audio-thread queue (playback-safe); the
            // enabled/selected state follows on the control side.
            UiHelpers::clearAutomationCurve(engine, trackId, rows[i].paramId);
        }
        dismiss();
    }

    void dismiss()
    {
        if (onCloseCb != nullptr)
        {
            const auto cb = onCloseCb;
            onCloseCb = nullptr;
            // Defer the owner's cleanup (which deletes this window) so this
            // callback can return first.
            juce::MessageManager::callAsync(cb);
        }
        setVisible(false);
    }

    int trackId;
    Engine& engine;
    ProjectManager& projectManager;
    std::function<void()> onCloseCb;
    ParamsModel model;   // member: must outlive the ListBox that references it
    juce::ListBox listBox;
    juce::TextButton deleteBtn{"Delete Selected"};
    juce::TextButton closeBtn{"Close"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AutomationDeleteWindow)
};

void TrackPanel::showAutomationDeleteWindow(int trackId)
{
    auto* track = engine.getTrack(trackId);
    if (track == nullptr)
        return;

    const auto params = track->getEnabledAutomationParams();
    if (params.empty())
    {
        MessageDialog::showInfo("Delete Automation Curves",
                                "This track has no enabled automation parameters.");
        return;
    }

    automationDeleteWindow = std::make_unique<AutomationDeleteWindow>(
        trackId, engine, projectManager, params,
        [this] { automationDeleteWindow.reset(); });
}

void TrackPanel::paint(juce::Graphics& g)
{
    // Panel header (prototype .track-panel-header): 24px, 12px monospace
    // SemiBold secondary colour, 1px divider at the bottom. The row area
    // starts below the ruler height (30px), aligned with the arrangement
    // view lanes.
    g.fillAll(MixotypeLookAndFeel::panelColour);
    const int headerH = ArrangementView::getRulerHeight();
    g.setColour(MixotypeLookAndFeel::textSecondary);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::labelFontSize, juce::Font::bold));
    g.drawText("TRACKS", juce::Rectangle<int>(MixotypeLookAndFeel::space2,
                                              (headerH - 20) / 2, getWidth() - 16, 20),
               juce::Justification::centredLeft);
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(0, headerH - 1, getWidth(), 1);
}

void TrackPanel::paintOverChildren(juce::Graphics& g)
{
    // Right edge separator drawn over the rows: this panel is a frozen
    // column in front of the arrangement view, not a free-floating list.
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(getWidth() - 1, 0, 1, getHeight());
}

void TrackPanel::mouseDown(const juce::MouseEvent& e)
{
    // Right-click on the list background (anywhere outside a row - the rows
    // handle their own clicks): add-track menu. Left clicks fall through.
    if (!e.mods.isRightButtonDown())
        return;

    // Events on the rows (and their children) propagate up to this panel via
    // the rowsHost listener chain - the row context menu already handles
    // those, so only clicks whose target is this panel or the rows host
    // itself (i.e. the background) pop the add-track menu here.
    if (e.eventComponent != this && e.eventComponent != &rowsHost)
        return;

    // The add-track menu content (items + creation, one undo gesture) is
    // shared with the mixer panel's blank area (UiHelpers::showAddTrackMenu);
    // this panel only follows up by selecting the new track.
    UiHelpers::showAddTrackMenu(engine, projectManager, e, [this](Track* track)
    {
        if (track == nullptr)
            return;

        rebuildRows();
        selectedTrackId = track->getId();
        if (onTrackSelected) onTrackSelected(selectedTrackId);
    });
}

void TrackPanel::resized()
{
    layoutRows();
}

void TrackPanel::layoutRows()
{
    auto area = getLocalBounds();

    const double vScroll = arrangementView != nullptr ? arrangementView->getVerticalScroll() : 0.0;
    const int headerH = arrangementView != nullptr ? arrangementView->getRulerHeight() : 26;

    // The header (drawn by paint) is fixed; rows scroll only inside rowsHost
    // below it, so they can never cover the header.
    rowsHost.setBounds(0, headerH, area.getWidth(), area.getHeight() - headerH);

    const double visibleBottom = (double) rowsHost.getHeight();

    // Rows are absolute positions tracking the lanes (row i ↔ lane i, both
    // in engine order). Each row keeps its full lane height — which may
    // differ per track (border drag in the header, UiDesign.md §6.4) — and
    // the widgets inside stay fixed within the row, only sliding out of view
    // (clipped by rowsHost's buffered image) when the row itself does.
    cachedHeights.resize(rows.size());
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        auto* row = rows[i].get();
        const double laneH = arrangementView != nullptr ? arrangementView->getLaneHeightAt(i) : 100.0;
        const double rowTop = arrangementView != nullptr
            ? arrangementView->getLaneTopAt(i) - vScroll
            : (double) i * 100.0 - vScroll;
        const bool visible = rowTop < visibleBottom && rowTop + laneH > 0.0;
        row->setVisible(visible);
        row->setBounds(0, (int) std::round(rowTop), rowsHost.getWidth(), (int) std::round(laneH));
        cachedHeights[i] = laneH;
    }

    cachedVerticalScroll = vScroll;
}

void TrackPanel::timerCallback()
{
    // Skip the per-tick sync while a window drag runs in the message loop:
    // this tick work is what made OS-driven window drags stutter.
    if (ChromeWindow::isAnyWindowBeingDragged())
        return;

    // Rebuild when the set of track ids changes (not just the count)
    const auto tracks = engine.getAllTracks();
    if (trackListChanged(tracks, rows,
                         [](const Track* t) { return t->getId(); },
                         [](const auto& row) { return row->trackId; }))
        rebuildRows();

    // Re-layout when the arrangement view's vertical scroll moved or any
    // lane height changed (border drag in the header, Ctrl+Shift+wheel zoom)
    // so the rows stay glued to the lanes. Per-lane heights make a single
    // scalar cache insufficient.
    bool layoutChanged = false;
    if (arrangementView != nullptr)
    {
        if (arrangementView->getVerticalScroll() != cachedVerticalScroll)
            layoutChanged = true;
        const int n = juce::jmin((int) cachedHeights.size(), (int) rows.size());
        for (int i = 0; i < n; ++i)
            if (arrangementView->getLaneHeightAt(i) != cachedHeights[i])
            {
                layoutChanged = true;
                break;
            }
    }
    if (layoutChanged)
        layoutRows();

    repaint();
    // Catch row content changes that arrive without an explicit event
    // (undo/redo, project load): repaint() above only redraws the panel
    // itself, not the buffered rows.
    repaintRows();

    // Automation combo: enabled params may change via the picker (or undo /
    // project load) without any event reaching this panel; re-sync at the
    // same tick rate as everything else here.
    for (auto& row : rows)
        row->syncFromTrack();
}

void TrackPanel::rebuildRows()
{
    rows.clear();
    const auto tracks = engine.getAllTracks();
    for (int i = 0; i < (int) tracks.size(); ++i)
    {
        auto row = std::make_unique<TrackRow>(tracks[i]->getId(), *this);
        row->rowIndex = i;
        rowsHost.addAndMakeVisible(row.get());
        rows.push_back(std::move(row));
    }
    resized();
}

//==============================================================================

TrackPanel::TrackRow::TrackRow(int trackId_, TrackPanel& panelOwner)
    : trackId(trackId_), owner(panelOwner)
{
    nameLabel.setText("Track", juce::dontSendNotification);
    nameLabel.setJustificationType(juce::Justification::centredLeft);
    nameLabel.setFont(MixotypeLookAndFeel::uiFont(MixotypeLookAndFeel::fontMd, juce::Font::bold)); // §5.8 track name 14px Medium
    // The label swallows mouse events, so forward its double-clicks to this
    // row (which starts the rename); single clicks are handled by the row's
    // own mouseDown on the colour bar / empty areas.
    nameLabel.addMouseListener(this, false);
    addAndMakeVisible(nameLabel);

    // Automation curve selector: "<None>" is always item 1 (id 1), enabled
    // params follow as ids 2..n (index into cachedParams = id - 2).
    automationCombo.setTooltip("Automation curve shown in the arrangement view (right-click: delete curve)");
    automationCombo.addItem("<None>", 1);
    automationCombo.setSelectedId(1, juce::dontSendNotification);
    automationCombo.onChange = [this] { comboChanged(); };
    // Right-clicks on the combo do not open its popup, so forward them to
    // this row (which shows the delete-curve menu); left-clicks are handled
    // by the combo itself and simply select the row here.
    automationCombo.addMouseListener(this, false);
    addAndMakeVisible(automationCombo);

    // M/S buttons: same toggle semantics as the mixer strip's buttons, and
    // wired to the same engine mute/solo (the 30 Hz sync in syncFromTrack
    // keeps their state a projection of the engine, so changes from either
    // place stay in step).
    muteBtn.setClickingTogglesState(true);
    muteBtn.onClick = [this]
    {
        ProjectManager::UndoScope scope(owner.projectManager);
        if (auto* track = getTrack())
            track->setMute(muteBtn.getToggleState());
    };
    muteBtn.addMouseListener(this, false);
    addAndMakeVisible(muteBtn);

    soloBtn.setClickingTogglesState(true);
    soloBtn.onClick = [this]
    {
        ProjectManager::UndoScope scope(owner.projectManager);
        if (auto* track = getTrack())
            track->setSolo(soloBtn.getToggleState());
    };
    soloBtn.addMouseListener(this, false);
    addAndMakeVisible(soloBtn);

    addAutomationBtn.setTooltip("Add automation parameter");
    addAutomationBtn.onClick = [this] { showParamPicker(); };
    // Buttons swallow their own mouse events, so right-clicks on them would
    // never reach the row's context menu; forward them (left-clicks still
    // activate the buttons - the forwarded events only select the row).
    addAutomationBtn.addMouseListener(this, false);
    addAndMakeVisible(addAutomationBtn);
}

void TrackPanel::TrackRow::deleteTrack()
{
    ProjectManager::UndoScope scope(owner.projectManager);
    owner.engine.removeTrack(trackId);
}

TrackPanel::TrackRow::~TrackRow()
{
    // Detach the mouse listeners before this row dies (the widgets are
    // members, destroyed after the destructor body).
    nameLabel.removeMouseListener(this);
    muteBtn.removeMouseListener(this);
    soloBtn.removeMouseListener(this);
    automationCombo.removeMouseListener(this);
    addAutomationBtn.removeMouseListener(this);
}

Track* TrackPanel::TrackRow::getTrack() const
{
    return owner.engine.getTrack(trackId);
}

void TrackPanel::TrackRow::paint(juce::Graphics& g)
{
    auto* track = getTrack();
    if (track == nullptr)
        return;

    // Row background (prototype .track-row): panel colour + bottom divider;
    // the selected row gets accent-muted.
    g.fillAll(MixotypeLookAndFeel::panelColour);
    if (trackId == owner.selectedTrackId)
    {
        g.setColour(MixotypeLookAndFeel::accentMuted());
        g.fillRect(getLocalBounds());
    }
    if (track->isMuted())
    {
        // Muted track: dimmed overall. Visual only - the engine state stays
        // the single source of truth; no independent copy is held here.
        g.setColour(juce::Colours::black.withAlpha(0.3f));
        g.fillRect(getLocalBounds());
    }
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);

    // Colour bar on the left edge (clicking it picks a new colour)
    g.setColour(track->getColors().base);
    g.fillRect(getLocalBounds().removeFromLeft(colourBarWidth));
}

void TrackPanel::TrackRow::resized()
{
    // Progressive-disclosure header (UiDesign.md §6.4): the controls stack
    // at the top of the row — name row, M/S row (32×24 toggles, the mixer's
    // §5.2 size), automation combo row (combo + compact "+" add button) —
    // with 8px gaps, all left-aligned at the same 4px inset. The gates are
    // checked against the FULL row height (before any row is removed). The
    // track name never hides: the combo row disappears below 92px, the M/S
    // row below 60px, and the minimum row height is the name row itself
    // (28px), so the widgets can never overlap at any lane height.
    auto area = getLocalBounds();
    area.removeFromLeft(colourBarHitZone);

    const bool showMs = area.getHeight() >= minMSHeight;
    const bool showCombo = area.getHeight() >= minFullHeight;

    // Name row: a 28px block — 4px top margin, then the 24px text box (the
    // text would otherwise hug the row's top edge); full width, 4px inset
    // each side (left edge of the colour-bar hit zone).
    auto nameRow = area.removeFromTop(nameRowHeight);
    nameLabel.setBounds(nameRow.reduced(MixotypeLookAndFeel::space1, 0)
                            .removeFromTop(nameTextHeight));

    // M/S row: 32×24 toggles (UiDesign.md §5.2, same size as the mixer
    // strips' buttons), left-aligned with an 8px gap between them. Hidden
    // below 60px — the mixer strips still control mute/solo there.
    if (showMs)
    {
        area.removeFromTop(MixotypeLookAndFeel::space2);
        auto msRow = area.removeFromTop(msRowHeight);
        auto msArea = msRow.reduced(MixotypeLookAndFeel::space1, 0);
        muteBtn.setBounds(msArea.removeFromLeft(msBtnWidth));
        msArea.removeFromLeft(MixotypeLookAndFeel::space2);
        soloBtn.setBounds(msArea.removeFromLeft(msBtnWidth));
        muteBtn.setVisible(true);
        soloBtn.setVisible(true);
    }
    else
    {
        muteBtn.setVisible(false);
        soloBtn.setVisible(false);
    }

    // Combo row: the automation combo spans the row width except the
    // right-aligned "+" button (24px + 8px margin); the combo's left edge
    // aligns with the rows above. Hidden below 92px — the selected curve
    // stays active in the arrangement view either way.
    if (showCombo)
    {
        area.removeFromTop(MixotypeLookAndFeel::space2);
        auto comboRow = area.removeFromTop(comboRowHeight);
        auto comboArea = comboRow.reduced(MixotypeLookAndFeel::space1, 0);
        automationCombo.setBounds(comboArea.removeFromLeft(
            comboArea.getWidth() - (addBtnWidth + MixotypeLookAndFeel::space2)));
        addAutomationBtn.setBounds(comboArea.withSizeKeepingCentre(addBtnWidth, 22));
        automationCombo.setVisible(true);
        addAutomationBtn.setVisible(true);
    }
    else
    {
        automationCombo.setVisible(false);
        addAutomationBtn.setVisible(false);
    }

    if (renameOverlay.isEditing())
        renameOverlay.setBounds(nameLabel.getBounds());
}

void TrackPanel::TrackRow::mouseDown(const juce::MouseEvent& e)
{
    // Events forwarded from the row's buttons: the buttons handle their own
    // left-clicks (the forwarded coordinates are the BUTTON's local space,
    // so they must never reach the colour-bar hit test below - the button is
    // wider than the colour-bar hit zone and would read as a colour-bar
    // click); right-clicks fall through to the row context menu.
    if ((e.eventComponent == &addAutomationBtn
         || e.eventComponent == &muteBtn
         || e.eventComponent == &soloBtn) && !e.mods.isRightButtonDown())
        return;

    // Events forwarded from the automation combo (which swallows its own
    // left-clicks): right-click pops a menu to delete the selected curve,
    // left-click just selects the row. Note the combo's coordinates, not the
    // row's, so the colour-bar hit test below must not run for these.
    if (e.eventComponent == &automationCombo)
    {
        if (e.mods.isRightButtonDown())
        {
            auto* track = getTrack();
            const auto paramId = track != nullptr ? track->getSelectedAutomationParam()
                                                  : juce::String();
            if (paramId.isEmpty())
                return;

            const int tid = trackId;
            juce::PopupMenu menu;
            menu.addItem(juce::PopupMenu::Item("Delete Curve")
                             .setAction([this, tid, paramId]
                             {
                                 ProjectManager::UndoScope scope(owner.projectManager);
                                 UiHelpers::clearAutomationCurve(owner.engine, tid, paramId);
                             }));
            UiHelpers::showMenuAtMouse(menu, e);
            return;
        }

        owner.selectedTrackId = trackId;
        if (owner.onTrackSelected) owner.onTrackSelected(trackId);
        owner.repaint();
        owner.repaintRows();
        return;
    }

    // Right-click on the row: track menu (delete track / delete automation
    // curves) plus the shared add-track items below a divider - tracks are
    // created and destroyed from the same place. Note the colour bar is
    // included: the menu takes priority.
    if (e.mods.isRightButtonDown())
    {
        juce::PopupMenu menu;
        menu.addItem(juce::PopupMenu::Item("Delete Track")
                         .setAction([this] { deleteTrack(); }));
        menu.addItem(juce::PopupMenu::Item("Delete Automation Curves...")
                         .setAction([this]
                         {
                             owner.showAutomationDeleteWindow(trackId);
                         }));
        menu.addSeparator();
        UiHelpers::addTrackMenuItems(menu);
        // Capture the panel, not this row: rebuildRows destroys the rows,
        // including this one, so every access after it must go through the
        // panel pointer (the panel owns the rows and survives the rebuild).
        UiHelpers::showMenuAtMouse(menu, e, [panel = &owner](int result)
        {

            auto* track = UiHelpers::createTrackFromMenuResult(panel->engine,
                                                               panel->projectManager, result);
            if (track == nullptr)
                return;

            panel->rebuildRows();
            panel->selectedTrackId = track->getId();
            if (panel->onTrackSelected) panel->onTrackSelected(panel->selectedTrackId);
        });
        return;
    }

    // Border drag (UiDesign.md §6.4): the top/bottom 4px of the row resize
    // the track — dragging the bottom edge resizes THIS track, the top edge
    // the track above (the border between the two rows; only row background
    // and name-label events qualify — the name row sits at the top, so the
    // label's forwarded coordinates map 1:1 onto the row's y range). The
    // height follows the mouse in screen space (see mouseDrag). Consumes the
    // click (a plain click in the zone does not select the row).
    if (e.eventComponent == this || e.eventComponent == &nameLabel)
    {
        const int rowY = (e.eventComponent == this) ? e.getPosition().y
                                                    : nameLabel.getY() + e.getPosition().y;
        int resizeTrackId = -1;
        if (rowY >= getHeight() - resizeZone)
            resizeTrackId = trackId;                        // bottom edge
        else if (rowY < resizeZone && rowIndex > 0)
            resizeTrackId = owner.rows[rowIndex - 1]->trackId; // top edge: track above
        if (resizeTrackId >= 0 && owner.arrangementView != nullptr)
        {
            const int targetLane = (resizeTrackId == trackId) ? rowIndex : rowIndex - 1;
            resizeDrag = std::make_unique<ResizeDrag>(ResizeDrag{
                resizeTrackId,
                owner.arrangementView->getLaneHeightAt(targetLane),
                e.getScreenY() });
            return;
        }
    }

    // Clicking the swatch opens the colour picker (the change is delivered
    // asynchronously, so the undo action wraps the callback itself).
    // parentComponent is nullptr so the CallOutBox becomes a desktop window:
    // attaching it to this row (or the panel) would clip it to the row/panel
    // bounds — the rows sit in a buffered container that crops overflow.
    if (e.getPosition().x < colourBarHitZone)
    {
        // Capture the panel + id, not `this`: the callout is asynchronous and
        // this row may be destroyed (track deleted) while it is open.
        const int tid = trackId;
        auto& panel = owner;
        auto picker = std::make_unique<ColorPicker>([tid, &panel](juce::Colour colour)
        {
            ProjectManager::UndoScope scope(panel.projectManager);
            if (auto* track = panel.engine.getTrack(tid))
                track->setColor(colour);
            panel.repaint();
            panel.repaintRows();
        });
        juce::CallOutBox::launchAsynchronously(std::move(picker),
                                               getScreenBounds().removeFromLeft(colourBarHitZone),
                                               nullptr);
        return;
    }

    // Anywhere else on the row: select the track
    owner.selectedTrackId = trackId;
    if (owner.onTrackSelected) owner.onTrackSelected(trackId);
    owner.repaint();
    owner.repaintRows();
}

void TrackPanel::TrackRow::mouseDrag(const juce::MouseEvent& e)
{
    if (resizeDrag == nullptr || owner.arrangementView == nullptr)
        return;

    // The border follows the mouse: the resized track's height = the height
    // at drag start + mouse travel (dragging down grows the track). The rows
    // below shift with the border, so the mouse moves in screen space while
    // the row's local y changes under it — hence the screen-space delta.
    const double newHeight = resizeDrag->startHeight
        + (double) (e.getScreenY() - resizeDrag->startScreenY);
    owner.arrangementView->setLaneHeightOverride(resizeDrag->trackId, newHeight);
    // Re-align the rows immediately (the 30 Hz timer would lag the drag).
    owner.layoutRows();
    owner.repaintRows();
}

void TrackPanel::TrackRow::mouseUp(const juce::MouseEvent&)
{
    resizeDrag.reset();
}

void TrackPanel::TrackRow::mouseMove(const juce::MouseEvent& e)
{
    // Resize cursor near the row's top/bottom borders — the border-drag
    // affordance (transparent, cursor-only, like the panel-width handles).
    // Only row background and name-label events qualify (the buttons and
    // combo own their clicks, and the combo row's bottom edge can sit right
    // on the resize zone at short rows).
    bool nearBorder = false;
    if (e.eventComponent == this || e.eventComponent == &nameLabel)
    {
        const int rowY = (e.eventComponent == this) ? e.getPosition().y
                                                    : nameLabel.getY() + e.getPosition().y;
        nearBorder = rowY < resizeZone || rowY >= getHeight() - resizeZone;
    }
    setMouseCursor(nearBorder ? juce::MouseCursor::UpDownResizeCursor
                              : juce::MouseCursor::NormalCursor);
}

void TrackPanel::TrackRow::mouseExit(const juce::MouseEvent&)
{
    setMouseCursor(juce::MouseCursor::NormalCursor);
}

void TrackPanel::TrackRow::mouseDoubleClick(const juce::MouseEvent& e)
{
    // The name label forwards its double-clicks here; double-clicks on the
    // row background right of the colour bar also rename. Events forwarded
    // from the widgets carry the WIDGET's coordinates, so they never count
    // as a row click (the combo/button handle their own clicks). A double
    // click that started a border drag must not open the rename overlay.
    if (resizeDrag != nullptr)
        return;
    if (e.eventComponent == &nameLabel
        || (e.eventComponent == this && e.getPosition().x >= colourBarHitZone))
        startRename();
}

void TrackPanel::TrackRow::startRename()
{
    if (renameOverlay.isEditing())
        return;

    auto* track = getTrack();
    renameOverlay.show(*this, nameLabel.getBounds(),
                       track != nullptr ? track->getName() : juce::String(),
                       nameLabel.getFont(),
                       [this](const juce::String& newName)
    {
        if (auto* t = getTrack())
        {
            if (newName != t->getName())
            {
                ProjectManager::UndoScope scope(owner.projectManager);
                t->setName(newName);
            }
            nameLabel.setText(t->getName(), juce::dontSendNotification);
        }
    });
}

//==============================================================================
// Automation

void TrackPanel::TrackRow::syncFromTrack()
{
    auto* track = getTrack();
    if (track == nullptr)
        return;

    // Name: keep in step with the track so renames from the mixer strip
    // (or undo/redo / project load) show up here too - the two name areas
    // stay bound to the same track name.
    if (nameLabel.getText() != track->getName())
        nameLabel.setText(track->getName(), juce::dontSendNotification);

    // M/S: projections of the engine state, like the mixer strip's buttons -
    // mute/solo can change through RPC, the mixer, undo/redo or the
    // automation, so re-sync every tick (setToggleState without notification
    // never fires onClick, so no feedback loop). The solo button shows the
    // effective solo (own flag + routing propagation), so a soloed track's
    // output chain lights up too.
    muteBtn.setToggleState(track->isMuted(), juce::dontSendNotification);
    soloBtn.setToggleState(track->isEffectivelySoloed(), juce::dontSendNotification);

    const auto params = track->getEnabledAutomationParams();

    // Rebuild the item list only when the enabled set changed (the combo
    // population resolves plugin / send names; doing it every tick would be
    // wasteful and would reset the popup state).
    bool comboRebuilt = false;
    if (params != cachedParams)
    {
        automationCombo.clear();
        automationCombo.addItem("<None>", 1);
        for (int i = 0; i < (int) params.size(); ++i)
            automationCombo.addItem(automationParamDisplayName(owner.engine, *track, params[i]),
                                    i + 2);
        cachedParams = params;
        comboRebuilt = true;
    }
    else
    {
        // Same enabled set, but a display name can change without the set
        // changing (a send target was renamed): refresh the item texts in
        // place, keeping the selection and any open popup intact.
        for (int i = 0; i < (int) params.size(); ++i)
        {
            const auto name = automationParamDisplayName(owner.engine, *track, params[i]);
            if (automationCombo.getItemText(i + 1) != name)
                automationCombo.changeItemText(i + 2, name);
        }
    }

    // Keep the selection in step with the track (the picker or undo/redo can
    // change it without touching this combo). Follows the mixer's routing-
    // combo pattern: only touch the combo when the engine value differs from
    // what we last synced, so a selection the user just made in the popup is
    // not overwritten before its (asynchronous) onChange has run.
    const auto selected = track->getSelectedAutomationParam();
    if (selected != lastSyncedSelection || comboRebuilt)
    {
        // After a rebuild the combo has NO selection at all, and a cleared
        // selection ("<None>") compares equal to the last-synced value - so
        // the rebuild alone must force the sync below to select "<None>".
        int id = 1; // <None>
        for (int i = 0; i < (int) params.size(); ++i)
            if (params[i] == selected) { id = i + 2; break; }
        automationCombo.setSelectedId(id, juce::dontSendNotification);
        lastSyncedSelection = selected;
    }
}

void TrackPanel::TrackRow::comboChanged()
{
    auto* track = getTrack();
    if (track == nullptr)
        return;

    const int id = automationCombo.getSelectedId();
    if (id == 1)
        track->setSelectedAutomationParam({});
    else if (id >= 2 && id - 2 < (int) cachedParams.size())
        track->setSelectedAutomationParam(cachedParams[id - 2]);
    else
        return;

    // The arrangement view repaints on its own 30 Hz timer; the selection is
    // read from the track there, so no direct notification is needed.
    lastSyncedSelection = track->getSelectedAutomationParam();
}

void TrackPanel::TrackRow::showParamPicker()
{
    auto* track = getTrack();
    if (track == nullptr)
        return;

    // The picker is a snapshot of the enabled set at open time. The toggle
    // callback captures only the track id + engine (not `this`), so it stays
    // valid even if this row is destroyed (track deleted) while the callout
    // is open.
    const auto enabled = track->getEnabledAutomationParams();
    const int tid = trackId;
    auto& eng = owner.engine;

    auto picker = std::make_unique<AutomationParamPicker>(
        tid, eng, enabled,
        [tid, &eng, &pm = owner.projectManager](const juce::String& paramId, bool nowEnabled)
        {
            // Enabling / deleting params is project data (persisted in the
            // .mxp), so it must be undoable like every other track mutation.
            ProjectManager::UndoScope scope(pm);
            if (auto* t = eng.getTrack(tid))
            {
                if (nowEnabled)
                {
                    t->addEnabledAutomationParam(paramId);
                    // Select the new curve right away so the track-panel
                    // combo and the arrangement view show it immediately
                    // (they both follow getSelectedAutomationParam).
                    t->setSelectedAutomationParam(paramId);
                }
                else
                {
                    // Un-checking deletes the curve end-to-end: curve data
                    // via the audio-thread queue (playback-safe) plus the
                    // enabled/selected state (UiHelpers).
                    UiHelpers::clearAutomationCurve(eng, tid, paramId);
                }
            }
        },
        [](const juce::String& displayName,
           const std::function<void(bool)>& onResult)
        {
            // Un-checking an enabled param deletes its curve, so ask before
            // committing. The dialog runs async on the message thread; the
            // verdict is reported back and the picker's check box flips only
            // on "yes" (the actual deletion happens in the onToggle callback
            // above when the toggle is committed).
            MessageDialog::showYesNoCancel(
                "Delete Automation Curve",
                "Delete the " + displayName + " automation curve?",
                [onResult](MessageDialog::Result choice)
                {
                    onResult(choice == MessageDialog::Result::yes);
                });
        });

    juce::CallOutBox::launchAsynchronously(std::move(picker),
                                           addAutomationBtn.getScreenBounds(), nullptr);
}
