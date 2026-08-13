#pragma once
#include <JuceHeader.h>
#include <cmath>

// Windowed level detection for the mixer's level meters (UiDesign.md §8.2).
// The meters used to be instantaneous block peaks and jumped with every
// transient; this detector instead measures a "detection time window": a
// one-pole smoothing of the per-block RMS, so the bar moves like a VU-style
// level meter. The time constant is a named constant, not a control-thread
// setting - tweak windowSeconds to change the response.
//
// Real-time safe by construction: no locks, no allocation, no I/O - one
// per-block RMS and a single smoothed state variable. prepare() must be
// called off the audio callback (prepareToPlay / audioDeviceAboutToStart)
// before the first processBlock().
struct LevelDetector
{
    // Explicit default ctor: JUCE_DECLARE_NON_COPYABLE's private copy ctor
    // would otherwise suppress the implicit default one.
    LevelDetector() = default;

    // Detection window (seconds): how long a signal change takes to be
    // reflected in the reported level. 20 ms keeps the bar responsive without
    // the block-to-block jitter of an instantaneous peak; shorter is snappier,
    // longer is lazier.
    static constexpr double windowSeconds = 0.02;

    void prepare(double sampleRate, int blockSize)
    {
        // alpha per block, so the smoothing time constant is independent of
        // the device block size: level += alpha * (rms - level).
        const double blocksPerWindow = sampleRate * windowSeconds / jmax(1, blockSize);
        alpha = 1.0f - (float) std::exp(-1.0 / blocksPerWindow);
        level = 0.0f;
    }

    // Feed one block; takes the max RMS across channels (the same convention
    // as the old per-block peak meter).
    void processBlock(const juce::AudioBuffer<float>& buffer)
    {
        float maxRms = 0.0f;
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            maxRms = juce::jmax(maxRms, buffer.getRMSLevel(ch, 0, buffer.getNumSamples()));
        level += alpha * (maxRms - level);
    }

    // Feed one channel of a block (the split L/R meter bars: one detector
    // instance per channel, so each bar gets its own smoothed window).
    void processChannel(const juce::AudioBuffer<float>& buffer, int channel)
    {
        const float rms = buffer.getRMSLevel(channel, 0, buffer.getNumSamples());
        level += alpha * (rms - level);
    }

    float getLevel() const { return level; }

private:
    float alpha = 0.0f;
    float level = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LevelDetector)
};
