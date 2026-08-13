#include "TrackPanel.h"
#include "../Arrangement/ArrangementView.h"
#include "../Arrangement/AutomationParamPicker.h"
#include "ColorPicker.h"
#include "../Windows/ChromeWindow.h"
#include "../Windows/MessageDialog.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"
#include "../../Utils/TrackListSync.h"
#include <algorithm>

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

void TrackPanel::setArrangementView(ArrangementView* view)
{
    arrangementView = view;
    if (view != nullptr)
        // Scroll changes (wheel / thumb drag / scroll-into-view / zoom-to-fit)
        // re-layout the rows immediately, so the frozen column never lags a
        // 30 Hz tick behind the lanes. MainContent destroys the arrangement
        // view before this panel, so the callback (a member of the view,
        // capturing this panel) is destroyed while the panel is still alive
        // and never invoked afterwards — no dangling capture.
        view->onVerticalScrollChanged = [this] { layoutRows(); repaintRows(); };
}

// The multi-select automation-curve deletion dialog used by the row menu is
// shared with the mixer strips (UiHelpers::showTrackContextMenu /
// AutomationDeleteWindow, UiDesign.md §8.5).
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
    g.drawText(juce::translate("TRACKS"), juce::Rectangle<int>(MixotypeLookAndFeel::space2,
                                                               (headerH - 20) / 2,
                                                               getWidth() - 16, 20),
               juce::Justification::centredLeft);
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(0, headerH - 1, getWidth(), 1);
}

void TrackPanel::refreshTexts()
{
    repaint(); // the "TRACKS" header is translated in paint(); rows refresh themselves
}

void TrackPanel::paintOverChildren(juce::Graphics& g)
{
    // Right edge separator drawn over the rows: this panel is a frozen
    // column in front of the arrangement view, not a free-floating list.
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(getWidth() - 1, 0, 1, getHeight());

    // Drag-to-reorder indicator: an accent line at the boundary where the
    // dragged row would land, drawn over the rows (which live in the buffered
    // rowsHost and would otherwise hide it).
    if (reorderDrag != nullptr && reorderDrag->moved)
    {
        g.setColour(MixotypeLookAndFeel::accentColour);
        g.fillRect(0, reorderDrag->insertY - 1, getWidth(), 2);
    }
}

void TrackPanel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    // Wheel events over the track header never reach the arrangement view
    // (the two are siblings): forward them so the header behaves like the
    // lane area — plain wheel scrolls vertically, Shift pans, Ctrl zooms
    // (at the view's own playhead/view-centre anchor — the header has no x
    // here) and Ctrl+Shift zooms track heights anchored at the lane under
    // the cursor.
    if (arrangementView == nullptr)
        return;
    arrangementView->handleWheel(wheel, e.mods.isCtrlDown(), e.mods.isShiftDown(),
                                 laneForPanelY((float) e.position.y));
}

int TrackPanel::laneForPanelY(float y) const
{
    // Panel y maps 1:1 onto the arrangement view's y (the panel's header
    // sits exactly on the ruler, both panels are top-aligned): content y =
    // panel y - header + scroll, then find the lane that contains it. The
    // header reads as lane 0 and below the last lane the last lane is the
    // anchor (the arrangement's own laneForY clamps the same way).
    if (arrangementView == nullptr)
        return 0;
    const double contentY = (double) y - ArrangementView::getRulerHeight()
        + arrangementView->getVerticalScroll();
    int anchor = 0;
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        const double top = arrangementView->getLaneTopAt(i);
        if (contentY >= top && contentY < top + arrangementView->getLaneHeightAt(i))
            return i;
        if (top <= contentY)
            anchor = i;
    }
    return anchor;
}

void TrackPanel::updateReorderTarget(int panelY, int draggedLane)
{
    if (reorderDrag == nullptr || arrangementView == nullptr)
        return;

    // The cursor's content-space y (panel y maps 1:1 onto the arrangement's,
    // see laneForPanelY).
    const double contentY = (double) (panelY - ArrangementView::getRulerHeight())
        + arrangementView->getVerticalScroll();

    // Target index = how many OTHER rows' centres lie above the cursor (the
    // dragged row is excluded, so dropping on its own slot reads as a no-op).
    // The insertion line sits on the boundary between the last row above and
    // the first row below the cursor; at the extremes it is the first row's
    // top / the last row's bottom.
    int target = 0;
    double boundaryContentY = 0.0;
    bool boundaryFound = false;
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        if (i == draggedLane)
            continue;
        const double top = arrangementView->getLaneTopAt(i);
        const double bottom = top + arrangementView->getLaneHeightAt(i);
        if (contentY >= (top + bottom) / 2.0)
        {
            ++target;               // this row stays above the dragged one
            boundaryContentY = bottom;
        }
        else if (!boundaryFound)
        {
            boundaryContentY = top; // this row is the first below the dragged one
            boundaryFound = true;
        }
    }

    reorderDrag->targetIndex = target;
    reorderDrag->insertY = (int) std::round(boundaryContentY
                                            - arrangementView->getVerticalScroll()
                                            + ArrangementView::getRulerHeight());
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
        if (onTrackClicked) onTrackClicked(track->getId(), false);
    });
}

void TrackPanel::setSelectedTracks(const std::vector<int>& ids)
{
    if (ids == selectedTracks)
        return; // nothing changed (30 Hz sync: no repaint churn)
    selectedTracks = ids;
    selectedTrackId = selectedTracks.empty() ? -1 : selectedTracks.back();
    repaint();
    repaintRows();
}

bool TrackPanel::isTrackSelected(int trackId) const
{
    return std::find(selectedTracks.begin(), selectedTracks.end(), trackId)
           != selectedTracks.end();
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
    nameLabel.setText(juce::translate("Track"), juce::dontSendNotification);
    nameLabel.setJustificationType(juce::Justification::centredLeft);
    nameLabel.setFont(MixotypeLookAndFeel::uiFont(MixotypeLookAndFeel::fontMd, juce::Font::bold)); // §5.8 track name 14px Medium
    // The label swallows mouse events, so forward its double-clicks to this
    // row (which starts the rename); single clicks are handled by the row's
    // own mouseDown on the colour bar / empty areas.
    nameLabel.addMouseListener(this, false);
    addAndMakeVisible(nameLabel);

    // Automation curve selector: "<None>" is always item 1 (id 1), enabled
    // params follow as ids 2..n (index into cachedParams = id - 2).
    automationCombo.setTooltip(juce::translate(
        "Automation curve shown in the arrangement view (right-click: delete curve)"));
    automationCombo.addItem(juce::translate("<None>"), 1);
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

    // FX tracks are never manually soloed (their input comes from other
    // tracks' sends; soloing one would mute its sources and silence it): the
    // button stays clickable-off but keeps showing the engine's effective
    // solo - it lights while a soloed source keeps this FX track audible
    // (the 30 Hz sync reads isEffectivelySoloed).
    if (auto* track = getTrack())
        soloBtn.setEnabled(track->canBeSoloed());

    // Working-mode toggle (mono/stereo): only audio tracks carry one (group /
    // FX / MIDI tracks are always-stereo buses - see Track::setWorkingMode).
    // One undo step per click, like the M/S buttons.
    modeBtn.onClick = [this]
    {
        ProjectManager::UndoScope scope(owner.projectManager);
        if (auto* track = getTrack())
            track->setWorkingMode(modeBtn.getToggleState() ? Track::WorkingMode::Stereo
                                                           : Track::WorkingMode::Mono);
    };
    // Right-clicks on the button would never reach the row's context menu
    // (buttons swallow their own events); forward them like the M/S buttons.
    modeBtn.addMouseListener(this, false);
    addAndMakeVisible(modeBtn);

    addAutomationBtn.setTooltip(juce::translate("Add automation parameter"));
    addAutomationBtn.onClick = [this] { showParamPicker(); };
    // Buttons swallow their own mouse events, so right-clicks on them would
    // never reach the row's context menu; forward them (left-clicks still
    // activate the buttons - the forwarded events only select the row).
    addAutomationBtn.addMouseListener(this, false);
    addAndMakeVisible(addAutomationBtn);
}

void TrackPanel::TrackRow::refreshTexts()
{
    nameLabel.setText(juce::translate("Track"), juce::dontSendNotification);
    automationCombo.setTooltip(juce::translate(
        "Automation curve shown in the arrangement view (right-click: delete curve)"));
    // Force the combo to rebuild: syncFromTrack only rebuilds when the
    // enabled-parameter set changes, so its cache is cleared first (the
    // "<None>" placeholder and the display names are translated at build
    // time; the selection is re-asserted by the sync).
    cachedParams.clear();
    syncFromTrack();
}

TrackPanel::TrackRow::~TrackRow()
{
    // Detach the mouse listeners before this row dies (the widgets are
    // members, destroyed after the destructor body).
    nameLabel.removeMouseListener(this);
    muteBtn.removeMouseListener(this);
    soloBtn.removeMouseListener(this);
    modeBtn.removeMouseListener(this);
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
    // the selected row(s) get accent-muted (multi-selection fills every
    // selected row the same way).
    g.fillAll(MixotypeLookAndFeel::panelColour);
    if (owner.isTrackSelected(trackId))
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
    if (owner.reorderDrag != nullptr && owner.reorderDrag->trackId == trackId)
    {
        // The row being dragged to reorder: dimmed while the panel's
        // insertion line shows where it would land.
        g.setColour(juce::Colours::black.withAlpha(0.25f));
        g.fillRect(getLocalBounds());
    }
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);

    // Colour bar on the left edge (clicking it picks a new colour)
    g.setColour(track->getColors().base);
    g.fillRect(getLocalBounds().removeFromLeft(colourBarWidth));

    // Track-type icon before the name (UiDesign.md §7.5): a 24×24 rounded
    // recessed square (surface base + a dark top inner edge and a faint light
    // bottom inner edge — the "sunk in" groove look) carrying the 20px glyph
    // stroked from the shared trackTypePath. Drawn last so the muted /
    // dragged dim overlays above stay behind it.
    if (!typeIconArea.isEmpty())
    {
        const auto bg = typeIconArea.toFloat();
        const auto glyphArea = typeIconArea.reduced(
            (typeIconBackgroundSize - typeIconSize) / 2).toFloat();
        const bool selected = owner.isTrackSelected(trackId);

        // The recessed square keeps its groove look; a selected track's slot
        // gains only a faint accent tint (UiDesign.md §7.5).
        g.setColour(selected ? MixotypeLookAndFeel::selectedTypeIconBackground()
                             : MixotypeLookAndFeel::surfaceColour);
        g.fillRoundedRectangle(bg, MixotypeLookAndFeel::radiusMd);
        g.setColour(juce::Colours::black.withAlpha(0.3f));
        g.drawHorizontalLine(bg.getY() + 0.5f, bg.getX() + 1.0f, bg.getRight() - 1.0f);
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.drawHorizontalLine(bg.getBottom() - 0.5f, bg.getX() + 1.0f, bg.getRight() - 1.0f);

        // The glyph carries the highlight: selected = a plain accent stroke,
        // otherwise the secondary stroke (UiDesign.md §7.5).
        if (selected)
            UiHelpers::drawTrackTypeIcon(g, glyphArea, track->getType(),
                                         MixotypeLookAndFeel::accentColour);
        else
            UiHelpers::drawTrackTypeIcon(g, glyphArea, track->getType(),
                                         MixotypeLookAndFeel::textSecondary);
    }
}

void TrackPanel::TrackRow::resized()
{
    // Progressive-disclosure header (UiDesign.md §6.4): the controls stack
    // at the top of the row — name row, M/S row (32×24 toggles, the mixer's
    // §5.2 size), automation combo row (combo + compact "+" add button) —
    // with 8px gaps, all left-aligned at the same 4px inset. The gates are
    // checked against the FULL row height (before any row is removed). The
    // track name never hides: the combo row disappears below 100px, the M/S
    // row below 68px, and the minimum row height is the name row itself
    // (36px), so the widgets can never overlap at any lane height.
    auto area = getLocalBounds();
    area.removeFromLeft(colourBarHitZone);

    const bool showMs = area.getHeight() >= minMSHeight;
    const bool showCombo = area.getHeight() >= minFullHeight;

    // Name row: a 36px block — 12px top margin, then the 24px text box (the
    // text would otherwise hug the row's top edge; UiDesign.md §6.4). The
    // text box is taken from the row's BOTTOM so
    // the margin really sits above the name/icon, not below them; full
    // width, 4px inset each side (left edge of the colour-bar hit zone).
    // The track-type icon (UiDesign.md §7.5) sits at the row's left: a 24×24
    // recessed square occupying the full text-box height (so the 20px icon
    // inside and the name label share the same vertical centre line); the
    // name label follows after an 8px gap.
    auto nameRow = area.removeFromTop(nameRowHeight);
    auto nameArea = nameRow.reduced(MixotypeLookAndFeel::space1, 0)
                           .removeFromBottom(nameTextHeight);
    typeIconArea = nameArea.removeFromLeft(typeIconBackgroundSize);
    nameArea.removeFromLeft(MixotypeLookAndFeel::space2);
    nameLabel.setBounds(nameArea);

    // M/S row: 32×24 toggles (UiDesign.md §5.2, same size as the mixer
    // strips' buttons), left-aligned with an 8px gap between them; audio
    // tracks add the working-mode toggle (TrackModeButton, same size) after
    // the solo button. Hidden below 68px — the mixer strips still control
    // mute/solo there.
    if (showMs)
    {
        area.removeFromTop(MixotypeLookAndFeel::space2);
        auto msRow = area.removeFromTop(msRowHeight);
        // The M/S buttons share the name row's left inset, so the mute
        // button's left edge lines up with the type-icon recessed square
        // above it (UiDesign.md §6.4).
        auto msArea = msRow.withX(typeIconArea.getX())
                           .withWidth(msRow.getWidth() - (typeIconArea.getX() - msRow.getX()));
        muteBtn.setBounds(msArea.removeFromLeft(msBtnWidth));
        msArea.removeFromLeft(MixotypeLookAndFeel::space2);
        soloBtn.setBounds(msArea.removeFromLeft(msBtnWidth));
        muteBtn.setVisible(true);
        soloBtn.setVisible(true);

        bool showMode = false;
        if (auto* track = getTrack())
            showMode = msArea.getWidth() >= msBtnWidth + MixotypeLookAndFeel::space2
                       && track->getType() == Track::Type::Audio;
        if (showMode)
        {
            msArea.removeFromLeft(MixotypeLookAndFeel::space2);
            modeBtn.setBounds(msArea.removeFromLeft(msBtnWidth));
            modeBtn.setVisible(true);
        }
        else
        {
            modeBtn.setVisible(false);
        }
    }
    else
    {
        muteBtn.setVisible(false);
        soloBtn.setVisible(false);
        modeBtn.setVisible(false);
    }

    // Combo row: the automation combo spans the row width except the
    // right-aligned "+" button (24px + 8px margin); the combo's left edge
    // aligns with the rows above. Hidden below 92px — the selected curve
    // stays active in the arrangement view either way.
    if (showCombo)
    {
        area.removeFromTop(MixotypeLookAndFeel::space2);
        auto comboRow = area.removeFromTop(comboRowHeight);
        // Same left inset as the rows above (aligned with the type icon).
        auto comboArea = comboRow.withX(typeIconArea.getX())
                                 .withWidth(comboRow.getWidth() - (typeIconArea.getX() - comboRow.getX()));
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
         || e.eventComponent == &soloBtn
         || e.eventComponent == &modeBtn) && !e.mods.isRightButtonDown())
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
            UiHelpers::showDeleteCurveMenu(owner.engine, owner.projectManager, tid, paramId, e);
            return;
        }

        if (owner.onTrackClicked) owner.onTrackClicked(trackId, false);
        owner.repaint();
        owner.repaintRows();
        return;
    }

    // Right-click on the row: track menu (delete track / delete automation
    // curves) plus the shared add-track items below a divider - tracks are
    // created and destroyed from the same place. The menu content is shared
    // with the mixer strips (UiHelpers::showTrackContextMenu) so the two can
    // never drift apart; the add items insert below this row's track. Note
    // the colour bar is included: the menu takes priority.
    if (e.mods.isRightButtonDown())
    {
        // Right-clicking a track OUTSIDE the selection collapses the
        // selection to it first, so the menu always acts on what the user
        // sees selected (a right-clicked multi-selection offers deleting
        // every selected track).
        if (!owner.isTrackSelected(trackId) && owner.onTrackClicked)
            owner.onTrackClicked(trackId, false);
        // Capture the panel, not this row: rebuildRows destroys the rows,
        // including this one, so every access after it must go through the
        // panel pointer (the panel owns the rows and survives the rebuild).
        UiHelpers::showTrackContextMenu(owner.engine, owner.projectManager, trackId, e,
                                        owner.automationDeleteWindow,
                                        [panel = &owner](Track* created)
        {
            panel->rebuildRows();
            if (created != nullptr)
                if (panel->onTrackClicked) panel->onTrackClicked(created->getId(), false);
        },
                                        owner.getSelectedTracks());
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
            auto drag = std::make_unique<ResizeDrag>();
            drag->startScreenY = e.getScreenY();
            drag->startHeights.emplace_back(
                resizeTrackId, owner.arrangementView->getLaneHeightAt(targetLane));
            // Multi-track border drag: when the resized track is part of a
            // multi-selection, every selected track stores its start height
            // and follows the same delta (UiDesign.md §6.4).
            if (owner.isTrackSelected(resizeTrackId) && owner.getSelectedTracks().size() > 1)
                for (auto& row : owner.rows)
                {
                    const int tid = row->trackId;
                    if (tid != resizeTrackId && owner.isTrackSelected(tid))
                        drag->startHeights.emplace_back(
                            tid, owner.arrangementView->getLaneHeightAt(row->rowIndex));
                }
            resizeDrag = std::move(drag);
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

    // Anywhere else on the row: select the track (Ctrl toggles it in the
    // multi-selection), and arm a potential drag-to-reorder — but only for
    // plain clicks: a Ctrl+click toggles the selection, it never drags.
    if (owner.onTrackClicked) owner.onTrackClicked(trackId, e.mods.isCtrlDown());
    if (!e.mods.isCtrlDown())
        owner.reorderDrag = std::make_unique<TrackPanel::ReorderDrag>(
            TrackPanel::ReorderDrag{ trackId, e.getScreenY(), false, -1, -1 });
    owner.repaint();
    owner.repaintRows();
}

void TrackPanel::TrackRow::mouseDrag(const juce::MouseEvent& e)
{
    if (resizeDrag != nullptr)
    {
        if (owner.arrangementView == nullptr)
            return;

        // The border follows the mouse: each resized track's height = its
        // start height + mouse travel (dragging down grows the tracks). The
        // rows below shift with the border, so the mouse moves in screen
        // space while the row's local y changes under it — hence the
        // screen-space delta. One lane-height rebuild for the whole batch.
        const double delta = (double) (e.getScreenY() - resizeDrag->startScreenY);
        std::vector<std::pair<int, double>> heights;
        heights.reserve(resizeDrag->startHeights.size());
        for (const auto& [tid, startHeight] : resizeDrag->startHeights)
            heights.emplace_back(tid, startHeight + delta);
        owner.arrangementView->setLaneHeightOverrides(heights);
        // Re-align the rows immediately (the 30 Hz timer would lag the drag).
        owner.layoutRows();
        owner.repaintRows();
        return;
    }

    // Drag-to-reorder: a row-body drag past a small move threshold becomes
    // a reorder (the armed state from mouseDown). The insertion line and
    // target are recomputed from the cursor; the rows themselves only move
    // on commit, so the frozen lanes stay aligned with the arrangement view
    // during the drag. Screen-space y: events forwarded from the name label
    // carry the label's coordinates.
    if (owner.reorderDrag == nullptr || owner.reorderDrag->trackId != trackId)
        return;
    auto& drag = *owner.reorderDrag;
    if (!drag.moved && std::abs(e.getScreenY() - drag.startScreenY) < 6)
        return; // still a potential click
    drag.moved = true;
    owner.updateReorderTarget(e.getScreenY() - owner.getScreenY(), rowIndex);
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    owner.repaint();
}

void TrackPanel::TrackRow::mouseUp(const juce::MouseEvent&)
{
    // Commit a drag-to-reorder. A plain click (the armed state never moved)
    // just clears the arm; the selection from mouseDown stands. The commit
    // must capture everything first: rebuildRows destroys this row (the rows
    // follow the new track order).
    if (owner.reorderDrag != nullptr && owner.reorderDrag->trackId == trackId)
    {
        // Reset the cursor first: the commit below may rebuild the rows,
        // destroying this one (all further access goes through `owner`).
        setMouseCursor(juce::MouseCursor::NormalCursor);
        if (owner.reorderDrag->moved)
        {
            auto* panel = &owner;
            const int tid = trackId;
            const int target = owner.reorderDrag->targetIndex;
            owner.reorderDrag.reset();
            ProjectManager::UndoScope scope(panel->projectManager);
            if (panel->engine.moveTrack(tid, target))
            {
                panel->rebuildRows();
                panel->repaintRows();
                panel->repaint(); // clear the insertion line right away
            }
        }
        else
        {
            owner.reorderDrag.reset();
        }
        return;
    }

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

    // Working mode: a projection of the engine state like M/S (the mode can
    // change through the mixer, RPC or undo/redo).
    modeBtn.setToggleState(track->getWorkingMode() == Track::WorkingMode::Stereo,
                           juce::dontSendNotification);

    const auto params = track->getEnabledAutomationParams();

    // Rebuild the item list only when the enabled set changed (the combo
    // population resolves plugin / send names; doing it every tick would be
    // wasteful and would reset the popup state).
    bool comboRebuilt = false;
    if (params != cachedParams)
    {
        automationCombo.clear();
        automationCombo.addItem(juce::translate("<None>"), 1);
        for (int i = 0; i < (int) params.size(); ++i)
            automationCombo.addItem(
                UiHelpers::translateAutomationParamName(owner.engine, *track, params[i]),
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
            const auto name = UiHelpers::translateAutomationParamName(owner.engine, *track, params[i]);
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
                juce::translate("Delete Automation Curve"),
                juce::translate("Delete the {1} automation curve?")
                    .replace("{1}", displayName),
                [onResult](MessageDialog::Result choice)
                {
                    onResult(choice == MessageDialog::Result::yes);
                });
        });

    juce::CallOutBox::launchAsynchronously(std::move(picker),
                                           addAutomationBtn.getScreenBounds(), nullptr);
}
