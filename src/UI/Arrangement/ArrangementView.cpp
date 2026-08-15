// The arrangement view: one lane per track showing clip rectangles with
// waveform thumbnails, the automation envelope for the selected parameter,
// a time ruler (bar/beat or seconds) and a moving playhead.
//
// This file holds the view's core: lifecycle, layout, geometry, scrollbars,
// zoom/navigation state and the paint entry point. The heavy feature areas
// live in sibling files:
//   - ArrangementViewRendering.cpp      — ruler/lane/clip/waveform/automation drawing
//   - ArrangementViewEditing.cpp        — mouse/keyboard interaction, clip editing, file import
//   - ArrangementViewAutomationEditing.cpp — envelope point editing
#include "ArrangementView.h"
#include "ArrangementBottomBar.h"
#include "../Windows/ChromeWindow.h"
#include "../MixotypeLookAndFeel.h"
#include <algorithm>

namespace
{
    // .mxp element identifier for per-track view state (ProjectFileFormat.md
    // §4; the format's identifiers live in ProjectManager.cpp).
    const juce::Identifier viewStateTrackTag("Track");
}

ArrangementView::ArrangementView(Engine& e, ProjectManager& pm) : engine(e), projectManager(pm)
{
    setWantsKeyboardFocus(true);
    startTimerHz(30);

    addAndMakeVisible(vScrollBar);
    vScrollBar.addListener(this);
    // Visibility is managed explicitly in updateScrollbars(); otherwise the
    // built-in auto-hide hides the bar whenever the content fits the view.
    vScrollBar.setAutoHide(false);
    // The horizontal timeline scrollbar + the bottom zoom strip controls
    // live in ArrangementBottomBar (a full-width component owned by
    // MainContent); the view drives them through its bottomBar pointer.

    // Waveform-height strip (right, vertical): zooms the waveform inside
    // clips on the vertical axis; the minimum is the original size.
    heightSlider.setSliderStyle(juce::Slider::LinearVertical);
    heightSlider.setRange(minWaveformZoom, maxWaveformZoom, 0.01);
    heightSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    heightSlider.setValue(waveformZoom, juce::dontSendNotification);
    heightSlider.onDragStart = [this] { heightSliderDragging = true; };
    heightSlider.onValueChange = [this]
    {
        waveformZoom = juce::jlimit(minWaveformZoom, maxWaveformZoom,
                                    heightSlider.getValue());
        repaint();
    };
    heightSlider.onDragEnd = [this] { heightSliderDragging = false; };
    addAndMakeVisible(heightSlider);
}

ArrangementView::~ArrangementView() { stopTimer(); }

//==============================================================================

int ArrangementView::laneForY(float y) const
{
    // Cumulative lane heights (per-track overrides): binary search the lane
    // tops. Positions above the first lane read as lane 0; beyond the last
    // lane the result is the track count ("a new track is appended there",
    // used by the drop preview).
    const double pos = (double) y - rulerHeight + verticalScroll;
    if (laneTops.empty() || pos < 0.0)
        return 0;
    const double totalH = laneTops.back() + laneHeights.back();
    if (pos >= totalH)
        return (int) laneTops.size();
    return (int) (std::upper_bound(laneTops.begin(), laneTops.end(), pos)
                  - laneTops.begin()) - 1;
}

Track* ArrangementView::trackForLane(int lane) const
{
    const auto tracks = engine.getAllTracks();
    return (lane >= 0 && lane < (int) tracks.size()) ? tracks[lane] : nullptr;
}

juce::Rectangle<int> ArrangementView::contentRect() const
{
    // The right strip holds the height slider + vertical scrollbar, so the
    // content rect is stable (independent of scrollbar visibility). The
    // bottom zoom strip is no longer inside this view — it lives in
    // ArrangementBottomBar, below the view's bounds.
    auto r = getLocalBounds();
    r.removeFromRight(heightStripWidth);
    return r;
}

double ArrangementView::samplesPerBeat() const
{
    const double sampleRate = engine.getEffectiveSampleRate();
    const double bpm = juce::jmax(1.0, engine.getBPM());
    return sampleRate * 60.0 / bpm;
}

juce::int64 ArrangementView::snapTime(juce::int64 sample) const
{
    // Snap candidates from the enabled modes (UiDesign.md §6.8): the grid
    // (bar/beat lines at the chosen precision) and/or the audio-clip edges
    // (start and end within the pixel tolerance) — the nearest candidate
    // wins. With no mode enabled, snapping is off (identity).
    juce::int64 best = sample;
    juce::int64 bestDist = std::numeric_limits<juce::int64>::max();

    if (snapModeGrid && snapDivisor > 0)
    {
        // Grid in quarter-note beats: 16 -> beat/4, 8 -> beat/2, 4 -> beat,
        // 2 -> 2 beats, 1 -> whole bar (4 beats).
        const double gridSamples = samplesPerBeat() * 4.0 / snapDivisor;
        if (gridSamples > 0.0)
        {
            best = (juce::int64) std::round(sample / gridSamples) * (juce::int64) gridSamples;
            bestDist = std::abs(best - sample);
        }
    }

    if (snapModeClips)
    {
        // Clip-edge snapping: every clip's start and end within the
        // tolerance. Dragging a clip snaps to its own edges too — they
        // coincide with the grab offset, so the snap is a no-op there.
        const juce::int64 tolerance = (juce::int64) (edgeSnapPixels * samplesPerPixel);
        const auto consider = [&](juce::int64 candidate)
        {
            const auto dist = std::abs(candidate - sample);
            if (dist <= tolerance && dist < bestDist)
            {
                best = candidate;
                bestDist = dist;
            }
        };
        for (auto* track : engine.getAllTracks())
        {
            track->forEachClip([&](int, const Clip& clip)
            {
                consider(clip.startTime);
                consider(clip.startTime + clip.length);
            });
        }
    }
    return best;
}

juce::int64 ArrangementView::projectEnd() const
{
    // The timeline's maximum range: the project duration (a project property,
    // Preferences > Projects) or the last clip end, whichever is later —
    // clips dragged beyond the duration grow the range.
    juce::int64 end = projectManager.getProjectDuration();
    for (auto* track : engine.getAllTracks())
        track->forEachClip([&end](int, const Clip& clip)
        {
            end = juce::jmax(end, clip.startTime + clip.length);
        });
    return end;
}

juce::int64 ArrangementView::timelineEnd() const
{
    // The horizontal range ceiling: the project end (duration or last clip,
    // whichever is later) plus a one-minute tail of empty timeline — the
    // same bound the engine uses to stop the transport
    // (Engine::timelineTailSeconds), so playback never runs past the range.
    return projectEnd() + (juce::int64) (engine.getEffectiveSampleRate()
                                         * Engine::timelineTailSeconds);
}

juce::Rectangle<int> ArrangementView::laneRectFor(int lane, juce::Rectangle<int> content) const
{
    return juce::Rectangle<int>(0, rulerHeight + (int) std::round(laneTopAt(lane))
                                    - (int) verticalScroll,
                                content.getWidth(), (int) std::round(laneHeightAt(lane)));
}

bool ArrangementView::findClipAt(juce::Point<float> pos, int& clipIndexOut,
                                 bool& onLeftEdge, bool& onRightEdge,
                                 bool& onFadeIn, bool& onFadeOut) const
{
    auto* track = trackForLane(laneForY(pos.y));
    if (track == nullptr)
        return false;

    bool found = false;
    track->forEachClip([&](int i, const Clip& clip)
    {
        if (found)
            return;
        const auto xRange = clipXRange(clip);
        if (pos.x >= xRange.getStart() - clipEdgeHitTolerance
            && pos.x <= xRange.getEnd() + clipEdgeHitTolerance)
        {
            clipIndexOut = i;
            onLeftEdge = std::abs(pos.x - xRange.getStart()) < pointHitTolerance;
            onRightEdge = std::abs(pos.x - xRange.getEnd()) < pointHitTolerance;
            // Fade-handle grab zones: the clip's top corners. A corner
            // handle overlaps the edge-trim zone; the handle wins (it is
            // checked first in mouseDown).
            onFadeIn = false;
            onFadeOut = false;
            if (pos.y >= laneTopY(laneForY(pos.y)) + clipInset
                && pos.y <= laneTopY(laneForY(pos.y)) + clipInset + fadeHandleHitSize)
            {
                // The grab zones follow the handles: a square from the fade
                // curve's top end inward (the fade end for the fade-in, the
                // fade start for the fade-out), so the handle stays grabbable
                // wherever the fade length puts it.
                const float fadeInX = sampleToX(clip.startTime + clip.fadeInSamples);
                const float fadeOutX = sampleToX(clip.startTime + clip.length - clip.fadeOutSamples);
                onFadeIn = pos.x >= fadeInX
                           && pos.x <= fadeInX + fadeHandleHitSize;
                onFadeOut = pos.x <= fadeOutX
                            && pos.x >= fadeOutX - fadeHandleHitSize;
            }
            found = true;
        }
    });
    return found;
}

void ArrangementView::refreshTexts()
{
    repaint(); // the "Height" lane strip label is translated in paint()
}

void ArrangementView::resized()
{
    // The bottom strip (zoom slider + h-scrollbar) lives in
    // ArrangementBottomBar, laid out below this view by MainContent; this
    // view only lays out the right strip: waveform-height slider at the top,
    // the vertical scrollbar filling the remaining height.
    heightSlider.setBounds(getWidth() - heightStripWidth, heightStripLabelHeight,
                           heightStripWidth, heightSliderHeight);
    vScrollBar.setBounds(getWidth() - heightStripWidth
                             + (heightStripWidth - scrollbarThickness) / 2,
                         heightStripLabelHeight + heightSliderHeight,
                         scrollbarThickness,
                         juce::jmax(0, getHeight() - heightStripLabelHeight
                                          - heightSliderHeight));

    updateScrollbars();
}

void ArrangementView::timerCallback()
{
    // Skip the per-tick sync while a window drag runs in the message loop:
    // this tick work is what made OS-driven window drags stutter.
    if (ChromeWindow::isAnyWindowBeingDragged())
        return;

    // Drop stale selections (tracks / clips deleted or the track gone): the
    // multi-selection can lose members through batch deletes, undo/redo or
    // project loads without any click-driven prune.
    for (auto it = selectedTracks.begin(); it != selectedTracks.end();)
        it = engine.getTrack(*it) == nullptr ? selectedTracks.erase(it) : it + 1;
    if (selectedTrackId >= 0 && engine.getTrack(selectedTrackId) == nullptr)
        selectedTrackId = selectedTracks.empty() ? -1 : selectedTracks.back();

    auto clipValid = [this](const ClipSelection& sel)
    {
        auto* track = engine.getTrack(sel.trackId);
        return track != nullptr && sel.clipIndex >= 0
               && sel.clipIndex < track->getClipCount();
    };
    for (auto it = selectedClips.begin(); it != selectedClips.end();)
        it = clipValid(*it) ? it + 1 : selectedClips.erase(it);
    if (!clipValid(selectedClip))
        selectedClip = ClipSelection{};
    if (!selectedClips.empty()
        && !(selectedClip.trackId == selectedClips.back().trackId
             && selectedClip.clipIndex == selectedClips.back().clipIndex))
        selectedClip = selectedClips.back();

    // Auto-follow: keep the playhead inside the view while playing.
    if (followPlayhead && engine.isPlaying())
    {
        const auto content = contentRect();
        const float playheadX = sampleToX(engine.getPosition());
        const float leftMargin = content.getWidth() * (1.0f - followMargin);
        if (playheadX < leftMargin || playheadX > content.getWidth() * followMargin)
        {
            viewStart = juce::jmax<juce::int64>(0,
                engine.getPosition() - (juce::int64) (leftMargin * samplesPerPixel));
            updateScrollbars();
        }
    }

    // Track add/remove (track-panel buttons) and clip edits never trigger
    // resized(), so re-sync the scrollbar ranges every tick; this is a
    // no-op while nothing changed.
    updateScrollbars();

    // Start the background import for any skeleton clip that is not queued
    // yet (the drop handler adds skeletons; this scan also re-queues the
    // ones restored by undo/redo).
    projectManager.scanAndEnqueueLoadingClips();

    // Keep the right-strip height slider in step with wheel/menu zooming
    // (skip while the user is dragging it). The bottom-strip zoom slider and
    // preset dropdown are synced by ArrangementBottomBar's own timer.
    if (!heightSliderDragging)
        heightSlider.setValue(waveformZoom, juce::dontSendNotification);

    // Mirror the view state for project save (writeViewState can run on an
    // RPC thread while this timer runs on the message thread).
    mirrorViewState();

    repaint();
}

// Shared non-pointer zoom (strip slider): anchors on the playhead when it is
// visible, on the view centre otherwise (see zoomAnchorX).
void ArrangementView::setSamplesPerPixel(double spp)
{
    setSamplesPerPixelAround(spp, zoomAnchorX());
}

void ArrangementView::setSamplesPerPixelAround(double spp, float anchorX)
{
    const double clamped = juce::jlimit(minSamplesPerPixel, maxZoomSpp(), spp);
    if (clamped == samplesPerPixel)
        return;
    // Keep the sample under anchorX fixed on screen
    const juce::int64 anchorSample = xToSample(anchorX);
    samplesPerPixel = clamped;
    viewStart = juce::jmax<juce::int64>(0,
        anchorSample - (juce::int64) (anchorX * samplesPerPixel));
    updateScrollbars();
    repaint();
}

// Track-height preset dropdown (bottom-left corner): jumps every lane to one
// absolute height, clearing the per-track border adjustments — "Min" means
// every lane at the minimum, zoom-to-fit style.
void ArrangementView::applyHeightPreset(int index)
{
    double height;
    switch (index)
    {
        case 0: height = minLaneHeight; break;
        case 1: height = msLaneHeight; break;
        case 2: height = automationLaneHeight; break;
        case 3: height = largeLaneHeight; break;
        case 4: height = maxLaneHeight; break;
        default: return;
    }
    laneHeightFactors.clear();
    zoomTrackHeightAround(height / laneHeight, laneForY((float) (rulerHeight + 1)));
    // zoomTrackHeightAround early-returns when the height already matches;
    // the rebuild still picks up the cleared factors in that case.
    rebuildLaneHeights();
    resized(); // re-syncs the scrollbars
    repaint();
}

int ArrangementView::nearestHeightPresetId(double height)
{
    const double presets[] = { minLaneHeight, msLaneHeight, automationLaneHeight,
                               largeLaneHeight, maxLaneHeight };
    int best = 0;
    double bestDist = std::abs(height - presets[0]);
    for (int i = 1; i < 5; ++i)
    {
        const double dist = std::abs(height - presets[i]);
        if (dist < bestDist)
        {
            bestDist = dist;
            best = i;
        }
    }
    return best + 1;
}

void ArrangementView::setLaneHeightOverride(int trackId, double height)
{
    setLaneHeightOverrides({ { trackId, height } });
}

void ArrangementView::setLaneHeightOverrides(
    const std::vector<std::pair<int, double>>& heights)
{
    // Border drag in the track panel: each requested absolute height becomes
    // a factor of the uniform base, so wheel zoom scales every track and
    // keeps the per-track differences. Clamped to the lane-height range.
    // One rebuild for the whole batch (multi-selection border drag).
    for (const auto& [trackId, height] : heights)
    {
        const double factor = juce::jlimit(minLaneHeight / laneHeight, maxLaneHeight / laneHeight,
                                           height / laneHeight);
        laneHeightFactors[trackId] = factor;
    }
    rebuildLaneHeights();
    resized(); // re-syncs the scrollbar ranges (content height changed)
    repaint();
}

void ArrangementView::rebuildLaneHeights()
{
    const auto tracks = engine.getAllTracks();

    // Track add/remove: prune the factors of deleted tracks (they would
    // otherwise accumulate forever) and extend to the new lane count.
    bool orderChanged = cachedTrackIds.size() != tracks.size();
    if (!orderChanged)
        for (int i = 0; i < (int) tracks.size(); ++i)
            if (cachedTrackIds[(size_t) i] != tracks[i]->getId())
            {
                orderChanged = true;
                break;
            }
    if (orderChanged)
    {
        cachedTrackIds.clear();
        cachedTrackIds.reserve(tracks.size());
        for (auto* t : tracks)
            cachedTrackIds.push_back(t->getId());
        for (auto it = laneHeightFactors.begin(); it != laneHeightFactors.end();)
        {
            bool alive = false;
            for (auto* t : tracks)
                if (t->getId() == it->first) { alive = true; break; }
            if (alive)
                ++it;
            else
                it = laneHeightFactors.erase(it);
        }
    }

    // Effective per-lane heights + cumulative content-space tops.
    laneHeights.resize(tracks.size());
    laneTops.resize(tracks.size());
    double top = 0.0;
    for (int i = 0; i < (int) tracks.size(); ++i)
    {
        laneTops[(size_t) i] = top;
        const auto it = laneHeightFactors.find(tracks[i]->getId());
        laneHeights[(size_t) i] = laneHeight
            * (it != laneHeightFactors.end() ? it->second : 1.0);
        top += laneHeights[(size_t) i];
    }
}

//==============================================================================

void ArrangementView::paint(juce::Graphics& g)
{
    // Arrangement view background: --bg-base (prototype .arrangement-view background)
    g.fillAll(MixotypeLookAndFeel::backgroundColour);

    const auto content = contentRect();

    // Tick positions are computed once and shared by the ruler and the lane
    // grid, so the grid lines always sit exactly on the ruler ticks.
    const auto ticks = computeRulerTickPositions(content.getWidth());
    drawRuler(g, content, ticks);

    const auto tracks = engine.getAllTracks();
    // Visible lane range: walk the cumulative lane tops (per-track heights
    // make the old division impossible); lanes fully above the view are
    // skipped, the first lane past the view bottom ends the walk. The walk
    // is bounded by BOTH arrays: right after a track removal the rebuilt
    // lane tops (next timer tick) can still be one track ahead of `tracks`.
    const double viewBottom = verticalScroll
        + (double) (content.getHeight() - rulerHeight);
    const int laneCount = juce::jmin((int) laneTops.size(), (int) tracks.size());
    int firstLane = laneCount, lastLane = -1;
    for (int lane = 0; lane < laneCount; ++lane)
    {
        if (laneTops[(size_t) lane] + laneHeights[(size_t) lane] <= verticalScroll)
            continue;
        if (laneTops[(size_t) lane] >= viewBottom)
            break;
        if (firstLane == laneCount)
            firstLane = lane;
        lastLane = lane;
    }

    // Clip the lanes below the ruler: a partially scrolled lane would
    // otherwise extend into the ruler area and cover it (the lanes are drawn
    // after the ruler), making the ruler look like it scrolls along.
    g.saveState();
    g.reduceClipRegion(0, rulerHeight, content.getWidth(), content.getHeight() - rulerHeight);
    for (int lane = firstLane; lane <= lastLane; ++lane)
        drawLane(g, lane, *tracks[lane], content, ticks);

    // The grid continues past the last lane: the trailing area below the
    // tracks keeps the timeline reference down to the viewport bottom (no
    // lane backs it, so no lane painted it).
    if (lastLane >= firstLane)
    {
        const int trailingTop = laneRectFor(lastLane, content).getBottom();
        if (trailingTop < content.getHeight())
            drawGridInto(g, ticks, juce::Rectangle<int>(0, trailingTop, content.getWidth(),
                                                        content.getHeight() - trailingTop));
    }
    else if (firstLane == 0)
    {
        // No lanes at all (empty project): the grid covers the whole area.
        drawGridInto(g, ticks, juce::Rectangle<int>(0, rulerHeight, content.getWidth(),
                                                    content.getHeight() - rulerHeight));
    }

    // Loop region shading over the lanes
    drawLoopRegion(g, content);

    // Marquee (rubber-band) selection box over everything
    drawMarquee(g, content);

    // OS drag & drop preview: one skeleton clip per dragged file, at the
    // exact lanes/position the drop will use (dropTargetLanes is shared with
    // filesDropped). Half-transparent fill + dashed outline marks the
    // preview; lanes beyond the track count show where new tracks would be
    // created (accent colour). A drop on a group track shows a red reject
    // frame instead.
    if (dragOver && !dragFiles.isEmpty())
    {
        const auto tracks = engine.getAllTracks();
        const auto lanes = dropTargetLanes(tracks, dragFiles, dragOverPos.y);
        const float startX = sampleToX(
            snapTime(juce::jmax<juce::int64>(0, xToSample((float) dragOverPos.x))));

        if (lanes.empty())
        {
            const int lane = laneForY((float) dragOverPos.y);
            if (lane >= 0)
            {
                const auto laneRect = laneRectFor(lane, content);
                g.setColour(MixotypeLookAndFeel::stateError.withAlpha(0.18f));
                g.fillRect(laneRect);
                g.setColour(MixotypeLookAndFeel::stateError);
                g.drawRect(laneRect, 1);
            }
        }
        else
        {
            for (int i = 0; i < dragFiles.size(); ++i)
            {
                const int lane = lanes[i];
                const auto laneRect = laneRectFor(lane, content);
                // Clamp the preview to the view: a minutes-long file at high
                // zoom would be billions of pixels wide, and the dashed
                // outline is generated on the FULL path (a huge
                // createDashedStroke would hang the UI). The visible width
                // plus a little overshoot is all the preview needs.
                const float viewOvershoot = (float) content.getWidth() + 40.0f;
                auto skeleton = juce::Rectangle<float>(
                    startX, (float) laneRect.getY() + clipInset,
                    juce::jmin(viewOvershoot,
                               juce::jmax(2.0f, (float) dragLengths[i] * (float) samplesPerPixel)),
                    (float) laneRect.getHeight() - 2 * clipInset);

                const bool isNewTrack = lane >= (int) tracks.size();
                g.setColour((isNewTrack ? MixotypeLookAndFeel::accentColour
                                        : tracks[lane]->getColors().waveform)
                                .withAlpha(0.45f));
                g.fillRoundedRectangle(skeleton, MixotypeLookAndFeel::radiusSm);

                // Dashed outline marks the preview (JUCE 9 has no
                // drawDashedPath; stroke a created dashed stroke instead).
                g.setColour(juce::Colours::white.withAlpha(0.4f));
                juce::Path outline;
                outline.addRoundedRectangle(skeleton, MixotypeLookAndFeel::radiusSm);
                const float dashes[] = { 4.0f, 3.0f };
                juce::Path dashed;
                juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
                g.strokePath(dashed, juce::PathStrokeType(1.0f));

                // File name (same label style as the real clips)
                g.setColour(juce::Colours::black.withAlpha(0.6f));
                g.setFont(juce::Font(MixotypeLookAndFeel::smallFontSize));
                g.drawText(juce::File(dragFiles[i]).getFileName(),
                           skeleton.removeFromTop(16), juce::Justification::centred);
            }
        }
    }
    g.restoreState();

    // Playhead (prototype .playhead): 1px state-red line + 9x8 triangle cap at the top
    const float playheadX = sampleToX(engine.getPosition());
    if (playheadX >= 0 && playheadX <= (float) content.getWidth())
    {
        g.setColour(MixotypeLookAndFeel::stateError);
        g.fillRect(playheadX - 0.5f, (float) rulerHeight, 1.0f, (float) content.getHeight());
        juce::Path triangle;
        triangle.addTriangle(playheadX - 4.5f, 0, playheadX + 4.5f, 0, playheadX, 8.0f);
        g.fillPath(triangle);
    }

    // Split-tool preview (UiDesign.md §8.1): a 1px warning-yellow line at the
    // snapped split position, mirroring the playhead style — it hints exactly
    // where a click would cut (the same snapTime the split action applies,
    // so the preview always matches the actual split).
    if (tool == Tool::Split && splitPreviewSample >= 0)
    {
        const float splitX = sampleToX(splitPreviewSample);
        if (splitX >= 0 && splitX <= (float) content.getWidth())
        {
            g.setColour(MixotypeLookAndFeel::stateWarning);
            g.fillRect(splitX - 0.5f, (float) rulerHeight, 1.0f, (float) content.getHeight());
            juce::Path triangle;
            triangle.addTriangle(splitX - 4.5f, 0, splitX + 4.5f, 0, splitX, 8.0f);
            g.fillPath(triangle);
        }
    }

    // The bottom zoom strip is painted by ArrangementBottomBar (full window
    // width, laid out below this view by MainContent).

    // Right height strip (prototype .right-strip): panel background + 1px divider line on the left
    const auto heightStrip = juce::Rectangle<int>(getWidth() - heightStripWidth, 0,
                                                  heightStripWidth, getHeight());
    g.setColour(MixotypeLookAndFeel::panelColour);
    g.fillRect(heightStrip);
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(heightStrip.getX(), 0, 1, heightStrip.getHeight());
    g.saveState();
    // Vertical "Height" label: rotate a short horizontal text 90° clockwise
    // around its own centre so it reads bottom-to-top inside the strip.
    const auto hc = heightStrip.getCentre();
    g.addTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::halfPi,
                                                   (float) hc.getX(), (float) hc.getY()));
    g.setColour(MixotypeLookAndFeel::textSecondary);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
    g.drawText(juce::translate("Height"),
               juce::Rectangle<int>(heightStrip.getX() + 2, heightStrip.getY() + 3,
                                    heightStripWidth - 4, heightStripLabelHeight),
               juce::Justification::centred);
    g.restoreState();
}

//==============================================================================
// Scrollbars

void ArrangementView::scrollBarMoved(juce::ScrollBar* bar, double newRangeStart)
{
    if (bottomBar != nullptr && bar == &bottomBar->getHScrollBar())
    {
        // Manual scrolling takes over from the auto-follow
        followPlayhead = false;
        viewStart = juce::jmax<juce::int64>(0, (juce::int64) newRangeStart);
    }
    else if (bar == &vScrollBar)
        setVScroll(newRangeStart); // clamps, stores, notifies the track panel
    // resized() re-syncs the scrollbar ranges (no-op here: the bar just
    // reported the same values) and repaint redraws the lanes.
    resized();
    repaint();
}

void ArrangementView::updateScrollbars()
{
    const auto content = contentRect();
    const juce::int64 maxEnd = timelineEnd();
    // The zoom slider's 100% position: the whole timeline end fits the
    // viewport exactly (samples per pixel). Recomputed every tick so the
    // slider range tracks the project duration and the viewport width.
    zoomFitSpp = content.getWidth() > 0 ? (double) maxEnd / content.getWidth()
                                        : minSamplesPerPixel;

    // Horizontal: standard JUCE semantics — the total range is the full
    // content [0, maxEnd] and the visible range is the viewport
    // [viewStart, viewStart + pageSize]. The thumb then shows the visible
    // proportion and the drag range covers everything the view can scroll.
    // The scrollbar itself lives in the bottom bar (full window width).
    if (bottomBar != nullptr)
    {
        auto& hBar = bottomBar->getHScrollBar();
        const double pageSize = (double) content.getWidth() * samplesPerPixel;
        if ((double) maxEnd <= pageSize)
        {
            hBar.setVisible(false);
            viewStart = 0;
        }
        else
        {
            hBar.setVisible(true);
            hBar.setRangeLimits(0.0, (double) maxEnd, juce::dontSendNotification);
            hBar.setCurrentRange(juce::jmin((double) viewStart, (double) maxEnd - pageSize),
                                 pageSize, juce::dontSendNotification);
            // Read back the clamped start so the member matches the bar
            viewStart = (juce::int64) hBar.getCurrentRangeStart();
        }
    }

    // Vertical: lane content height vs. the lanes viewport. Kept visible
    // whenever there is view room (like the horizontal bar) so the thumb is
    // always shown; with little content the thumb fills the bar.
    rebuildLaneHeights(); // lane add/remove or border-drag heights change
    const double contentH = laneTops.empty() ? 0.0
                                             : laneTops.back() + laneHeights.back();
    const double viewH = (double) (content.getHeight() - rulerHeight);

    vScrollBar.setVisible(viewH > 0.0);
    vScrollBar.setRangeLimits(0.0, juce::jmax(contentH, viewH), juce::dontSendNotification);
    vScrollBar.setCurrentRange(juce::jmin(verticalScroll, juce::jmax(contentH - viewH, 0.0)),
                               viewH, juce::dontSendNotification);
    verticalScroll = vScrollBar.getCurrentRangeStart();
}

void ArrangementView::selectTrack(int trackId)
{
    selectedTracks = { trackId };
    selectedTrackId = trackId;
    repaint();

    // The selection can arrive from the track list or the mixer, where the
    // lane may be scrolled out of the viewport: bring it back (UiDesign.md
    // §6.5).
    scrollLaneIntoView(trackId);
}

void ArrangementView::clickTrack(int trackId, bool add)
{
    if (add)
    {
        // Ctrl+click toggles membership in the multi-selection; the clicked
        // track becomes the primary (moved to the end of the order).
        const auto it = std::find(selectedTracks.begin(), selectedTracks.end(), trackId);
        if (it != selectedTracks.end())
        {
            selectedTracks.erase(it);
            if (selectedTrackId == trackId)
                selectedTrackId = selectedTracks.empty() ? -1 : selectedTracks.back();
            repaint();
            return; // toggled off: nothing to scroll into view
        }
        selectedTracks.push_back(trackId);
    }
    else
    {
        selectedTracks = { trackId };
    }
    selectedTrackId = trackId;
    repaint();
    scrollLaneIntoView(trackId);
}

void ArrangementView::scrollLaneIntoView(int trackId)
{
    const auto tracks = engine.getAllTracks();
    int lane = -1;
    for (int i = 0; i < (int) tracks.size(); ++i)
        if (tracks[i]->getId() == trackId)
        {
            lane = i;
            break;
        }
    if (lane < 0 || lane >= (int) laneTops.size())
        return;

    const double laneTop = laneTops[(size_t) lane];
    const double laneBottom = laneTop + laneHeights[(size_t) lane];
    const double viewH = (double) (contentRect().getHeight() - rulerHeight);
    if (viewH <= 0.0)
        return;

    // Scroll the smallest amount that makes the lane fully visible: align
    // its top when it is above the view, its bottom when it is below.
    double newScroll = verticalScroll;
    if (laneTop < verticalScroll)
        newScroll = laneTop;
    else if (laneBottom > verticalScroll + viewH)
        newScroll = laneBottom - viewH;
    if (newScroll == verticalScroll)
        return;

    setVScroll(newScroll);
    resized();
    repaint();
}

//==============================================================================
// Zoom / navigation

void ArrangementView::zoomToFit()
{
    const auto tracks = engine.getAllTracks();
    // Same fit the zoom slider's 100% position represents: the timeline end
    // fills the viewport exactly. Guard the pre-layout state (zero width —
    // the panels are only sized once a project opens): dividing by it would
    // yield samplesPerPixel = inf, which the ruler's label-step loop spins
    // on forever (same guard as updateScrollbars).
    const int contentW = contentRect().getWidth();
    zoomFitSpp = contentW > 0 ? (double) timelineEnd() / contentW : minSamplesPerPixel;
    samplesPerPixel = juce::jlimit(minSamplesPerPixel, maxZoomSpp(), zoomFitSpp);
    viewStart = 0;
    verticalScroll = 0;
    if (!tracks.empty())
    {
        const double viewH = contentRect().getHeight() - rulerHeight;
        laneHeight = juce::jlimit(minLaneHeight, maxLaneHeight, viewH / (double) tracks.size());
        // Fit = uniform: clear the per-track adjustments.
        laneHeightFactors.clear();
    }
    resized(); // re-syncs the scrollbars
    repaint();
    // The rows realign to the new lane heights / scroll right away (the
    // heights were rebuilt by updateScrollbars inside resized() above).
    if (onVerticalScrollChanged)
        onVerticalScrollChanged();
}

void ArrangementView::zoomHorizontal(double factor)
{
    // Zoom around the playhead (the view centre when it is off-screen)
    setSamplesPerPixelAround(samplesPerPixel * factor, zoomAnchorX());
}

float ArrangementView::zoomAnchorX() const
{
    // Non-pointer timeline zoom (strip slider / menu Zoom In-Out) keeps the
    // playhead fixed on screen; when it is outside the visible range, the
    // view centre takes over (UiDesign.md §6.5). Ctrl+wheel zoom is exempt:
    // it anchors on the mouse position the user points at.
    const auto content = contentRect();
    const float playheadX = sampleToX(engine.getPosition());
    return (playheadX >= 0.0f && playheadX <= (float) content.getWidth())
               ? playheadX : content.getWidth() * 0.5f;
}

void ArrangementView::zoomTrackHeightAround(double factor, int anchorLane)
{
    const double newLaneHeight = juce::jlimit(minLaneHeight, maxLaneHeight, laneHeight * factor);
    if (newLaneHeight == laneHeight)
        return;
    // Uniform zoom: scale the base height only — the per-track factors keep
    // the relative differences, so border-dragged tracks stay tuned across
    // zooms. The anchor lane's screen position is preserved.
    const double oldTop = laneTopAt(anchorLane);
    laneHeight = newLaneHeight;
    rebuildLaneHeights();
    const double newTop = laneTopAt(anchorLane);
    verticalScroll = juce::jmax(0.0, verticalScroll + (newTop - oldTop));
    resized(); // re-syncs the scrollbars
    repaint();
}

//==============================================================================
// View state (.mxp persistence — see ProjectFileFormat.md §2/§4)

void ArrangementView::mirrorViewState()
{
    const juce::ScopedLock lock(viewStateLock);
    viewState.samplesPerPixel = samplesPerPixel;
    viewState.laneHeight = laneHeight;
    viewState.laneHeightsByTrack.clear();
    const auto tracks = engine.getAllTracks();
    viewState.laneHeightsByTrack.reserve(tracks.size());
    for (int i = 0; i < (int) tracks.size() && i < (int) laneHeights.size(); ++i)
        viewState.laneHeightsByTrack.emplace_back(tracks[(size_t) i]->getId(),
                                                  laneHeights[(size_t) i]);
}

void ArrangementView::writeViewState(juce::ValueTree& root) const
{
    // The locked snapshot may be up to one timer tick old (30 Hz); that is
    // fine for a project save. Per-track heights are the effective lane
    // heights (base × factor); the base itself is stored on the root so a
    // later Ctrl+Shift+wheel zoom scales from the same point as before.
    const ViewStateSnapshot snap = [this]
    {
        const juce::ScopedLock lock(viewStateLock);
        return viewState;
    }();

    root.setProperty("laneHeight", snap.laneHeight, nullptr);
    root.setProperty("timelineZoom", snap.samplesPerPixel, nullptr);
    for (auto trackNode : root) // by value: the handle shares the tree, so
    {                            // setProperty on it writes the child
        if (!trackNode.hasType(viewStateTrackTag))
            continue;
        const int id = static_cast<int>(trackNode.getProperty("id", -1));
        for (const auto& entry : snap.laneHeightsByTrack)
        {
            if (entry.first == id)
            {
                trackNode.setProperty("height", entry.second, nullptr);
                break;
            }
        }
    }
}

void ArrangementView::applyViewState(const juce::ValueTree& root)
{
    // Message thread, after a project load (MainContent defers the call via
    // callAsync when the load ran on an RPC thread). Missing attributes
    // (older .mxp files) keep the current values.
    laneHeight = juce::jlimit(minLaneHeight, maxLaneHeight,
                              (double) root.getProperty("laneHeight", laneHeight));
    laneHeightFactors.clear();
    for (const auto& trackNode : root)
    {
        if (!trackNode.hasType(viewStateTrackTag))
            continue;
        const int id = static_cast<int>(trackNode.getProperty("id", -1));
        if (id == Engine::masterTrackId)
            continue; // no lane in the arrangement view
        const double height = (double) trackNode.getProperty("height", 0.0);
        if (height > 0.0)
            laneHeightFactors[id] = juce::jlimit(minLaneHeight / laneHeight,
                                                 maxLaneHeight / laneHeight,
                                                 height / laneHeight);
    }
    rebuildLaneHeights();

    // The zoom ceiling (slider 100% = the timeline fits the viewport) is
    // stale from the previous project; recompute it for this timeline before
    // clamping the saved zoom (same formula as updateScrollbars, like
    // zoomToFit).
    zoomFitSpp = contentRect().getWidth() > 0
                     ? (double) timelineEnd() / contentRect().getWidth()
                     : minSamplesPerPixel;
    samplesPerPixel = juce::jlimit(minSamplesPerPixel, maxZoomSpp(),
                                   (double) root.getProperty("timelineZoom", samplesPerPixel));
    // Centre the view on the restored playhead (load() restores the position
    // itself) so the saved position is visible right away.
    viewStart = juce::jmax<juce::int64>(0,
        engine.getPosition() - (juce::int64) (contentRect().getWidth() * 0.5
                                              * samplesPerPixel));
    updateScrollbars();
    resized();
    repaint();

    // Keep the snapshot in step: a save right after opening would otherwise
    // persist the previous project's view state.
    mirrorViewState();
}
