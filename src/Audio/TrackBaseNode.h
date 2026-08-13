#pragma once
#include <JuceHeader.h>
#include "Track.h"
#include "../Utils/LevelDetector.h"

// The per-track base processing node (the fader stage): applies the track's
// volume and pan to its signal and reports the post-fader per-channel levels
// to the UI meter (windowed RMS, LevelDetector). The pan is a stereo balance
// on a stereo track and an equal-power placement of the mono signal on a mono
// track (whose channels carry the same downmixed signal).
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
        levelDetectorL.prepare(sampleRate, samplesPerBlock);
        levelDetectorR.prepare(sampleRate, samplesPerBlock);
        // The mono placement gains must start at the CURRENT pan (not 0):
        // a graph rebuild re-runs prepareToPlay, and a 0-start ramp would
        // fade the mono signal in from silence over 20ms on every plugin
        // add / routing change.
        const float startAngle = (track.getPan() + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        monoPanGainL.setCurrentAndTargetValue(std::cos(startAngle));
        monoPanGainR.setCurrentAndTargetValue(std::sin(startAngle));
        monoPanGainL.reset(sampleRate, 0.02);
        monoPanGainR.reset(sampleRate, 0.02);
    }
    void releaseResources() override {}

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        // Smoothed targets: safe from any thread without synchronising with
        // Track::setVolume()/setPan() (the same pattern the old in-track fader
        // used).
        gain.setGainLinear(track.getVolume());

        juce::dsp::AudioBlock<float> block(buffer);
        juce::dsp::ProcessContextReplacing<float> context(block);
        gain.process(context);

        // Pan depends on the working mode. A stereo track carries a channel
        // pair, so the pan works as a balance (juce's Panner, both sides at
        // 1.0 in the centre). A mono track's two channels hold the SAME mono
        // signal - a balance would do nothing - so the pan places that mono
        // signal in the stereo field instead (equal-power: cos/sin gains).
        // The conversion happens in Track::renderClips, before the plugin
        // chain and the sends; this node only positions what the chain
        // produced.
        if (track.getWorkingMode() == Track::WorkingMode::Mono)
        {
            const float angle = (track.getPan() + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
            monoPanGainL.setTargetValue(std::cos(angle));
            monoPanGainR.setTargetValue(std::sin(angle));
            auto* l = buffer.getWritePointer(0);
            auto* r = buffer.getWritePointer(1);
            const int n = buffer.getNumSamples();
            for (int i = 0; i < n; ++i)
            {
                l[i] *= monoPanGainL.getNextValue();
                r[i] *= monoPanGainR.getNextValue();
            }
        }
        else
        {
            panner.setPan(track.getPan());
            panner.process(context);
        }

        // Meter levels: windowed per-channel RMS (LevelDetector), so each
        // stereo meter bar moves smoothly instead of jumping with every
        // transient. A mono track reports the placed signal's levels (the two
        // bars read the same value at centre pan).
        levelDetectorL.processChannel(buffer, 0);
        levelDetectorR.processChannel(buffer, 1);
        track.reportOutputPeaks(levelDetectorL.getLevel(), levelDetectorR.getLevel());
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
    // Mono-track pan placement gains (equal-power), smoothed so automation
    // moves glide instead of zipper (JUCE 9: SmoothedValue lives in juce::,
    // not juce::dsp::).
    juce::SmoothedValue<float> monoPanGainL, monoPanGainR;
    LevelDetector levelDetectorL, levelDetectorR;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackBaseNode)
};
