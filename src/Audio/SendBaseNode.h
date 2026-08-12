#pragma once
#include <JuceHeader.h>
#include <atomic>

// Per-send base processing node ("base" = the send's own volume/pan/mute
// stage), placed in the graph on each send path (post plugin chain, pre
// destination). The volume, pan and mute targets are read
// from atomic references on every block, so they can be changed from any
// thread (UI, RPC or audio-thread automation); dsp::Gain + dsp::Panner apply
// the level with internal smoothing to avoid clicks (same treatment as the
// track fader stage, TrackBaseNode).
//
// The atomics are owned by Track::SendEntry (heap-allocated so they outlive
// the entry while the old render sequence still references this node).
class SendBaseNode : public juce::AudioProcessor
{
public:
    SendBaseNode(const std::atomic<float>& volumeRef, const std::atomic<float>& panRef,
                 const std::atomic<bool>& muteRef)
        : volumeRef(volumeRef), panRef(panRef), muteRef(muteRef)
    {
        setPlayConfigDetails(2, 2, 44100.0, 512);
    }

    const juce::String getName() const override { return "Send Level"; }
    void prepareToPlay(double sampleRate, int samplesPerBlock) override
    {
        juce::dsp::ProcessSpec spec{ sampleRate, static_cast<juce::uint32>(samplesPerBlock), 2 };
        gain.prepare(spec);
        panner.prepare(spec);
    }
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        if (muteRef.load(std::memory_order_relaxed))
        {
            buffer.clear();
            return;
        }

        gain.setGainLinear(volumeRef.load(std::memory_order_relaxed));
        panner.setPan(panRef.load(std::memory_order_relaxed));

        juce::dsp::AudioBlock<float> block(buffer);
        juce::dsp::ProcessContextReplacing<float> context(block);
        gain.process(context);
        panner.process(context);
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
    const std::atomic<float>& volumeRef;
    const std::atomic<float>& panRef;
    const std::atomic<bool>& muteRef;
    juce::dsp::Gain<float> gain;
    juce::dsp::Panner<float> panner;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SendBaseNode)
};
