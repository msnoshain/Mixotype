// Automation envelope editing for the arrangement view: point hit-testing
// (hover), point dragging, double-click point insertion, the point value
// editor and the lock-free queue commands behind them. Split out of
// ArrangementView.cpp along with the other editing code, so automation stays
// one self-contained module.
#include "ArrangementView.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
    // Screen-space distance from a point to a segment; the double-click
    // curve hit test walks the envelope polyline with this.
    float distanceToSegment(juce::Point<float> p, juce::Point<float> a, juce::Point<float> b)
    {
        const auto ab = b - a;
        const float len2 = ab.x * ab.x + ab.y * ab.y;
        float t = 0.0f;
        if (len2 > 0.0f)
            t = juce::jlimit(0.0f, 1.0f, ((p - a).x * ab.x + (p - a).y * ab.y) / len2);
        return (p - (a + ab * t)).getDistanceFromOrigin();
    }
}

void ArrangementView::mouseDoubleClick(const juce::MouseEvent& e)
{
    auto* track = trackForLane(laneForY((float) e.position.y));
    if (track == nullptr)
        return;

    // No curve selected (<None>): a double-click on a clip BODY adds a gain
    // envelope point (double-clicking a point would start a drag via the
    // second mouseDown; an edge/fade handle hit is handled by mouseDown too,
    // so this path only fires on the plain body).
    const auto paramId = track->getSelectedAutomationParam();
    if (paramId.isEmpty())
    {
        int clipIndex = -1;
        bool onLeft = false, onRight = false, onFadeIn = false, onFadeOut = false;
        if (findClipAt(e.position, clipIndex, onLeft, onRight, onFadeIn, onFadeOut)
            && !onLeft && !onRight && !onFadeIn && !onFadeOut)
        {
            Clip clip;
            if (!getClip(track->getId(), clipIndex, clip))
                return;
            const int lane = laneForY((float) e.position.y);
            // Double-clicking an existing point is a drag gesture (the
            // second mouseDown already started it), not an insertion.
            if (envelopePointIndexAt(e.position, clip, lane,
                                     laneRectFor(lane, contentRect())) >= 0)
                return;
            // With gain adjustment ON, points only insert near the envelope
            // polyline itself (same ±7px rule as the automation curves, so
            // the insertable zone is exactly the painted line). While it is
            // OFF, a double-click on the body enables the envelope and adds
            // a point at the click — the "start shaping" gesture.
            if (clip.gainEnvelopeEnabled)
            {
                const auto laneRect = laneRectFor(lane, contentRect());
                const float top = (float) laneRect.getY() + clipInset;
                const float h = (float) laneRect.getHeight() - 2.0f * clipInset;
                const auto yOf = [top, h](float gain) { return top + h * (1.0f - gain / 2.0f); };
                const auto& env = clip.gainEnvelope;
                float minDist = std::numeric_limits<float>::max();
                if (env.size() == 1)
                {
                    minDist = e.position.getDistanceFrom(juce::Point<float>(
                        sampleToX(clip.startTime + env[0].time), yOf(env[0].gain)));
                }
                else
                {
                    for (size_t i = 0; i + 1 < env.size(); ++i)
                    {
                        const auto a = juce::Point<float>(
                            sampleToX(clip.startTime + env[i].time), yOf(env[i].gain));
                        const auto b = juce::Point<float>(
                            sampleToX(clip.startTime + env[i + 1].time), yOf(env[i + 1].gain));
                        minDist = juce::jmin(minDist, distanceToSegment(e.position, a, b));
                    }
                }
                if (minDist > pointHitTolerance)
                    return;
            }
            addEnvelopePoint(track->getId(), clipIndex, e.position, lane);
        }
        return;
    }

    // A double-click on an existing point is a drag gesture (the second
    // mouseDown already started it), not an insertion.
    findHoverPoint(e.position);
    if (hover != nullptr)
        return;

    // Points only insert near the envelope itself: double-clicking the lane
    // far from the curve (e.g. over a locked clip) does nothing. The hit
    // test reuses the painted polyline (envelopeVertices), so the insertable
    // zone is exactly the visible line; before the first point exists the
    // dashed baseline (drawn at the parameter's current value) is the curve's
    // placeholder.
    const int lane = laneForY((float) e.position.y);
    const auto points = selectedCurvePoints(*track);
    const float viewWidth = (float) contentRect().getWidth();
    if (points.empty())
    {
        const float y = yForValue(lane, automationParamCurrentValue(*track, paramId), paramId);
        if (std::abs(y - (float) e.position.y) > pointHitTolerance)
            return;
    }
    else
    {
        const auto vertices = envelopeVertices(lane, points, paramId, viewWidth);
        float minDist = std::numeric_limits<float>::max();
        for (int i = 0; i + 1 < (int) vertices.size(); ++i)
            minDist = juce::jmin(minDist, distanceToSegment(e.position, vertices[i],
                                                            vertices[i + 1]));
        if (minDist > pointHitTolerance)
            return;
    }

    // The point lands exactly where the mouse is (no grid snap): the hit
    // test already confined the click to the curve's vicinity, so a grid
    // offset would visibly float the point off the envelope.
    // The value maps from THIS lane's y range (laneTopY..laneTopY+laneHeight);
    // a view-top-anchored formula would be wrong for every lane but the first.
    const double time = (double) juce::jmax<juce::int64>(0, xToSample((float) e.position.x));
    // First point of a fresh curve: snap to the parameter's current value
    // (the dashed baseline's position), so the curve starts from the
    // fader / pan / effect's existing setting rather than a default 0.5.
    // Later points keep the mouse's value.
    const float value = points.empty()
        ? automationParamCurrentValue(*track, paramId)
        : valueForY(lane, (float) e.position.y, paramId);

    ProjectManager::UndoScope scope(projectManager);
    enqueueAutomationSetPoint(track->getId(), paramId, time, value);
}

void ArrangementView::findHoverPoint(juce::Point<float> pos)
{
    hover.reset();

    const int lane = laneForY(pos.y);
    auto* track = trackForLane(lane);
    if (track == nullptr)
        return;

    const auto paramId = track->getSelectedAutomationParam();
    if (paramId.isEmpty())
        return;

    auto points = selectedCurvePoints(*track);

    for (int i = 0; i < (int) points.size(); ++i)
    {
        const auto& pt = points[i];
        const float x = sampleToX((juce::int64) pt.time);
        const float y = yForValue(lane, pt.value, paramId);
        if (std::abs(x - pos.x) < pointHitTolerance && std::abs(y - pos.y) < pointHitTolerance)
        {
            hover = std::make_unique<HoverPoint>(
                HoverPoint{ track->getId(), lane, paramId, i, pt.time, pt.value });
            return;
        }
    }
}

void ArrangementView::startAutomationValueEdit(const HoverPoint& point)
{
    // Overlay text box over the point (right-click; RenameOverlay, Enter /
    // focus loss commits): the initial text is the same readout the drag tip
    // shows, parsed back with the mixer readout input rules. A rejected
    // parse commits nothing, so the point keeps its value.
    const float x = sampleToX((juce::int64) point.time);
    const float y = yForValue(point.lane, point.value, point.paramId);
    const auto font = MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontXs);
    automationValueEditor.show(*this, juce::Rectangle<int>((int) x - 46, (int) y - 12, 92, 24),
                               UiHelpers::formatAutomationValue(point.paramId, point.value),
                               font,
                               [this, point](const juce::String& typed)
                               {
                                   float value;
                                   if (!UiHelpers::parseAutomationValue(point.paramId, typed, value))
                                       return;
                                   // Replace the point in place: a bare set would
                                   // insert a second point at the same time
                                   // (AutomationCurve::addPoint always inserts).
                                   // Same remove-then-set commit as a drag.
                                   ProjectManager::UndoScope scope(projectManager);
                                   enqueueAutomationRemovePoint(point.trackId, point.paramId,
                                                                point.pointIndex);
                                   enqueueAutomationSetPoint(point.trackId, point.paramId,
                                                              point.time, value);
                               });
}

void ArrangementView::startAutomationDrag(const HoverPoint& point)
{
    automationDrag = std::make_unique<AutomationDragState>();
    automationDrag->trackId = point.trackId;
    automationDrag->paramId = point.paramId;
    automationDrag->pointIndex = point.pointIndex;
    automationDrag->time = point.time;
    automationDrag->value = point.value;

    // The drag cannot reorder points: clamp the time to the gap between the
    // point's neighbours, captured now (the hover's snapshot). The bounds
    // include the point's own start time, so a degenerate gap (duplicate
    // times) never jumps the point at drag start.
    if (auto* track = engine.getTrack(point.trackId))
    {
        const auto pts = selectedCurvePoints(*track);
        if (point.pointIndex > 0 && point.pointIndex < (int) pts.size())
            automationDrag->minTime = juce::jmin(pts[point.pointIndex - 1].time + 1.0,
                                                 point.time);
        if (point.pointIndex >= 0 && point.pointIndex + 1 < (int) pts.size())
            automationDrag->maxTime = juce::jmax(pts[point.pointIndex + 1].time - 1.0,
                                                 point.time);
    }

    dragMode = DragMode::AutomationPoint;
    undoScope = std::make_unique<ProjectManager::UndoScope>(projectManager);
}

void ArrangementView::updateAutomationDrag(const juce::MouseEvent& e)
{
    if (automationDrag == nullptr)
        return;

    auto* track = trackForLane(laneForY((float) e.position.y));
    if (track == nullptr || track->getId() != automationDrag->trackId)
        return;

    const double time = juce::jlimit(automationDrag->minTime, automationDrag->maxTime,
                                     (double) juce::jmax<juce::int64>(
                                         0, snapTime(xToSample((float) e.position.x))));
    const int lane = laneForY((float) e.position.y);
    const float value = valueForY(lane, (float) e.position.y, automationDrag->paramId);

    automationDrag->time = time;
    automationDrag->value = value;
    repaint();
}

void ArrangementView::commitAutomationDrag()
{
    if (automationDrag == nullptr)
        return;

    // One-shot commit through the lock-free queue: remove the original point
    // and set the new one.
    enqueueAutomationRemovePoint(automationDrag->trackId, automationDrag->paramId,
                                 automationDrag->pointIndex);
    enqueueAutomationSetPoint(automationDrag->trackId, automationDrag->paramId,
                              automationDrag->time, automationDrag->value);
    automationDrag.reset();
    undoScope.reset(); // commits the drag as one undo step
}

void ArrangementView::enqueueAutomationSetPoint(int trackId, const juce::String& paramId,
                                                double time, float value)
{
    AudioCommand cmd;
    cmd.type = AudioCommand::Type::automationSetPoint;
    cmd.trackId = trackId;
    cmd.paramId = paramId;
    cmd.time = time;
    cmd.value = value;
    engine.enqueueCommand(std::move(cmd));
}

void ArrangementView::enqueueAutomationRemovePoint(int trackId, const juce::String& paramId,
                                                   int pointIndex)
{
    AudioCommand cmd;
    cmd.type = AudioCommand::Type::automationRemovePoint;
    cmd.trackId = trackId;
    cmd.paramId = paramId;
    cmd.index = pointIndex;
    engine.enqueueCommand(std::move(cmd));
}
