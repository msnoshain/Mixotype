#pragma once
#include <JuceHeader.h>
#include <vector>
#include <map>

struct AudioCommand;

// A single automation point: a value at a time (in samples).
struct AutomationPoint
{
    double time;    // in samples
    float value;    // 0.0 - 1.0
};

// True for the volume-like automation params ("volume" and "send:<i>:volume"):
// their curves are drawn on the dB-tapered fader y-axis in the arrangement
// view (UiDesign.md §8.1, curve value 0.5 = 0 dB) and interpolate in that
// dB-position space when applied (Engine::updateAutomation). Every other
// param (pan/mute/plugin/send-mute) maps its value linearly end to end.
inline bool isVolumeAutomationParam(const juce::String& paramId)
{
    return paramId == "volume" || (paramId.startsWith("send:") && paramId.endsWith(":volume"));
}

// A parameter curve: time-stamped points; linear interpolation by default,
// dB-position-space interpolation for volume (see interpolateGain).
class AutomationCurve
{
public:
    void addPoint(double time, float value);
    void removePoint(int index);
    void clear();

    float getValueAtTime(double time) const;
    // Linear interpolation over an arbitrary point list (pan/mute/plugin/send
    // params; volume uses interpolateGain instead).
    static float interpolate(const std::vector<AutomationPoint>& points, double time);
    // Nonlinear interpolation for volume automation: the envelope editor
    // draws volume curves on the dB y-axis (GainConversions.h) with straight
    // segments, so a segment is linear in the normalized dB-position space.
    // Interpolating there keeps the applied gain exactly on the drawn line
    // (a plain linear-gain interpolation would bow it audibly). Returns the
    // linear gain in the 0..2 range of Track::setVolume / SendEntry volume.
    float getGainValueAtTime(double time) const;
    static float interpolateGain(const std::vector<AutomationPoint>& points, double time);
    const std::vector<AutomationPoint>& getPoints() const { return points; }

    int getNumPoints() const { return static_cast<int>(points.size()); }
    AutomationPoint getPoint(int index) const;

private:
    std::vector<AutomationPoint> points;
};

// Stores one curve per (trackId, paramId) pair.
//
// Thread model (spec S6): control-thread commands are delivered through the
// lock-free AudioCommandQueue and the curves are mutated ONLY by the audio
// thread (at block start). Control threads read snapshots under the spin
// lock. The audio thread takes the spin lock with a try-lock while applying
// commands; if a control thread happens to hold it, the commands are applied
// on the next block instead (the queue keeps them).
class AutomationSystem
{
public:
    AutomationSystem();

    // Audio-thread access: apply one queued command. Returns false if the
    // spin lock was contended (caller should retry on the next block).
    bool applyCommand(const AudioCommand& cmd);

    // Audio-thread read: the audio thread is the only writer, so no lock is
    // needed while it is not applying commands.
    const AutomationCurve* findCurve(int trackId, const juce::String& paramId) const;

    // Control-thread read: returns a copy of the curve points.
    std::vector<AutomationPoint> getCurvePoints(int trackId, const juce::String& paramId) const;

    // Control-thread writes. Only safe while the transport is stopped (the
    // audio thread does not access the curves when not playing). Used by the
    // ProjectManager when loading a project.
    void setPoint(int trackId, const juce::String& paramId, double time, float value);
    void removePoint(int trackId, const juce::String& paramId, int pointIndex);
    void clearCurve(int trackId, const juce::String& paramId);
    void clearAll();

    // Chain-cleanup helpers, dispatched on the audio thread via the command
    // queue (safe while the transport is playing, unlike the methods above).
    // Rebuilds a new curve map and swaps it in: map entries are moved (no
    // per-curve allocations beyond the rare chain edit itself).
    void removePluginCurves(int trackId, int removedIndex);
    void removeSendCurves(int trackId, int removedIndex);
    void swapPluginCurves(int trackId, int indexA, int indexB);

    // Control-thread access, used by ProjectManager while transport is
    // stopped (no concurrent audio-thread access). Copies the curve keys.
    std::vector<std::pair<int, juce::String>> getCurveKeys() const;

    // Key: (trackId, paramId)
    std::map<std::pair<int, juce::String>, AutomationCurve> curves;

private:
    mutable juce::SpinLock lock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AutomationSystem)
};
