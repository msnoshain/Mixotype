#pragma once
#include <JuceHeader.h>
#include "Track.h"
#include "../Utils/LevelDetector.h"

// The per-track base processing node (the fader stage): applies the track's
// volume and pan to its signal and reports the post-fader level to the UI
// meter (windowed RMS, LevelDetector).
//
// Position in the graph: directly after the track's plugin chain. Sends tap
// the signal BEFORE this node (post-plugins, pre-fader), while the track's
// output routing takes the signal AFTER it - so the fader affects the main
// output but not the sends.
class TrackBaseNode : public juce::AudioProcessor
{
public:
    explicit TrackBaseNode(Track& track)
        : track(track)
    {
        setPlayConfigDetails(2, 2, 44100.0, 512);
    }

    const juce::String getName() const override
    {
        return "Track Gain " + juce::String(track.getId());
    }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override
    {
        juce::dsp::ProcessSpec spec{ sampleRate, static_cast<juce::uint32>(samplesPerBlock), 2 };
        gain.prepare(spec);
        panner.prepare(spec);
        levelDetector.prepare(sampleRate, samplesPerBlock);
    }
    void releaseResources() override {}

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        // Smoothed targets: safe from any thread without synchronising with
        // Track::setVolume()/setPan() (the same pattern the old in-track fader
        // used).
        gain.setGainLinear(track.getVolume());
        panner.setPan(track.getPan());

        juce::dsp::AudioBlock<float> block(buffer);
        juce::dsp::ProcessContextReplacing<float> context(block);
        gain.process(context);
        panner.process(context);

        // Meter level: windowed RMS across all channels (LevelDetector), so
        // the meter moves smoothly instead of jumping with every transient.
        levelDetector.processBlock(buffer);
        track.reportOutputPeak(levelDetector.getLevel());
    }

    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}

private:
    Track& track;
    juce::dsp::Gain<float> gain;
    juce::dsp::Panner<float> panner;
    LevelDetector levelDetector;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackBaseNode)
};
