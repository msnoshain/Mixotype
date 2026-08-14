#pragma once
#include <JuceHeader.h>
#include <memory>

// Offline pitch shifting (pitch change WITHOUT duration change) for clips:
// time-stretch by 2^(semitones/12), then resample back to the original
// length — the two stages cancel each other's duration effect and leave
// only the pitch shift. Control-thread only (one-shot, baked into a new
// buffer), like TimeStretch.
class PitchShift
{
public:
    // Returns a new buffer with the same length as `source` shifted by
    // `semitones` (+12 = an octave up), or nullptr for an invalid range.
    static std::shared_ptr<juce::AudioBuffer<float>> shift(
        const juce::AudioBuffer<float>& source, double semitones);
};
