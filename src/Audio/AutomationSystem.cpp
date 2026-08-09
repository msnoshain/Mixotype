#include "AutomationSystem.h"
#include "../Utils/AudioCommandQueue.h"
#include "../Utils/GainConversions.h"
#include <optional>

namespace
{
    // Scans for the pair (i, i+1) bracketing `time` and returns its start
    // index plus the interpolation fraction. Callers handle the empty,
    // single-point and out-of-range cases first. A degenerate duplicate-time
    // pair yields t = 0 (the segment's first value), matching the historical
    // behaviour of stepping to the first of the duplicates.
    std::optional<std::pair<size_t, float>> bracketFor(
        const std::vector<AutomationPoint>& pts, double time)
    {
        for (size_t i = 0; i + 1 < pts.size(); ++i)
        {
            if (time >= pts[i].time && time <= pts[i + 1].time)
            {
                const double range = pts[i + 1].time - pts[i].time;
                const float t = range > 0.0
                    ? static_cast<float>((time - pts[i].time) / range)
                    : 0.0f;
                return std::make_pair(i, t);
            }
        }
        return std::nullopt;
    }
}

void AutomationCurve::addPoint(double time, float value)
{
    AutomationPoint pt{ time, juce::jlimit(0.0f, 1.0f, value) };
    auto it = std::lower_bound(points.begin(), points.end(), pt,
        [](const AutomationPoint& a, const AutomationPoint& b) { return a.time < b.time; });
    points.insert(it, pt);
}

void AutomationCurve::removePoint(int index)
{
    if (index >= 0 && index < static_cast<int>(points.size()))
        points.erase(points.begin() + index);
}

void AutomationCurve::clear() { points.clear(); }

AutomationPoint AutomationCurve::getPoint(int index) const
{
    if (index >= 0 && index < static_cast<int>(points.size()))
        return points[index];
    return { 0.0, 0.0 };
}

float AutomationCurve::getValueAtTime(double time) const
{
    return interpolate(points, time);
}

float AutomationCurve::interpolate(const std::vector<AutomationPoint>& pts, double time)
{
    if (pts.empty()) return 0.0f;
    if (pts.size() == 1) return pts[0].value;
    if (time <= pts.front().time) return pts.front().value;
    if (time >= pts.back().time) return pts.back().value;

    const auto bracket = bracketFor(pts, time);
    if (!bracket) return pts.front().value; // cannot happen: time is inside the range
    const size_t i = bracket->first;
    const float t = bracket->second;
    return pts[i].value + t * (pts[i + 1].value - pts[i].value);
}

float AutomationCurve::getGainValueAtTime(double time) const
{
    return interpolateGain(points, time);
}

float AutomationCurve::interpolateGain(const std::vector<AutomationPoint>& pts, double time)
{
    if (pts.empty()) return 0.0f;
    if (pts.size() == 1) return pts[0].value * 2.0f;
    if (time <= pts.front().time) return pts.front().value * 2.0f;
    if (time >= pts.back().time) return pts.back().value * 2.0f;

    const auto bracket = bracketFor(pts, time);
    if (!bracket) return pts.front().value * 2.0f; // cannot happen: time is inside the range
    const size_t i = bracket->first;
    const float t = bracket->second;

    // Curve values are gain/2 (0.5 = 0 dB); the dB-position space of the
    // editor's y-axis operates on the full 0..2 gain.
    const float p0 = gainToNormalized(pts[i].value * 2.0f);
    const float p1 = gainToNormalized(pts[i + 1].value * 2.0f);
    return normalizedToGain(p0 + t * (p1 - p0));
}

AutomationSystem::AutomationSystem() = default;

namespace
{
    // Rewrites every curve of a (trackId, "prefix:<i>:<rest>") key with
    // i >= removedIndex down to i - 1, dropping the ones whose i == removedIndex.
    // Returns the rebuilt map (the caller swaps it into `curves`).
    std::map<std::pair<int, juce::String>, AutomationCurve> pruneIndexedCurves(
        const std::map<std::pair<int, juce::String>, AutomationCurve>& src,
        int trackId, const juce::String& prefix, int removedIndex)
    {
        std::map<std::pair<int, juce::String>, AutomationCurve> out;
        const auto prefixWithColon = prefix + ":";
        for (const auto& kv : src)
        {
            if (kv.first.first != trackId || !kv.first.second.startsWith(prefixWithColon))
            {
                out.insert(kv);
                continue;
            }
            const int dot = kv.first.second.indexOfChar(prefixWithColon.length(), ':');
            if (dot < 0)
            {
                out.insert(kv);
                continue;
            }
            const int index = kv.first.second.substring(prefixWithColon.length(), dot).getIntValue();
            if (index == removedIndex)
                continue; // the removed chain slot's curves die with it
            const juce::String newParamId = prefixWithColon
                + juce::String(index > removedIndex ? index - 1 : index)
                + kv.first.second.substring(dot);
            out.insert({{kv.first.first, newParamId}, std::move(kv.second)});
        }
        return out;
    }

    // Swaps the two "prefix:<a>:" / "prefix:<b>:" segments in place: the move
    // keeps both plugins in the chain, only their indexes changed, so the
    // curve data must follow them.
    std::map<std::pair<int, juce::String>, AutomationCurve> swapIndexedCurves(
        const std::map<std::pair<int, juce::String>, AutomationCurve>& src,
        int trackId, const juce::String& prefix, int indexA, int indexB)
    {
        const juce::String pA = prefix + ":" + juce::String(indexA) + ":";
        const juce::String pB = prefix + ":" + juce::String(indexB) + ":";
        std::map<std::pair<int, juce::String>, AutomationCurve> out;
        for (const auto& kv : src)
        {
            if (kv.first.first == trackId && kv.first.second.startsWith(pA))
            {
                out.insert({{trackId, pB + kv.first.second.substring(pA.length())},
                            std::move(kv.second)});
            }
            else if (kv.first.first == trackId && kv.first.second.startsWith(pB))
            {
                out.insert({{trackId, pA + kv.first.second.substring(pB.length())},
                            std::move(kv.second)});
            }
            else
            {
                out.insert(kv);
            }
        }
        return out;
    }
}

bool AutomationSystem::applyCommand(const AudioCommand& cmd)
{
    const juce::SpinLock::ScopedTryLockType tryLock(lock);
    if (!tryLock.isLocked())
        return false;

    switch (cmd.type)
    {
        case AudioCommand::Type::automationSetPoint:
            curves[{cmd.trackId, cmd.paramId}].addPoint(cmd.time, cmd.value);
            break;
        case AudioCommand::Type::automationRemovePoint:
            curves[{cmd.trackId, cmd.paramId}].removePoint(cmd.index);
            break;
        case AudioCommand::Type::automationClear:
            // Erase the entry entirely so an emptied curve never lingers in
            // the map (updateAutomation skips empty curves either way).
            curves.erase({cmd.trackId, cmd.paramId});
            break;
        case AudioCommand::Type::automationClearTrack:
        {
            for (auto it = curves.begin(); it != curves.end();)
            {
                if (it->first.first == cmd.trackId)
                    it = curves.erase(it);
                else
                    ++it;
            }
            break;
        }
        case AudioCommand::Type::automationRemovePluginCurves:
            curves = pruneIndexedCurves(curves, cmd.trackId, "plugin", cmd.index);
            break;
        case AudioCommand::Type::automationRemovePostFaderPluginCurves:
            curves = pruneIndexedCurves(curves, cmd.trackId, "postfader", cmd.index);
            break;
        case AudioCommand::Type::automationRemoveSendCurves:
            curves = pruneIndexedCurves(curves, cmd.trackId, "send", cmd.index);
            break;
        case AudioCommand::Type::automationSwapPluginCurves:
            curves = swapIndexedCurves(curves, cmd.trackId, "plugin", cmd.index, cmd.index2);
            break;
        case AudioCommand::Type::automationSwapPostFaderPluginCurves:
            curves = swapIndexedCurves(curves, cmd.trackId, "postfader", cmd.index, cmd.index2);
            break;
        default:
            break;
    }
    return true;
}

const AutomationCurve* AutomationSystem::findCurve(int trackId, const juce::String& paramId) const
{
    auto it = curves.find({trackId, paramId});
    return it != curves.end() ? &it->second : nullptr;
}

std::vector<AutomationPoint> AutomationSystem::getCurvePoints(int trackId, const juce::String& paramId) const
{
    const juce::SpinLock::ScopedLockType scopedLock(lock);
    auto it = curves.find({trackId, paramId});
    if (it == curves.end())
        return {};
    return it->second.getPoints();
}

void AutomationSystem::setPoint(int trackId, const juce::String& paramId, double time, float value)
{
    const juce::SpinLock::ScopedLockType scopedLock(lock);
    curves[{trackId, paramId}].addPoint(time, value);
}

void AutomationSystem::removePoint(int trackId, const juce::String& paramId, int pointIndex)
{
    const juce::SpinLock::ScopedLockType scopedLock(lock);
    curves[{trackId, paramId}].removePoint(pointIndex);
}

void AutomationSystem::clearCurve(int trackId, const juce::String& paramId)
{
    const juce::SpinLock::ScopedLockType scopedLock(lock);
    curves.erase({trackId, paramId});
}

void AutomationSystem::clearAll()
{
    const juce::SpinLock::ScopedLockType scopedLock(lock);
    curves.clear();
}

std::vector<std::pair<int, juce::String>> AutomationSystem::getCurveKeys() const
{
    const juce::SpinLock::ScopedLockType scopedLock(lock);
    std::vector<std::pair<int, juce::String>> keys;
    keys.reserve(curves.size());
    for (const auto& kv : curves)
        keys.push_back(kv.first);
    return keys;
}
