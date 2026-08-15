// Editing half of the arrangement view: mouse/keyboard/file-drop interaction
// dispatch, clip editing (drag/trim/menu/value editors) and audio import.
// Split out of ArrangementView.cpp so the view's core file stays focused on
// state, layout and rendering.
#include "ArrangementView.h"
#include "ArrangementBottomBar.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"
#include "../Windows/MessageDialog.h"
#include "../../Utils/AppLogger.h"
#include "../../Utils/AudioFileUtils.h"
#include <algorithm>
#include <cmath>

void ArrangementView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    // Over the lanes the horizontal zoom anchors at the mouse position and
    // the height zoom at the lane under the cursor.
    handleWheel(wheel, e.mods.isCtrlDown(), e.mods.isShiftDown(),
                juce::jmax(0, laneForY((float) e.position.y)));
}

void ArrangementView::handleWheel(const juce::MouseWheelDetails& wheel, bool ctrl, bool shift,
                                  int anchorLane)
{
    if (wheel.deltaY == 0.0f)
        return;

    if (ctrl && shift)
    {
        // Track height zoom, keeping the lane under the cursor anchored
        zoomTrackHeightAround(std::pow(wheelZoomFactor, wheel.deltaY > 0 ? 1.0 : -1.0),
                              anchorLane);
    }
    else if (ctrl)
    {
        // Horizontal zoom around the mouse position; over the track panel the
        // forwarded event has no x coordinate here, so the view falls back to
        // its own playhead / view-centre anchor (zoomAnchorX).
        setSamplesPerPixelAround(samplesPerPixel
                                     * std::pow(wheelZoomFactor, wheel.deltaY > 0 ? 1.0 : -1.0),
                                 zoomAnchorX());
    }
    else if (shift)
    {
        // Horizontal pan (the scrollbar clamps to its range)
        const double delta = wheel.deltaY > 0 ? -1.0 : 1.0;
        setHScroll((double) viewStart - delta * samplesPerPixel * 80.0);
        repaint();
    }
    else
    {
        // Vertical scroll (the scrollbar clamps to its range); resized()
        // re-syncs the scrollbar state (and the lane positions follow).
        setVScroll(verticalScroll - wheel.deltaY * wheelScrollPixels);
        resized();
        repaint();
    }
}

void ArrangementView::setHScroll(double start)
{
    // The timeline scrollbar lives in the bottom bar (ArrangementBottomBar);
    // it clamps to its range, and the clamped value is read back so the
    // member stays in step with the thumb.
    if (bottomBar == nullptr)
    {
        viewStart = (juce::int64) start;
        return;
    }
    auto& hBar = bottomBar->getHScrollBar();
    hBar.setCurrentRangeStart(start, juce::dontSendNotification);
    viewStart = (juce::int64) hBar.getCurrentRangeStart();
}

void ArrangementView::setVScroll(double start)
{
    vScrollBar.setCurrentRangeStart(start, juce::dontSendNotification);
    verticalScroll = vScrollBar.getCurrentRangeStart();
    // The track panel re-lays out immediately instead of on its next 30 Hz
    // tick, so the frozen rows stay glued to the lanes while scrolling.
    if (onVerticalScrollChanged)
        onVerticalScrollChanged();
}

void ArrangementView::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();

    // Roam tool: dragging below the ruler pans the view in 2D; the ruler
    // keeps its own interactions (seek / loop). Clips are not interactive
    // in this mode 鈥?no selection, no drag, no context menu.
    if (tool == Tool::Roam && e.position.y >= rulerHeight)
    {
        if (e.mods.isLeftButtonDown())
        {
            roamDrag = std::make_unique<RoamState>();
            roamDrag->lastX = e.position.x;
            roamDrag->lastY = e.position.y;
            dragMode = DragMode::Roam;
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        }
        return;
    }

    if (e.position.y < rulerHeight)
    {
        // Ruler: click = seek, drag = loop selection, right-click = clear
        // loop. A click on an existing region's boundary line instead grabs
        // that edge for resizing (no seek 鈥?the click is a resize, not a jump).
        selectedClip = ClipSelection{};
        selectedClips.clear();
        if (e.mods.isRightButtonDown())
        {
            engine.setLoopEnabled(false);
            repaint();
            return;
        }
        if (const auto edge = loopEdgeAt((float) e.position.x); edge != LoopDragState::Edge::None)
        {
            loopDrag = std::make_unique<LoopDragState>();
            loopDrag->startX = e.position.x;
            loopDrag->currentX = e.position.x;
            loopDrag->edge = edge;
            loopDrag->fixedSample = edge == LoopDragState::Edge::Start
                ? engine.getLoopEnd() : engine.getLoopStart();
            dragMode = DragMode::LoopResize;
            return;
        }
        loopDrag = std::make_unique<LoopDragState>();
        loopDrag->startX = e.position.x;
        loopDrag->currentX = e.position.x;
        loopDrag->moved = false;
        dragMode = DragMode::LoopSelect;
        // Seek the playhead to the click, snapped like every other timeline
        // edit (grid lines / clip edges per the enabled snap modes).
        engine.setPosition(snapTime(xToSample((float) e.position.x)));
        return;
    }

    auto* track = trackForLane(laneForY((float) e.position.y));
    if (track == nullptr)
        return;

    // Split tool: a left-click on a clip splits it at the click position
    // (snapped); everything else stays non-interactive (no selection, no
    // marquee, no drag). Right-click keeps the normal menu path below.
    if (tool == Tool::Split && e.mods.isLeftButtonDown())
    {
        int clipIndex = -1;
        bool onLeft = false, onRight = false, onFadeIn = false, onFadeOut = false;
        if (findClipAt(e.position, clipIndex, onLeft, onRight, onFadeIn, onFadeOut))
        {
            ProjectManager::UndoScope scope(projectManager);
            engine.splitClipOnTrack(track->getId(), clipIndex,
                                    snapTime(xToSample((float) e.position.x)));
        }
        return;
    }

    findHoverPoint(e.position);

    // Ctrl+click toggles the TRACK multi-selection (same modifier semantics
    // as the track list rows / mixer strips); the clip selection is left
    // untouched, so the modifier works the same everywhere it lands.
    if (e.mods.isCtrlDown())
    {
        clickTrack(track->getId(), true);
        return;
    }

    // Automation control points take priority over the clips underneath:
    // the envelope usually crosses the waveform, so grabbing a point must
    // not start a clip drag. (The lane click still collapses the track
    // selection first, like every plain lane click.)
    if (hover != nullptr)
    {
        clickTrack(track->getId(), false);
        // Left-drag moves the point; right-click opens the value text box
        // (typing a readout, Enter / focus loss commits). The delete path is
        // the Delete/Backspace key on a hovered point.
        if (e.mods.isRightButtonDown())
            startAutomationValueEdit(*hover);
        else
            startAutomationDrag(*hover);
        return;
    }

    // Automation edit mode (a parameter is selected for this track): the
    // clips are fully locked - no clip drag / selection / context menu. The
    // lane only reacts to the envelope (points handled above) and plain
    // seeks on empty space. Right-clicking empty space offers deleting the
    // whole curve (business-loop closure: a curve needs a delete path, not
    // just point-wise removal).
    if (!track->getSelectedAutomationParam().isEmpty())
    {
        clickTrack(track->getId(), false);
        selectedClip = ClipSelection{};
        if (e.mods.isRightButtonDown())
        {
            const auto paramId = track->getSelectedAutomationParam();
            UiHelpers::showDeleteCurveMenu(engine, projectManager, track->getId(), paramId, e);
            return;
        }
        // Clicking the lane itself does NOT seek the transport - only the
        // ruler does (see the ruler branch above).
        return;
    }

    // Clip hit test (clips are only interactive outside automation edit mode)
    int clipIndex = -1;
    bool onLeft = false, onRight = false, onFadeIn = false, onFadeOut = false;
    const bool clipHit = findClipAt(e.position, clipIndex, onLeft, onRight, onFadeIn, onFadeOut);

    if (clipHit)
    {
        // The envelope-point hit test (for the drag / right-click paths)
        // runs before the fade handles: the points live inside the clip and
        // must win over the body drag and the corner handles they may
        // overlap.
        Clip hitClip;
        const bool haveClip = getClip(track->getId(), clipIndex, hitClip);
        const auto laneR = laneRectFor(laneForY((float) e.position.y), contentRect());
        const int envIndex = haveClip
            ? envelopePointIndexAt(e.position, hitClip, laneForY((float) e.position.y), laneR)
            : -1;

        // Shift+click toggles the clip in the multi-selection (and arms a
        // move drag, so Shift+click+drag moves the whole selection); the
        // track selection is left untouched.
        if (e.mods.isShiftDown())
        {
            const ClipSelection sel{ track->getId(), clipIndex };
            const auto it = std::find(selectedClips.begin(), selectedClips.end(), sel);
            if (it != selectedClips.end())
            {
                selectedClips.erase(it);
                if (selectedClip == sel)
                    selectedClip = selectedClips.empty() ? ClipSelection{} : selectedClips.back();
            }
            else
            {
                selectedClips.push_back(sel);
                selectedClip = sel;
                startClipDrag(track->getId(), clipIndex, onLeft, onRight,
                              (float) e.position.x);
            }
            repaint();
            return;
        }

        if (e.mods.isRightButtonDown())
        {
            // A right-click ON an envelope point opens the value editor
            // overlay (typing a dB readout, Enter / focus loss commits —
            // the same interaction as the automation points, UiDesign.md
            // §8.1); anywhere else on the clip opens the clip menu. Points
            // are deleted with the Delete/Backspace key on the hovered
            // point.
            if (envIndex >= 0)
            {
                startEnvelopeValueEdit(track->getId(), clipIndex, envIndex,
                                       laneForY((float) e.position.y), hitClip);
                return;
            }
            selectedClip = { track->getId(), clipIndex };
            clickTrack(track->getId(), false);
            showClipMenu(e, track->getId(), clipIndex);
            return;
        }

        // Grab an envelope point to drag it (wins over the corner fade
        // handles: a point sits anywhere in the clip, the handles only in
        // the top corners).
        if (envIndex >= 0)
        {
            clickTrack(track->getId(), false);
            if (!isClipSelected(track->getId(), clipIndex))
                selectedClips = { ClipSelection{ track->getId(), clipIndex } };
            selectedClip = { track->getId(), clipIndex };
            startEnvelopeDrag(track->getId(), clipIndex, envIndex,
                              laneForY((float) e.position.y), hitClip);
            repaint();
            return;
        }

        // Corner fade handles win over the edge trim they overlap: dragging
        // the top-left / top-right corner creates or adjusts a fade.
        if (onFadeIn || onFadeOut)
        {
            clickTrack(track->getId(), false);
            if (!isClipSelected(track->getId(), clipIndex))
                selectedClips = { ClipSelection{ track->getId(), clipIndex } };
            selectedClip = { track->getId(), clipIndex };
            startFadeDrag(track->getId(), clipIndex, onFadeIn);
            repaint();
            return;
        }

        // Plain click: collapse the clip selection to this clip and select
        // its track, then start the drag 鈥?a clip inside a multi-selection
        // drags the whole selection (startClipDrag).
        clickTrack(track->getId(), false);
        if (!isClipSelected(track->getId(), clipIndex))
            selectedClips = { ClipSelection{ track->getId(), clipIndex } };
        selectedClip = { track->getId(), clipIndex };
        startClipDrag(track->getId(), clipIndex, onLeft, onRight, (float) e.position.x);
        repaint();
        return;
    }

    // Empty lane area: select the lane's track and clear the clip selection
    // (no transport seek - seeking happens on the ruler, see the ruler
    // branch above). The press also arms the marquee: dragging on empty
    // space rubber-bands a box that selects every clip it touches; a plain
    // click without a drag just leaves the cleared state.
    clickTrack(track->getId(), false);
    selectedClip = ClipSelection{};
    selectedClips.clear();
    if (!e.mods.isRightButtonDown())
    {
        marquee = std::make_unique<MarqueeState>();
        marquee->startSample = xToSample((float) e.position.x);
        marquee->startLane = laneForY((float) e.position.y);
        marquee->currentSample = marquee->startSample;
        marquee->currentLane = marquee->startLane;
        dragMode = DragMode::MarqueeSelect;
    }
}

void ArrangementView::mouseDrag(const juce::MouseEvent& e)
{
    switch (dragMode)
    {
        case DragMode::Roam:
            if (roamDrag != nullptr)
            {
                // Pan both axes by the drag delta (pixels 鈫?samples for the
                // horizontal axis; the vertical scroll is in pixels).
                const float dx = e.position.x - roamDrag->lastX;
                const float dy = e.position.y - roamDrag->lastY;
                roamDrag->lastX = e.position.x;
                roamDrag->lastY = e.position.y;
                setHScroll((double) viewStart - dx * samplesPerPixel);
                setVScroll(verticalScroll - dy);
                repaint();
            }
            return;

        case DragMode::LoopSelect:
            if (loopDrag != nullptr)
            {
                loopDrag->currentX = e.position.x;
                if (std::abs(e.position.x - loopDrag->startX) > 4)
                    loopDrag->moved = true;
                repaint();
            }
            return;

        case DragMode::LoopResize:
            if (loopDrag != nullptr)
            {
                loopDrag->currentX = e.position.x;
                if (std::abs(e.position.x - loopDrag->startX) > 4)
                    loopDrag->moved = true;
                if (loopDrag->moved)
                {
                    // Live-resize the grabbed edge; the region commits to the
                    // engine on every tick (atomic stores). The grabbed edge
                    // snaps to the grid (snapTime; unchanged when snap is off)
                    // and never crosses the other edge: a drag past it clamps
                    // to a 1-sample sliver instead of inverting the region.
                    const juce::int64 mouseSample = snapTime(juce::jmax<juce::int64>(
                        0, xToSample((float) e.position.x)));
                    if (loopDrag->edge == LoopDragState::Edge::Start)
                        engine.setLoopRegion(juce::jmin(mouseSample, loopDrag->fixedSample - 1),
                                             loopDrag->fixedSample);
                    else
                        engine.setLoopRegion(loopDrag->fixedSample,
                                             juce::jmax(mouseSample, loopDrag->fixedSample + 1));
                }
                repaint();
            }
            return;

        case DragMode::MoveClip:
        case DragMode::TrimLeft:
        case DragMode::TrimRight:
        case DragMode::FadeIn:
        case DragMode::FadeOut:
            updateClipDrag(e);
            return;

        case DragMode::AutomationPoint:
            updateAutomationDrag(e);
            return;

        case DragMode::EnvelopePoint:
            updateEnvelopeDrag(e);
            return;

        case DragMode::MarqueeSelect:
            if (marquee != nullptr)
            {
                marquee->currentSample = xToSample((float) e.position.x);
                marquee->currentLane = laneForY((float) e.position.y);
                if (std::abs(e.position.x - sampleToX(marquee->startSample)) > 4
                    || std::abs(e.position.y - laneTopY(marquee->startLane)) > 4)
                    marquee->moved = true;
                repaint();
            }
            return;

        default:
            return;
    }
}

void ArrangementView::mouseUp(const juce::MouseEvent& e)
{
    if (dragMode == DragMode::Roam)
    {
        roamDrag.reset();
        dragMode = DragMode::None;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }

    if (dragMode == DragMode::LoopSelect && loopDrag != nullptr)
    {
        if (loopDrag->moved)
        {
            const juce::int64 s1 = xToSample((float) juce::jmin(loopDrag->startX, loopDrag->currentX));
            const juce::int64 s2 = xToSample((float) juce::jmax(loopDrag->startX, loopDrag->currentX));
            engine.setLoopRegion(juce::jmax<juce::int64>(0, s1), juce::jmax<juce::int64>(1, s2));
            engine.setLoopEnabled(true);
            repaint();
        }
        loopDrag.reset();
        dragMode = DragMode::None;
        return;
    }

    // A LoopResize was already committed live per mouseDrag; this only ends
    // the gesture (a click without a drag leaves the region untouched).
    if (dragMode == DragMode::LoopResize)
    {
        loopDrag.reset();
        dragMode = DragMode::None;
        return;
    }

    if (dragMode == DragMode::MarqueeSelect && marquee != nullptr)
    {
        // A dragged box selects every clip it intersects, across all tracks
        // (replaces the clip selection; the track selection from mouseDown
        // stays). A click without a drag keeps the cleared selection.
        if (marquee->moved)
        {
            const juce::int64 s1 = juce::jmin(marquee->startSample, marquee->currentSample);
            const juce::int64 s2 = juce::jmax(marquee->startSample, marquee->currentSample);
            const int lane1 = juce::jmin(marquee->startLane, marquee->currentLane);
            const int lane2 = juce::jmax(marquee->startLane, marquee->currentLane);
            const auto tracks = engine.getAllTracks();
            selectedClips.clear();
            for (int lane = lane1; lane <= lane2 && lane < (int) tracks.size(); ++lane)
            {
                auto* track = tracks[(size_t) lane];
                if (track->getType() == Track::Type::Group
                    || track->getType() == Track::Type::FX)
                    continue; // no clips on buses
                track->forEachClip([&](int i, const Clip& clip)
                {
                    if (clip.startTime + clip.length >= s1 && clip.startTime <= s2)
                        selectedClips.push_back(ClipSelection{ track->getId(), i });
                });
            }
            if (!selectedClips.empty())
                selectedClip = selectedClips.back();
            repaint();
        }
        marquee.reset();
        dragMode = DragMode::None;
        return;
    }

    if (dragMode == DragMode::AutomationPoint)
        commitAutomationDrag();
    else if (dragMode == DragMode::EnvelopePoint)
        commitEnvelopeDrag();
    else if (dragMode == DragMode::MoveClip || dragMode == DragMode::TrimLeft
             || dragMode == DragMode::TrimRight || dragMode == DragMode::FadeIn
             || dragMode == DragMode::FadeOut)
        commitClipDrag();

    dragMode = DragMode::None;
    fadeHoverTrack = -1;
    fadeHoverClip = -1;
    fadeHoverIn = false;
}

ArrangementView::LoopDragState::Edge ArrangementView::loopEdgeAt(float x) const
{
    // Grab tolerance matches the automation-point hit distance; without a
    // valid region (or with the region off-screen) there is nothing to grab.
    constexpr float grabDistance = 5.0f;
    const auto loopX = loopRegionXRange();
    if (!loopX.has_value())
        return LoopDragState::Edge::None;
    if (std::abs(x - loopX->getStart()) <= grabDistance)
        return LoopDragState::Edge::Start;
    if (std::abs(x - loopX->getEnd()) <= grabDistance)
        return LoopDragState::Edge::End;
    return LoopDragState::Edge::None;
}

void ArrangementView::mouseMove(const juce::MouseEvent& e)
{
    if (dragMode != DragMode::None)
        return;

    // Split tool: the preview line follows the mouse below the ruler — the
    // only place a click splits. It is snapped with the exact same snapTime
    // as the split action (grid + playhead/clip edges), so the line shows
    // precisely where the cut will land; over the ruler it hides (a click
    // there seeks / edits the loop instead).
    if (tool == Tool::Split)
    {
        splitPreviewSample = e.position.y >= rulerHeight
            ? snapTime(juce::jmax<juce::int64>(0, xToSample((float) e.position.x)))
            : -1;
    }

    // Roam tool: the open-hand cursor hints the pan drag; no hover state
    // (clips are not interactive in this mode).
    if (tool == Tool::Roam)
    {
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        hover.reset();
        fadeHoverTrack = -1;
        fadeHoverClip = -1;
        fadeHoverIn = false;
        return;
    }
    // Resize cursor over a loop boundary line in the ruler (the only place
    // an edge drag can start), hinting the grab affordance.
    const bool overLoopEdge = e.position.y < rulerHeight
                              && loopEdgeAt((float) e.position.x) != LoopDragState::Edge::None;
    // Clip-edge / fade-handle hover: the resize cursor hints the drag
    // (trimming an edge, adjusting a fade). Clips are locked in automation
    // edit mode and not interactive in the Roam/Split tools, so no
    // affordance there either.
    fadeHoverTrack = -1;
    fadeHoverClip = -1;
    fadeHoverIn = false;
    bool overFadeHandle = false;
    bool overClipEdge = false;
    auto* hoverTrack = trackForLane(laneForY((float) e.position.y));
    if (tool == Tool::Normal && hoverTrack != nullptr
        && hoverTrack->getSelectedAutomationParam().isEmpty())
    {
        int clipIndex = -1;
        bool onLeft = false, onRight = false, onFadeIn = false, onFadeOut = false;
        if (findClipAt(e.position, clipIndex, onLeft, onRight, onFadeIn, onFadeOut))
        {
            // The corner fade handles win over the edge-trim zone they
            // overlap (same precedence as mouseDown).
            if (onFadeIn || onFadeOut)
            {
                fadeHoverTrack = hoverTrack->getId();
                fadeHoverClip = clipIndex;
                fadeHoverIn = onFadeIn;
                overFadeHandle = true;
            }
            else if (onLeft || onRight)
            {
                overClipEdge = true;
            }
        }
    }
    setMouseCursor(overLoopEdge || overFadeHandle || overClipEdge
                       ? juce::MouseCursor::LeftRightResizeCursor
                       : juce::MouseCursor::NormalCursor);
    findHoverPoint(e.position);
    findEnvelopeHover(e.position);
    repaint();
}

void ArrangementView::mouseExit(const juce::MouseEvent&)
{
    hover.reset();
    envelopeHover.reset();
    fadeHoverTrack = -1;
    fadeHoverClip = -1;
    fadeHoverIn = false;
    splitPreviewSample = -1;
    repaint();
}

bool ArrangementView::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        // Commit any in-flight clip drag first: deleting the clip while it is
        // being dragged would leave the drag state pointing at a dead index.
        if (dragMode == DragMode::MoveClip || dragMode == DragMode::TrimLeft
            || dragMode == DragMode::TrimRight || dragMode == DragMode::FadeIn
            || dragMode == DragMode::FadeOut)
            commitClipDrag();
        else if (dragMode == DragMode::EnvelopePoint)
            commitEnvelopeDrag();

        // The hovered automation point takes priority: in automation edit
        // mode the clips are locked, but a clip may still be selected from
        // before the mode switch.
        if (hover != nullptr)
        {
            ProjectManager::UndoScope scope(projectManager);
            enqueueAutomationRemovePoint(hover->trackId, hover->paramId, hover->pointIndex);
            return true;
        }
        // The hovered clip gain-envelope point: deleted the same way as an
        // automation point (removing the last point switches gain adjustment
        // off). Only reachable outside automation edit mode.
        if (envelopeHover != nullptr)
        {
            ProjectManager::UndoScope scope(projectManager);
            engine.removeClipEnvelopePointOnTrack(envelopeHover->trackId,
                                                  envelopeHover->clipIndex,
                                                  envelopeHover->time);
            envelopeHover.reset();
            repaint();
            return true;
        }
        if (!selectedClips.empty())
        {
            deleteSelectedClips();
            return true;
        }
        if (selectedClip.trackId >= 0)
        {
            deleteSelectedClip();
            return true;
        }
    }

    if (key == juce::KeyPress::escapeKey)
    {
        // Esc clears both selections (the clip one was the historical
        // behaviour; the multi-track selection clears the same way).
        selectedClip = ClipSelection{};
        selectedClips.clear();
        selectedTracks.clear();
        selectedTrackId = -1;
        hover.reset();
        envelopeHover.reset();
        repaint();
        return true;
    }

    // Clipboard / split shortcuts: Ctrl+C / Ctrl+X / Ctrl+V, Ctrl+E
    // (mainstream DAW conventions; the modifier check is exact so Ctrl+Shift
    // combinations pass through).
    if (key.getModifiers() == juce::ModifierKeys::ctrlModifier)
    {
        switch (key.getKeyCode())
        {
            case 'C':
                if (!selectedClips.empty())
                    copyClipSelection();
                return true;
            case 'X':
                if (!selectedClips.empty())
                    cutClipSelection();
                return true;
            case 'V':
                if (!clipClipboard.empty())
                    pasteClipboard();
                return true;
            case 'E':
                if (selectedClip.trackId >= 0)
                    splitSelectedAtPlayhead(selectedClip.trackId, selectedClip.clipIndex,
                                            selectedClips.size() > 1);
                return true;
            default:
                break;
        }
    }

    return false;
}

//==============================================================================
// Clip drag / edit

void ArrangementView::startClipDrag(int trackId, int clipIndex, bool onLeft, bool onRight,
                                    float mouseX)
{
    // One read of the clip list: cache everything the drag needs so
    // per-mouse-move updates never re-copy the list (E1).
    Clip dragClip;
    if (!getClip(trackId, clipIndex, dragClip))
        return;

    clipDrag = std::make_unique<ClipDragState>();
    clipDrag->trackId = trackId;
    clipDrag->clipIndex = clipIndex;
    clipDrag->grabOffsetSamples = xToSample(mouseX) - dragClip.startTime;
    clipDrag->currentStart = dragClip.startTime;
    clipDrag->currentLength = dragClip.length;
    // Trim bounds from the clip's content window: the source samples are
    // the authoritative extent (a skeleton clip falls back to its known
    // duration so a drag cannot stretch it while the audio loads).
    const juce::int64 contentLen = dragClip.samples != nullptr
        ? (juce::int64) dragClip.samples->getNumSamples() : dragClip.length;
    clipDrag->trimStartLimit = juce::jmax<juce::int64>(
        0, dragClip.startTime - dragClip.sourceOffset);
    clipDrag->trimEndLimit = dragClip.startTime + contentLen - dragClip.sourceOffset;

    // A body drag on a clip inside a multi-selection moves the whole
    // selection by one shared offset (the trim modes stay single-clip):
    // cache every selected clip's original geometry up front.
    if (!onLeft && !onRight && isClipSelected(trackId, clipIndex)
        && selectedClips.size() > 1)
    {
        clipDrag->movingSelection = true;
        clipDrag->anchorOriginalStart = dragClip.startTime;
        clipDrag->batch.reserve(selectedClips.size());
        for (const auto& sel : selectedClips)
        {
            Clip c;
            if (getClip(sel.trackId, sel.clipIndex, c))
                clipDrag->batch.push_back(DraggedClip{ sel.trackId, sel.clipIndex,
                                                       c.startTime, c.length });
        }
    }

    if (onLeft && !onRight)
        dragMode = DragMode::TrimLeft;
    else if (onRight && !onLeft)
        dragMode = DragMode::TrimRight;
    else
        dragMode = DragMode::MoveClip;

    undoScope = std::make_unique<ProjectManager::UndoScope>(projectManager);
}

void ArrangementView::updateClipDrag(const juce::MouseEvent& e)
{
    if (clipDrag == nullptr)
        return;

    auto& d = *clipDrag;
    // The raw mouse position; the trim / fade modes snap it directly, since
    // there the mouse IS the dragged edge. A body move instead snaps the
    // clip's resulting start (below): snapping the mouse alone would keep
    // the clip's left edge off every snap target by the grab offset.
    const juce::int64 rawMouse = juce::jmax<juce::int64>(
        0, xToSample((float) e.position.x));
    const juce::int64 mouseSample = snapTime(rawMouse);

    switch (dragMode)
    {
        case DragMode::MoveClip:
        {
            if (d.movingSelection)
            {
                // The whole selection follows the mouse by one shared offset
                // (the grab offset was measured against the anchor clip).
                // No clip may move below zero: the offset clamps so the
                // earliest clip's start stays >= 0. The anchor clip's start
                // snaps (grid / clip edges), so the whole selection lands on
                // the snap targets instead of the raw grab point.
                const juce::int64 anchorStart = snapTime(rawMouse - d.grabOffsetSamples);
                juce::int64 minStart = d.anchorOriginalStart;
                for (const auto& c : d.batch)
                    minStart = juce::jmin(minStart, c.start);
                const juce::int64 offset = juce::jmax<juce::int64>(
                    anchorStart - d.anchorOriginalStart, -minStart);
                for (const auto& c : d.batch)
                    engine.resizeClipOnTrack(c.trackId, c.clipIndex, c.start + offset, c.length);
                d.currentStart = d.anchorOriginalStart + offset;
                for (const auto& c : d.batch)
                    if (c.trackId == d.trackId && c.clipIndex == d.clipIndex)
                        d.currentLength = c.length;
                return;
            }
            // Clips can be moved anywhere on the timeline (not just within
            // the source file: past the end the clip plays silence). The new
            // start snaps like every other timeline edit — the clip's left
            // edge lands on the grid / other clips' edges.
            const juce::int64 newStart = juce::jmax<juce::int64>(
                0, snapTime(rawMouse - d.grabOffsetSamples));
            d.currentStart = newStart;
            engine.resizeClipOnTrack(d.trackId, d.clipIndex, newStart, d.currentLength);
            return;
        }
        case DragMode::TrimLeft:
        {
            // Track the clip edge incrementally; keep a minimum length. The
            // edge also never goes left of the source's first sample — a
            // clip at full length cannot grow (everything left of the
            // source start is silence), and a previously trimmed edge can
            // only be restored up to the full content.
            const juce::int64 clipEnd = d.currentStart + d.currentLength;
            const juce::int64 newStart = juce::jmax<juce::int64>(
                d.trimStartLimit,
                juce::jmin<juce::int64>(clipEnd - (juce::int64) minClipLength, mouseSample));
            d.currentStart = newStart;
            d.currentLength = clipEnd - newStart;
            engine.resizeClipOnTrack(d.trackId, d.clipIndex, d.currentStart, d.currentLength);
            return;
        }
        case DragMode::TrimRight:
        {
            // The right edge never goes past the source's end (trimming
            // hides and reveals content; anything beyond would only play
            // silence). The minimum length still applies, but the source
            // bound always wins — a clip at full length cannot grow.
            const juce::int64 newEnd = juce::jmin<juce::int64>(
                d.trimEndLimit,
                juce::jmax<juce::int64>(d.currentStart + (juce::int64) minClipLength, mouseSample));
            d.currentLength = newEnd - d.currentStart;
            engine.resizeClipOnTrack(d.trackId, d.clipIndex, d.currentStart, d.currentLength);
            return;
        }
        case DragMode::FadeIn:
        {
            // Fade length = clip head to the mouse, clamped to half the clip
            // (setClipFades clamps the same way); the other fade keeps its
            // value captured at drag start.
            const juce::int64 fadeEnd = juce::jlimit<juce::int64>(
                d.currentStart, d.currentStart + d.currentLength / 2, mouseSample);
            engine.setClipFadesOnTrack(d.trackId, d.clipIndex,
                                       (int) (fadeEnd - d.currentStart), d.keepFadeSamples);
            return;
        }
        case DragMode::FadeOut:
        {
            const juce::int64 fadeStart = juce::jlimit<juce::int64>(
                d.currentStart + d.currentLength / 2, d.currentStart + d.currentLength,
                mouseSample);
            engine.setClipFadesOnTrack(d.trackId, d.clipIndex, d.keepFadeSamples,
                                       (int) (d.currentStart + d.currentLength - fadeStart));
            return;
        }
        default:
            return;
    }
}

void ArrangementView::commitClipDrag()
{
    clipDrag.reset();
    undoScope.reset(); // commits the drag as one undo step
}

void ArrangementView::startFadeDrag(int trackId, int clipIndex, bool fadeIn)
{
    Clip c;
    if (!getClip(trackId, clipIndex, c))
        return;

    clipDrag = std::make_unique<ClipDragState>();
    clipDrag->trackId = trackId;
    clipDrag->clipIndex = clipIndex;
    clipDrag->currentStart = c.startTime;
    clipDrag->currentLength = c.length;
    // setClipFadesOnTrack always writes both fades: keep the untouched one
    // at its value from drag start.
    clipDrag->keepFadeSamples = fadeIn ? c.fadeOutSamples : c.fadeInSamples;
    dragMode = fadeIn ? DragMode::FadeIn : DragMode::FadeOut;
    undoScope = std::make_unique<ProjectManager::UndoScope>(projectManager);
}

int ArrangementView::envelopePointIndexAt(juce::Point<float> pos, const Clip& clip,
                                          int lane, const juce::Rectangle<int>& laneRect) const
{
    // Gain adjustment off = the curve is hidden and must not be grabbable
    // (drag / right-click delete / double-click insertion all gate here).
    if (!clip.gainEnvelopeEnabled)
        return -1;
    constexpr float grabRadius = 5.0f;
    const float top = (float) laneRect.getY() + clipInset;
    const float h = (float) laneRect.getHeight() - 2.0f * clipInset;
    for (size_t i = 0; i < clip.gainEnvelope.size(); ++i)
    {
        const auto& pt = clip.gainEnvelope[i];
        const float x = sampleToX(clip.startTime + pt.time);
        const float y = top + h * (1.0f - pt.gain / 2.0f);
        if (std::abs(x - pos.x) <= grabRadius && std::abs(y - pos.y) <= grabRadius)
            return (int) i;
    }
    return -1;
}

void ArrangementView::startEnvelopeDrag(int trackId, int clipIndex, int pointIndex,
                                        int lane, const Clip& clip)
{
    if (pointIndex < 0 || pointIndex >= (int) clip.gainEnvelope.size())
        return;

    envelopeDrag = std::make_unique<EnvelopeDragState>();
    envelopeDrag->trackId = trackId;
    envelopeDrag->clipIndex = clipIndex;
    envelopeDrag->originalTime = clip.gainEnvelope[(size_t) pointIndex].time;
    // The drag clamps the time between the neighbours (inclusive of the
    // point's own time, so it never reorders the envelope).
    if (pointIndex > 0)
        envelopeDrag->minTime = clip.gainEnvelope[(size_t) (pointIndex - 1)].time + 1;
    if (pointIndex + 1 < (int) clip.gainEnvelope.size())
        envelopeDrag->maxTime = clip.gainEnvelope[(size_t) (pointIndex + 1)].time - 1;
    else
        envelopeDrag->maxTime = clip.length;
    dragMode = DragMode::EnvelopePoint;
    undoScope = std::make_unique<ProjectManager::UndoScope>(projectManager);
}

void ArrangementView::updateEnvelopeDrag(const juce::MouseEvent& e)
{
    if (envelopeDrag == nullptr)
        return;
    auto& d = *envelopeDrag;

    const juce::int64 time = juce::jlimit(d.minTime, d.maxTime,
                                          xToSample((float) e.position.x));
    const auto laneRect = laneRectFor(laneForY((float) e.position.y), contentRect());
    const float top = (float) laneRect.getY() + clipInset;
    const float h = (float) laneRect.getHeight() - 2.0f * clipInset;
    const float gain = juce::jlimit(0.0f, 2.0f,
                                    2.0f * (top + h - (float) e.position.y) / h);

    // The envelope is keyed by time: move the point by delete-at-old-time +
    // upsert-at-new-time (two snapshot swaps; cheap for a mouse drag).
    engine.removeClipEnvelopePointOnTrack(d.trackId, d.clipIndex, d.originalTime);
    engine.setClipEnvelopePointOnTrack(d.trackId, d.clipIndex, time, gain);
    d.originalTime = time;
    d.time = time;   // the current drag position, for the readout tip
    d.gain = gain;
    repaint();
}

void ArrangementView::commitEnvelopeDrag()
{
    envelopeDrag.reset();
    undoScope.reset(); // one undo step for the whole gesture
}

void ArrangementView::addEnvelopePoint(int trackId, int clipIndex, juce::Point<float> pos,
                                       int lane)
{
    Clip clip;
    if (!getClip(trackId, clipIndex, clip))
        return;

    const juce::int64 time = juce::jlimit<juce::int64>(
        0, clip.length, xToSample(pos.x) - clip.startTime);
    const auto laneRect = laneRectFor(lane, contentRect());
    const float top = (float) laneRect.getY() + clipInset;
    const float h = (float) laneRect.getHeight() - 2.0f * clipInset;
    const float gain = juce::jlimit(0.0f, 2.0f, 2.0f * (top + h - pos.y) / h);

    ProjectManager::UndoScope scope(projectManager);
    engine.setClipEnvelopePointOnTrack(trackId, clipIndex, time, gain);
    repaint();
}

void ArrangementView::toggleClipGainAdjustment(int trackId, int clipIndex)
{
    Clip clip;
    if (!getClip(trackId, clipIndex, clip))
        return;

    ProjectManager::UndoScope scope(projectManager);
    // Enabling seeds a flat unity curve when the clip has no points (the
    // volume stays unchanged until the user moves it); disabling keeps the
    // points but makes the envelope inert — the curve disappears and the
    // waveform / volume return to the flat clip.level.
    engine.setClipEnvelopeEnabledOnTrack(trackId, clipIndex, !clip.gainEnvelopeEnabled);
    repaint();
}

void ArrangementView::findEnvelopeHover(juce::Point<float> pos)
{
    envelopeHover.reset();

    // Only the normal tool, and only outside automation edit mode (clips
    // are locked there) — same gating as the fade-handle hover.
    if (tool != Tool::Normal)
        return;
    auto* track = trackForLane(laneForY(pos.y));
    if (track == nullptr || !track->getSelectedAutomationParam().isEmpty())
        return;

    int clipIndex = -1;
    bool onLeft = false, onRight = false, onFadeIn = false, onFadeOut = false;
    if (!findClipAt(pos, clipIndex, onLeft, onRight, onFadeIn, onFadeOut))
        return;

    Clip clip;
    if (!getClip(track->getId(), clipIndex, clip) || !clip.gainEnvelopeEnabled)
        return; // hidden points of a disabled envelope are not hoverable

    const int lane = laneForY(pos.y);
    const int idx = envelopePointIndexAt(pos, clip, lane, laneRectFor(lane, contentRect()));
    if (idx < 0)
        return;
    envelopeHover = std::make_unique<EnvelopeHover>(
        EnvelopeHover{ track->getId(), clipIndex, idx,
                       clip.gainEnvelope[(size_t) idx].time });
}

void ArrangementView::startEnvelopeValueEdit(int trackId, int clipIndex, int pointIndex,
                                             int lane, const Clip& clip)
{
    // Overlay text box over the point (right-click; RenameOverlay, Enter /
    // focus loss commits): the initial text is the same dB readout the drag
    // tip shows, parsed back with the mixer fader input rules (UiDesign.md
    // §8.2). A rejected parse commits nothing, so the point keeps its
    // value; a valid edit upserts at the point's own time (setEnvelopePoint
    // replaces an existing point there), one undo step.
    const auto& pt = clip.gainEnvelope[(size_t) pointIndex];
    const float x = sampleToX(clip.startTime + pt.time);
    const auto laneRect = laneRectFor(lane, contentRect());
    const float top = (float) laneRect.getY() + clipInset;
    const float h = (float) laneRect.getHeight() - 2.0f * clipInset;
    const float y = top + h * (1.0f - pt.gain / 2.0f);
    const auto font = MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs);
    envelopeValueEditor.show(*this, juce::Rectangle<int>((int) x - 46, (int) y - 12, 92, 24),
                             UiHelpers::formatFaderValue(pt.gain), font,
                             [this, trackId, clipIndex, time = pt.time](const juce::String& typed)
                             {
                                 float gain;
                                 if (!UiHelpers::parseFaderInput(typed, gain))
                                     return;
                                 ProjectManager::UndoScope scope(projectManager);
                                 engine.setClipEnvelopePointOnTrack(trackId, clipIndex, time, gain);
                             });
}

void ArrangementView::splitSelectedAtPlayhead(int trackId, int clipIndex, bool multi)
{
    if (multi)
        splitClipSet(selectedClips, engine.getPosition());
    else
        splitClipSet({ ClipSelection{ trackId, clipIndex } }, engine.getPosition());
}

void ArrangementView::splitSelectedAtLoop(int trackId, int clipIndex, bool multi)
{
    if (!engine.isLoopEnabled())
        return;
    const auto targets = multi ? selectedClips
                               : std::vector<ClipSelection>{ { trackId, clipIndex } };

    ProjectManager::UndoScope scope(projectManager);
    // Splitting inserts clips and shifts later indices: process per track in
    // descending clip index order so the pending splits keep their indices.
    std::vector<int> trackIds;
    for (const auto& sel : targets)
        if (std::find(trackIds.begin(), trackIds.end(), sel.trackId) == trackIds.end())
            trackIds.push_back(sel.trackId);
    for (const int tid : trackIds)
    {
        std::vector<int> indices;
        for (const auto& sel : targets)
            if (sel.trackId == tid)
                indices.push_back(sel.clipIndex);
        std::sort(indices.rbegin(), indices.rend());

        for (const int index : indices)
        {
            Clip c;
            if (!getClip(tid, index, c))
                continue;
            const auto clipEnd = c.startTime + c.length;
            // Ascending: split at loopStart first; the loopEnd split then
            // targets the new second half (index shifts by one).
            int idx = index;
            if (engine.getLoopStart() > c.startTime && engine.getLoopStart() < clipEnd)
            {
                idx = engine.splitClipOnTrack(tid, idx, engine.getLoopStart());
                if (idx < 0)
                    continue;
                Clip second;
                if (!getClip(tid, idx, second))
                    continue;
                if (engine.getLoopEnd() > second.startTime
                    && engine.getLoopEnd() < second.startTime + second.length)
                    engine.splitClipOnTrack(tid, idx, engine.getLoopEnd());
            }
            else if (engine.getLoopEnd() > c.startTime && engine.getLoopEnd() < clipEnd)
            {
                engine.splitClipOnTrack(tid, idx, engine.getLoopEnd());
            }
        }
    }
}

void ArrangementView::splitClipSet(const std::vector<ClipSelection>& targets,
                                   juce::int64 splitTime)
{
    ProjectManager::UndoScope scope(projectManager);
    // Splitting inserts a clip and shifts later indices: process per track in
    // descending clip index order so the pending splits keep their indices.
    std::vector<int> trackIds;
    for (const auto& sel : targets)
        if (std::find(trackIds.begin(), trackIds.end(), sel.trackId) == trackIds.end())
            trackIds.push_back(sel.trackId);
    for (const int tid : trackIds)
    {
        std::vector<int> indices;
        for (const auto& sel : targets)
            if (sel.trackId == tid)
                indices.push_back(sel.clipIndex);
        std::sort(indices.rbegin(), indices.rend());
        for (const int index : indices)
            engine.splitClipOnTrack(tid, index, splitTime);
    }
}

void ArrangementView::toggleMutedForSelection(int trackId, int clipIndex, bool multi)
{
    ProjectManager::UndoScope scope(projectManager);
    const auto apply = [this](const ClipSelection& sel)
    {
        Clip c;
        if (getClip(sel.trackId, sel.clipIndex, c))
            engine.setClipMutedOnTrack(sel.trackId, sel.clipIndex, !c.muted);
    };
    if (multi)
        for (const auto& sel : selectedClips)
            apply(sel);
    else
        apply({ trackId, clipIndex });
}

void ArrangementView::toggleReversedForSelection(int trackId, int clipIndex, bool multi)
{
    ProjectManager::UndoScope scope(projectManager);
    const auto apply = [this](const ClipSelection& sel)
    {
        Clip c;
        if (getClip(sel.trackId, sel.clipIndex, c))
            engine.setClipReversedOnTrack(sel.trackId, sel.clipIndex, !c.reversed);
    };
    if (multi)
        for (const auto& sel : selectedClips)
            apply(sel);
    else
        apply({ trackId, clipIndex });
}

void ArrangementView::copyClipSelection()
{
    clipClipboard.clear();
    for (const auto& sel : selectedClips)
    {
        Clip c;
        if (getClip(sel.trackId, sel.clipIndex, c))
            clipClipboard.push_back(c);
    }
}

void ArrangementView::cutClipSelection()
{
    if (selectedClips.empty())
        return;
    copyClipSelection();
    deleteSelectedClips(); // one undo step (deleteSelectedClips owns its scope)
}

void ArrangementView::pasteClipboard()
{
    if (clipClipboard.empty())
        return;

    // Target track: the last selected clip's track, else the last selected
    // track, else the first audio track (mainstream DAWs paste onto the
    // selected track; the fallbacks keep the shortcut useful with no
    // selection).
    int targetTrackId = selectedClip.trackId;
    if (targetTrackId < 0 && !selectedTracks.empty())
        targetTrackId = selectedTracks.back();
    auto* track = engine.getTrack(targetTrackId);
    if (track == nullptr)
    {
        for (auto* t : engine.getAllTracks())
        {
            if (t->getType() == Track::Type::Audio)
            {
                track = t;
                targetTrackId = t->getId();
                break;
            }
        }
    }
    if (track == nullptr || track->getType() == Track::Type::Group
        || track->getType() == Track::Type::FX)
        return;

    ProjectManager::UndoScope scope(projectManager);
    // The first clip starts at the snapped playhead; the rest keep their
    // relative offsets. The copies share the source clips' samples/peaks
    // (shared_ptr 鈥?no audio copy).
    const juce::int64 base = snapTime(engine.getPosition());
    const juce::int64 firstStart = clipClipboard.front().startTime;
    for (const auto& c : clipClipboard)
    {
        Clip copy = c;
        copy.startTime = juce::jmax<juce::int64>(0, base + (c.startTime - firstStart));
        engine.addClipToTrack(targetTrackId, copy);
    }
    repaint();
}

//==============================================================================
// Clip toolbar actions (UiDesign.md 搂6.8): the toolbar modules' queries and
// batch operations. All of them act on the whole multi-selection.

bool ArrangementView::isPrimaryClipReversed() const
{
    if (selectedClip.trackId < 0)
        return false;
    Clip c;
    return getClip(selectedClip.trackId, selectedClip.clipIndex, c) && c.reversed;
}

bool ArrangementView::hasCrossfadeCandidate() const
{
    if (selectedClip.trackId < 0)
        return false;
    Clip c;
    if (!getClip(selectedClip.trackId, selectedClip.clipIndex, c))
        return false;
    auto* track = engine.getTrack(selectedClip.trackId);
    if (track == nullptr)
        return false;
    const auto clipEnd = c.startTime + c.length;
    bool found = false;
    track->forEachClip([&](int i, const Clip& other)
    {
        if (found || i == selectedClip.clipIndex)
            return;
        if (other.startTime < clipEnd && other.startTime + other.length > c.startTime)
            found = true;
    });
    return found;
}

void ArrangementView::toolbarToggleReversed()
{
    if (selectedClips.empty())
        return;
    toggleReversedForSelection(selectedClip.trackId, selectedClip.clipIndex,
                               selectedClips.size() > 1);
}

void ArrangementView::toolbarNormalize()
{
    if (selectedClips.empty())
        return;
    openClipValueEditor(juce::translate("Normalize (dBFS)"), -60.0, 0.0, -1.0,
        [this](double v)
        {
            for (const auto& sel : selectedClips)
                engine.normalizeClipOnTrack(sel.trackId, sel.clipIndex, (float) v);
        });
}

void ArrangementView::toolbarStretch()
{
    if (selectedClips.empty())
        return;
    openClipValueEditor(juce::translate("Time Stretch (factor)"), 0.25, 4.0, 1.0,
        [this](double v)
        {
            for (const auto& sel : selectedClips)
                engine.stretchClipOnTrack(sel.trackId, sel.clipIndex, v);
        });
}

void ArrangementView::toolbarPitchShift()
{
    if (selectedClips.empty())
        return;
    openClipValueEditor(juce::translate("Pitch Shift (semitones)"), -12.0, 12.0, 0.0,
        [this](double v)
        {
            for (const auto& sel : selectedClips)
                engine.pitchShiftClipOnTrack(sel.trackId, sel.clipIndex, v);
        });
}

void ArrangementView::toolbarCrossfade()
{
    if (selectedClips.empty())
        return;
    ProjectManager::UndoScope scope(projectManager);
    // Every selected clip crossfades against the first overlapping clip on
    // its own track (selected or not); re-crossfading an already-faded pair
    // is a no-op in effect (the overlap fades are set again).
    for (const auto& sel : selectedClips)
    {
        Clip c;
        if (!getClip(sel.trackId, sel.clipIndex, c))
            continue;
        auto* track = engine.getTrack(sel.trackId);
        if (track == nullptr)
            continue;
        const auto clipEnd = c.startTime + c.length;
        int overlapIndex = -1;
        track->forEachClip([&](int i, const Clip& other)
        {
            if (overlapIndex >= 0 || i == sel.clipIndex)
                return;
            if (other.startTime < clipEnd
                && other.startTime + other.length > c.startTime)
                overlapIndex = i;
        });
        if (overlapIndex >= 0)
            engine.createCrossfadeOnTrack(sel.trackId, sel.clipIndex, overlapIndex);
    }
    repaint();
}

void ArrangementView::deleteSelectedClip()
{
    deleteClip(selectedClip.trackId, selectedClip.clipIndex);
}

void ArrangementView::deleteSelectedClips()
{
    if (selectedClips.empty())
        return;

    // Removing clips shifts the indices on each track: delete per track in
    // descending index order so the earlier indices stay valid. One undo
    // step for the whole batch.
    ProjectManager::UndoScope scope(projectManager);
    std::vector<int> trackIds;
    for (const auto& sel : selectedClips)
        if (std::find(trackIds.begin(), trackIds.end(), sel.trackId) == trackIds.end())
            trackIds.push_back(sel.trackId);
    for (const int tid : trackIds)
    {
        std::vector<int> indices;
        for (const auto& sel : selectedClips)
            if (sel.trackId == tid)
                indices.push_back(sel.clipIndex);
        std::sort(indices.rbegin(), indices.rend()); // descending: high index first
        for (const int index : indices)
            engine.removeClipFromTrack(tid, index);
    }
    selectedClip = ClipSelection{};
    selectedClips.clear();
}

void ArrangementView::deleteClip(int trackId, int clipIndex)
{
    ProjectManager::UndoScope scope(projectManager);
    engine.removeClipFromTrack(trackId, clipIndex);
    if (selectedClip.trackId == trackId && selectedClip.clipIndex == clipIndex)
        selectedClip = ClipSelection{};
    const ClipSelection sel{ trackId, clipIndex };
    const auto it = std::find(selectedClips.begin(), selectedClips.end(), sel);
    if (it != selectedClips.end())
        selectedClips.erase(it);
}

bool ArrangementView::isClipSelected(int trackId, int clipIndex) const
{
    return std::find(selectedClips.begin(), selectedClips.end(),
                     ClipSelection{ trackId, clipIndex }) != selectedClips.end();
}

void ArrangementView::duplicateClip(int trackId, int clipIndex)
{
    Clip copy;
    if (!getClip(trackId, clipIndex, copy))
        return; // one Clip copy; samples are shared_ptr

    copy.startTime = snapTime(copy.startTime + copy.length);
    const juce::int64 srcLen = copy.samples != nullptr
                               ? (juce::int64) copy.samples->getNumSamples() : copy.length;
    // The content window must fit the source (a split half / left-trimmed
    // clip keeps its own sourceOffset; the timeline position is irrelevant —
    // clips may sit anywhere and play silence past the source end).
    if (copy.sourceOffset + copy.length > srcLen)
        copy.length = juce::jmax<juce::int64>(1, srcLen - copy.sourceOffset);
    if (copy.length <= 0)
        return;

    ProjectManager::UndoScope scope(projectManager);
    engine.addClipToTrack(trackId, copy);
}

void ArrangementView::showClipMenu(const juce::MouseEvent& e, int trackId, int clipIndex)
{
    // Fetch the clip's editable values once (no list copy).
    Clip clip;
    const bool found = getClip(trackId, clipIndex, clip);

    // Right-clicking a clip inside a multi-selection acts on the whole
    // selection (the delete item reads "Delete N Clips"); the clip-specific
    // items below still operate on the right-clicked clip.
    const bool inSelection = isClipSelected(trackId, clipIndex);
    const bool multi = inSelection && selectedClips.size() > 1;

    juce::PopupMenu menu;
    menu.addItem(multi
                     ? juce::translate("Delete {1} Clips")
                           .replace("{1}", juce::String((int) selectedClips.size()))
                     : juce::translate("Delete Clip"),
                 [this, multi, trackId, clipIndex]
                 {
                     if (multi)
                         deleteSelectedClips();
                     else
                         deleteClip(trackId, clipIndex);
                 });
    menu.addItem(juce::translate("Duplicate"),
                 [this, trackId, clipIndex] { duplicateClip(trackId, clipIndex); });
    menu.addSeparator();

    // Clipboard: the standard copy/cut/paste triad (the paste item is
    // disabled while the clipboard is empty; the keyboard shortcuts work the
    // same way).
    menu.addItem(juce::translate("Copy"), [this] { copyClipSelection(); });
    menu.addItem(juce::translate("Cut"), [this] { cutClipSelection(); });
    menu.addItem(juce::translate("Paste"), !clipClipboard.empty(), false,
                 [this] { pasteClipboard(); });
    menu.addSeparator();

    // Split: at the playhead (Ctrl+E), and at both loop edges when the loop
    // region intersects the clip. Both act on the whole multi-selection when
    // the clicked clip is part of one (like Delete N Clips).
    menu.addItem(multi ? juce::translate("Split Selected at Playhead")
                       : juce::translate("Split at Playhead"),
                 [this, trackId, clipIndex, multi]
                 { splitSelectedAtPlayhead(trackId, clipIndex, multi); });
    const bool loopIntersects = found && engine.isLoopEnabled()
                                && engine.getLoopStart() < clip.startTime + clip.length
                                && engine.getLoopEnd() > clip.startTime;
    if (loopIntersects)
        menu.addItem(juce::translate("Split at Loop Points"),
                     [this, trackId, clipIndex, multi]
                     { splitSelectedAtLoop(trackId, clipIndex, multi); });
    menu.addSeparator();

    // Clip mute / reverse toggles (multi-selection variants follow the
    // Delete N Clips convention; the labels reflect the clicked clip's
    // state).
    if (found)
    {
        menu.addItem(multi
                         ? (clip.muted ? juce::translate("Unmute {1} Clips")
                                       : juce::translate("Mute {1} Clips"))
                               .replace("{1}", juce::String((int) selectedClips.size()))
                         : (clip.muted ? juce::translate("Unmute Clip")
                                       : juce::translate("Mute Clip")),
                     [this, trackId, clipIndex, multi]
                     { toggleMutedForSelection(trackId, clipIndex, multi); });
        menu.addItem(juce::translate("Reverse"), true, clip.reversed,
                     [this, trackId, clipIndex, multi]
                     { toggleReversedForSelection(trackId, clipIndex, multi); });
        menu.addSeparator();
        // Gain adjustment switch: checked = the in-clip automation curve is
        // active (visible + audible + the waveform follows it). Enabling
        // seeds a flat unity curve when the clip has no points yet;
        // disabling hides the curve and restores the flat clip.level (the
        // points are kept for re-enabling).
        menu.addItem(juce::translate("Gain Adjustment"), true, clip.gainEnvelopeEnabled,
                     [this, trackId, clipIndex]
                     { toggleClipGainAdjustment(trackId, clipIndex); });
        addFadeMenuItem(menu, juce::translate("Fade In"), trackId, clipIndex, clip, true);
        addFadeMenuItem(menu, juce::translate("Fade Out"), trackId, clipIndex, clip, false);

        // Fade shape submenu: applies to both fades of the clip (the
        // drag handles keep the same shape; checked = current shape).
        juce::PopupMenu shapeMenu;
        const char* shapeNames[] = { "Linear", "Logarithmic", "Exponential", "Cosine" };
        for (int s = 0; s < 4; ++s)
        {
            shapeMenu.addItem(juce::translate(shapeNames[s]), true, clip.fadeCurve == s,
                              [this, trackId, clipIndex, s]
                              { engine.setClipFadeCurveOnTrack(trackId, clipIndex, s); });
        }
        menu.addSubMenu(juce::translate("Fade Shape"), shapeMenu);

        // Normalize: scale the clip so its peak reaches the target (the
        // editor opens with -1 dBFS, the common loudness-safe default).
        menu.addItem(juce::translate("Normalize..."), [this, trackId, clipIndex]
        {
            openClipValueEditor(juce::translate("Normalize (dBFS)"), -60.0, 0.0, -1.0,
                [this, trackId, clipIndex](double v)
                { engine.normalizeClipOnTrack(trackId, clipIndex, (float) v); });
        });

        // Crossfade: an overlapping clip on the same track makes the item
        // appear; the pair fades out / in across the overlap.
        auto* track = engine.getTrack(trackId);
        if (track != nullptr)
        {
            const auto clipEnd = clip.startTime + clip.length;
            int overlapIndex = -1;
            track->forEachClip([&](int i, const Clip& other)
            {
                if (overlapIndex >= 0 || i == clipIndex)
                    return;
                if (other.startTime < clipEnd
                    && other.startTime + other.length > clip.startTime)
                    overlapIndex = i;
            });
            if (overlapIndex >= 0)
            {
                menu.addItem(juce::translate("Create Crossfade"),
                             [this, trackId, clipIndex, overlapIndex]
                             {
                                 ProjectManager::UndoScope scope(projectManager);
                                 engine.createCrossfadeOnTrack(trackId, clipIndex, overlapIndex);
                             });
            }
        }

        // Offline content processing: both operations bake a new buffer
        // (undo restores the original audio from the project file).
        menu.addItem(juce::translate("Time Stretch..."), [this, trackId, clipIndex]
        {
            openClipValueEditor(juce::translate("Time Stretch (factor)"), 0.25, 4.0, 1.0,
                [this, trackId, clipIndex](double v)
                { engine.stretchClipOnTrack(trackId, clipIndex, v); });
        });
        menu.addItem(juce::translate("Pitch Shift..."), [this, trackId, clipIndex]
        {
            openClipValueEditor(juce::translate("Pitch Shift (semitones)"), -12.0, 12.0, 0.0,
                [this, trackId, clipIndex](double v)
                { engine.pitchShiftClipOnTrack(trackId, clipIndex, v); });
        });

        // Gain envelope: cleared from the menu (points are added by
        // double-clicking the clip body and dragged directly). Clearing
        // wipes the points AND switches gain adjustment off.
        if (clip.gainEnvelopeEnabled || !clip.gainEnvelope.empty())
        {
            menu.addItem(juce::translate("Clear Envelope"), [this, trackId, clipIndex]
            {
                ProjectManager::UndoScope scope(projectManager);
                engine.clearClipEnvelopeOnTrack(trackId, clipIndex);
            });
        }
    }
    menu.addItem(juce::translate("Clear Fades"), [this, trackId, clipIndex]
    {
        ProjectManager::UndoScope scope(projectManager);
        engine.setClipFadesOnTrack(trackId, clipIndex, 0, 0);
    });
    UiHelpers::showMenuAtMouse(menu, e);
}

void ArrangementView::addFadeMenuItem(juce::PopupMenu& menu, const juce::String& title,
                                      int trackId, int clipIndex, const Clip& clip, bool editIn)
{
    const double sr = engine.getEffectiveSampleRate();
    const int keepSamples = editIn ? clip.fadeOutSamples : clip.fadeInSamples;
    const int editSamples = editIn ? clip.fadeInSamples : clip.fadeOutSamples;
    menu.addItem(title + "...",
                 [this, title, trackId, clipIndex, sr, clip, keepSamples, editSamples, editIn]
    {
        openClipValueEditor(title + " (s)",
            0.0, (double) clip.length / sr,
            (double) editSamples / sr,
            [this, trackId, clipIndex, sr, keepSamples, editIn](double v)
            {
                const int edited = (int) (v * sr);
                engine.setClipFadesOnTrack(trackId, clipIndex,
                    editIn ? edited : keepSamples, editIn ? keepSamples : edited);
            });
    });
}

void ArrangementView::openClipValueEditor(const juce::String& title, double minV, double maxV,
                                          double initial, const std::function<void(double)>& apply)
{
    // Close any editor already open first: its onDone resets the undo scope,
    // so the scopes nest predictably (a replaced editor would otherwise leave
    // the old scope dangling while the new one commits over it).
    if (valueEditor != nullptr)
        valueEditor->dismiss();
    undoScope = std::make_unique<ProjectManager::UndoScope>(projectManager);
    valueEditor = std::make_unique<ValueEditorWindow>(title, minV, maxV, initial, apply,
        [this] { undoScope.reset(); });
}

//==============================================================================
// Value editor window

ArrangementView::ValueEditorWindow::ValueEditorWindow(const juce::String& title, double minV,
                                                      double maxV, double initial,
                                                      std::function<void(double)> onValue,
                                                      std::function<void()> onDone)
    : DocumentWindow(title, MixotypeLookAndFeel::panelColour,
                     juce::DocumentWindow::closeButton),
      onDoneCb(std::move(onDone))
{
    setUsingNativeTitleBar(true);

    // All widgets live on the heap and are owned by the content panel (the
    // window deletes the panel; never mix members with setContentOwned).
    // The panel must be sized before setContentOwned(..., true): resize-to-
    // fit resizes the window to the content's CURRENT size, so a 0x0 panel
    // would collapse the window.
    auto* panel = new juce::Component();
    panel->setSize(244, 44);
    auto* slider = new juce::Slider();
    slider->setRange(minV, maxV, juce::jmax(0.001, (maxV - minV) / 200.0));
    slider->setValue(initial, juce::dontSendNotification);
    slider->setTextBoxStyle(juce::Slider::TextBoxLeft, false, 70, 20);
    slider->onValueChange = [slider, onValue] { onValue(slider->getValue()); };
    slider->setBounds(8, 10, 170, 24);
    panel->addAndMakeVisible(slider);

    auto* ok = new juce::TextButton(juce::translate("OK"));
    ok->setBounds(186, 10, 50, 24);
    ok->onClick = [this] { dismiss(); };
    panel->addAndMakeVisible(ok);

    setContentOwned(panel, true);
    setResizable(false, false);
    // Re-assert the size after the content is attached (see the note above).
    setSize(244, 44);
    centreWithSize(244, 44);
    setVisible(true);
}

void ArrangementView::ValueEditorWindow::closeButtonPressed()
{
    dismiss();
}

void ArrangementView::ValueEditorWindow::dismiss()
{
    if (onDoneCb != nullptr)
    {
        const auto cb = onDoneCb;
        onDoneCb = nullptr;
        cb();
    }
    setVisible(false);
}

//==============================================================================
// File drag & drop

bool ArrangementView::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
        if (juce::File(f).exists())
            return true;
    return false;
}

void ArrangementView::fileDragEnter(const juce::StringArray& files, int x, int y)
{
    dragOver = true;
    dragFiles = files;
    dragLengths.clear();
    dragLengths.reserve(files.size());
    const double targetRate = engine.getEffectiveSampleRate();
    for (const auto& f : files)
        dragLengths.push_back(AudioFileUtils::getLengthInSamplesOf(juce::File(f), targetRate));
    dragOverPos = { x, y };
    repaint();
}

void ArrangementView::fileDragMove(const juce::StringArray&, int x, int y)
{
    dragOverPos = { x, y };
    repaint();
}

void ArrangementView::fileDragExit(const juce::StringArray&)
{
    dragOver = false;
    dragFiles.clear();
    dragLengths.clear();
    repaint();
}

std::vector<int> ArrangementView::dropTargetLanes(const std::vector<Track*>& tracks,
                                                  const juce::StringArray& files, int y) const
{
    // The first file lands on the track under the cursor; the rest continue
    // down the track order, skipping group/FX tracks (they carry only routed
    // audio, never clips). Lanes beyond the current track count mean "a new
    // track will be created there, appended at the end of the order". The
    // drag preview and filesDropped share this, so the preview shows exactly
    // where the files will land.
    std::vector<int> lanes;
    lanes.reserve(files.size());

    const auto carriesClips = [](const Track* t)
    {
        return t->getType() != Track::Type::Group && t->getType() != Track::Type::FX;
    };

    int cursor = laneForY((float) y);
    if (cursor >= 0 && cursor < (int) tracks.size() && !carriesClips(tracks[cursor]))
        return {}; // the whole drop is rejected

    int newTracksPlanned = 0;
    for (int i = 0; i < files.size(); ++i)
    {
        while (cursor >= 0 && cursor < (int) tracks.size() && !carriesClips(tracks[cursor]))
            ++cursor;

        if (cursor >= 0 && cursor < (int) tracks.size())
        {
            lanes.push_back(cursor);
            ++cursor;
        }
        else
        {
            lanes.push_back((int) tracks.size() + newTracksPlanned);
            ++newTracksPlanned;
        }
    }
    return lanes;
}

void ArrangementView::filesDropped(const juce::StringArray& files, int x, int y)
{
    dragOver = false;
    dragFiles.clear();
    dragLengths.clear();

    // All files land at the mouse position (snapped), one per track, on the
    // lanes the drag preview showed. The drop only places SKELETON clips
    // (no audio yet, with a loading icon); the actual import (copy +
    // resample) runs on a background thread, one file at a time 鈥?see
    // ProjectManager::scanAndEnqueueLoadingClips, which the view's timer
    // calls every tick.
    auto tracks = engine.getAllTracks();
    const auto lanes = dropTargetLanes(tracks, files, y);
    if (lanes.empty())
    {
        MessageDialog::showWarning(juce::translate("Import failed"),
                                   juce::translate("Group and FX tracks cannot hold audio "
                                                   "clips."));
        return;
    }

    const juce::int64 time = snapTime(juce::jmax<juce::int64>(0, xToSample((float) x)));
    const double targetRate = engine.getEffectiveSampleRate();

    ProjectManager::UndoScope scope(projectManager);

    // Create the tracks the preview promised with ONE topology update
    // (per-track rebuilds would stall the UI when dropping many files onto
    // an empty area). New tracks are appended, so they land exactly on the
    // lanes computed above; each takes the name of the first file on it and
    // its working mode from that file's channel count (a mono file makes a
    // mono track, anything else a stereo one - a drag-created track follows
    // the audio that created it, UiDesign.md 搂6.4). The header channel count
    // is authoritative for the mode; the loader later fills the samples.
    const int newTrackCount = juce::jmax(0, lanes.back() - (int) tracks.size() + 1);
    if (newTrackCount > 0)
    {
        const auto created = engine.addTracks(newTrackCount);
        for (int k = 0; k < newTrackCount; ++k)
        {
            const int lane = (int) tracks.size() + k;
            for (int i = 0; i < (int) files.size(); ++i)
                if (lanes[i] == lane)
                {
                    const juce::File file(files[i]);
                    created[k]->setName(file.getFileNameWithoutExtension());
                    // Header channel count: exactly one channel -> mono, anything
                    // else (stereo/multichannel, or an unreadable header -> 0)
                    // defaults to stereo.
                    created[k]->setWorkingMode(
                        AudioFileUtils::getChannelCountOf(file) == 1
                            ? Track::WorkingMode::Mono
                            : Track::WorkingMode::Stereo);
                    break;
                }
        }
        tracks = engine.getAllTracks();
    }

    for (int i = 0; i < (int) files.size(); ++i)
    {
        const juce::File file(files[i]);

        // Skeleton: length estimated from the file header so the clip's
        // extent matches the real audio (SRC ratio included); the loader
        // fills in the exact length once the import finished.
        Clip clip;
        // Reserve the final stored path NOW (a relative Audio/ destination
        // when the import policy copies, the source path otherwise): the
        // loader copies to exactly this path, so a save during the load
        // already writes the final path into the .mxp.
        clip.filePath = projectManager.reserveImportPath(file);
        clip.startTime = time;
        clip.length = juce::jmax<juce::int64>(1,
            AudioFileUtils::getLengthInSamplesOf(file, targetRate));
        clip.loading = true;
        clip.copyOnImport = true; // dropped file: copy into Audio/ on load (import policy)
        clip.importSourceFile = file.getFullPathName(); // where the copy comes from
        engine.addClipToTrack(tracks[lanes[i]]->getId(), clip);
    }
}

int ArrangementView::importFileAt(const juce::File& file, int trackId, juce::int64 time)
{
    if (!file.existsAsFile())
        return -1;

    // Shared import path: copies the original into the project Audio/ folder
    // and resamples to the playback sample rate (SRC cache) if needed.
    const int clipIndex = projectManager.importClip(trackId, file, time, 1.0f);
    if (clipIndex >= 0)
        MIXO_LOG("arrangement: imported " << file.getFileName() << " -> track " << trackId
                << " at " << time);
    return clipIndex;
}

bool ArrangementView::getClip(int trackId, int clipIndex, Clip& out) const
{
    auto* track = engine.getTrack(trackId);
    if (track == nullptr)
        return false;
    bool found = false;
    track->forEachClip([&](int i, const Clip& clip)
    {
        if (i == clipIndex)
        {
            out = clip;
            found = true;
        }
    });
    return found;
}
