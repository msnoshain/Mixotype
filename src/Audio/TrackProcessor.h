#pragma once
#include <JuceHeader.h>
#include "Track.h"

// An AudioProcessor that wraps a Track so it can be hosted in the
// AudioProcessorGraph. All processing is delegated to Track::processBlock().
// The transport position is read from the engine's atomic so clip playback
// and automation stay in sync with the timeline. Clip rendering is gated on
// (playing || rendering): the engine processes the graph while paused so the
// meters stay live (plugin self-noise and live input), but the frozen
// playhead must stay silent; offline renders run with the transport stopped
// and drive the graph themselves, so they count as "running".
class TrackProcessor : public juce::AudioProcessor
{
public:
    TrackProcessor(Track& track, const std::atomic<juce::int64>* position,
                   const std::atomic<bool>* playing, const std::atomic<bool>* rendering)
        : track(track), position(position), playing(playing), rendering(rendering)
    {
        setPlayConfigDetails(2, 2, 44100.0, 512);
    }

    const juce::String getName() const override { return "Track " + juce::String(track.getId()); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override
    {
        track.prepareToPlay(sampleRate, samplesPerBlock);
    }
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override
    {
        track.processBlock(buffer, midiMessages,
                           position != nullptr ? position->load(std::memory_order_relaxed) : 0,
                           (playing != nullptr && playing->load(std::memory_order_relaxed))
                               || (rendering != nullptr && rendering->load(std::memory_order_relaxed)));
    }
    bool acceptsMidi() const override { return true; }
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
    const std::atomic<juce::int64>* position;
    const std::atomic<bool>* playing;
    const std::atomic<bool>* rendering;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackProcessor)
};
