#pragma once
#include <JuceHeader.h>
#include <memory>

// Offline time-stretching (pitch-preserving duration change) for clips.
//
// WSOLA (waveform-similarity overlap-add): the output is the overlap-added
// sum of source windows; each window's placement is nudged to the source
// position that best matches the previous window's tail, which keeps the
// phase coherent and the pitch unchanged. Control-thread only — clip
// stretch is an explicit, one-shot operation (the result is baked into a
// new buffer), never a real-time process.
class TimeStretch
{
public:
    // Returns a new buffer whose length is source.getNumSamples() * factor
    // (factor < 1 = shorter/faster, > 1 = longer/slower), or nullptr for an
    // invalid factor. Channels are processed independently; the overlap
    // search runs on the first channel only and the winning offset is
    // applied to every channel (they share the source's timing).
    static std::shared_ptr<juce::AudioBuffer<float>> stretch(
        const juce::AudioBuffer<float>& source, double factor);
};
