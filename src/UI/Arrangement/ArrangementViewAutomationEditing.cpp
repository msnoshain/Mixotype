// Automation envelope editing for the arrangement view: point hit-testing
// (hover), point dragging, double-click point insertion and the lock-free
// queue commands behind them. Split out of ArrangementView.cpp along with the
// other editing code, so automation stays one self-contained module.
#include "ArrangementView.h"
#include <algorithm>
#include <cmath>

void ArrangementView::mouseDoubleClick(const juce::MouseEvent& e)
{
    auto* track = trackForLane(laneForY((float) e.position.y));
    if (track == nullptr)
        return;

    // No curve selected (<None>) - nothing to edit (clips keep their normal
    // double-click behaviour in that mode).
    const auto paramId = track->getSelectedAutomationParam();
    if (paramId.isEmpty())
        return;

    // Automation edit mode: the clips are locked, so double-clicking anywhere
    // on the lane - including over a clip - adds an automation point. The
    // value maps from THIS lane's y range (laneTopY..laneTopY+laneHeight);
    // a view-top-anchored formula would be wrong for every lane but the first.
    const double time = (double) juce::jmax<juce::int64>(0, snapTime(xToSample((float) e.position.x)));
    const float value = valueForY(laneForY((float) e.position.y), (float) e.position.y, paramId);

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
                HoverPoint{ track->getId(), paramId, i, pt.time, pt.value });
            return;
        }
    }
}

void ArrangementView::startAutomationDrag(const HoverPoint& point)
{
    automationDrag = std::make_unique<AutomationDragState>();
    automationDrag->trackId = point.trackId;
    automationDrag->paramId = point.paramId;
    automationDrag->pointIndex = point.pointIndex;
    automationDrag->time = point.time;
    automationDrag->value = point.value;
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

    const double time = (double) juce::jmax<juce::int64>(0, snapTime(xToSample((float) e.position.x)));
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
