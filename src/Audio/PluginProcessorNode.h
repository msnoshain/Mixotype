#pragma once
#include <JuceHeader.h>
#include <atomic>

// An AudioProcessor that wraps a plugin instance so it can be hosted in the
// AudioProcessorGraph. The plugin instance is owned by the Track (control
// thread) and outlives this node; the node delegates processing and reports
// the plugin's latency so the graph can compensate it.
//
// Bypass: JUCE 9 removed AudioProcessor::setBypassed(); instead the wrapper
// reads the Track's atomic bypass flag. When bypassed, processing is skipped
// (the buffer already contains the input in place) while the node keeps
// reporting the plugin's latency, so the signal keeps its timing.
class PluginProcessorNode : public juce::AudioProcessor
{
public:
    PluginProcessorNode(juce::AudioProcessor& plugin, const std::atomic<bool>* bypassFlag)
        : plugin(plugin), bypassFlag(bypassFlag)
    {
        setPlayConfigDetails(plugin.getTotalNumInputChannels(),
                             plugin.getTotalNumOutputChannels(),
                             44100.0, 512);
        setLatencySamples(plugin.getLatencySamples());
    }

    const juce::String getName() const override { return plugin.getName(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override
    {
        plugin.prepareToPlay(sampleRate, samplesPerBlock);
        setLatencySamples(plugin.getLatencySamples());
    }
    void releaseResources() override { plugin.releaseResources(); }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override
    {
        if (bypassFlag != nullptr && bypassFlag->load(std::memory_order_relaxed))
            return; // pass-through: the buffer already holds the input in place
        plugin.processBlock(buffer, midiMessages);
    }

    bool acceptsMidi() const override { return plugin.acceptsMidi(); }
    bool producesMidi() const override { return plugin.producesMidi(); }
    double getTailLengthSeconds() const override { return plugin.getTailLengthSeconds(); }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return plugin.getNumPrograms(); }
    int getCurrentProgram() override { return plugin.getCurrentProgram(); }
    void setCurrentProgram(int index) override { plugin.setCurrentProgram(index); }
    const juce::String getProgramName(int index) override { return plugin.getProgramName(index); }
    void changeProgramName(int index, const juce::String& newName) override
    {
        plugin.changeProgramName(index, newName);
    }
    void getStateInformation(juce::MemoryBlock& destData) override
    {
        plugin.getStateInformation(destData);
    }
    void setStateInformation(const void* data, int sizeInBytes) override
    {
        plugin.setStateInformation(data, sizeInBytes);
    }

private:
    juce::AudioProcessor& plugin;
    const std::atomic<bool>* bypassFlag;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessorNode)
};
