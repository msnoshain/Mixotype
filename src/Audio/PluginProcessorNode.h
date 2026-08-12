#pragma once
#include <JuceHeader.h>
#include <atomic>

// An AudioProcessor that wraps a plugin instance so it can be hosted in the
// AudioProcessorGraph. The plugin instance is owned by the Track (control
// thread) and outlives this node; the node delegates processing and reports
// the plugin's latency so the graph can compensate it.
//
// Bypass: JUCE 9 removed AudioProcessor::setBypassed(); instead the wrapper
// reads the Track's atomic bypass flag. When bypassed it calls the plugin's
// processBlockBypassed() - the JUCE 9 host-side bypass entry point - which for
// VST3 sets the plugin's own bypass parameter (kIsBypass) and runs the plugin
// internally bypassed. The insert-bar bypass and the plugin's internal bypass
// are therefore the SAME property: either toggle drives the plugin's bypass
// parameter, and the plugin reports its bypassed latency (0 for most plugins,
// unchanged for lookahead designs), which the engine's latency sweep turns
// into a graph rebuild for delay compensation.
//
// Effective latency: a plugin without a bypass parameter is a genuine
// pass-through when bypassed (processBlockBypassed skips its processing), so
// the wrapper reports 0; a plugin with a bypass parameter enters its own
// internal bypass and its reported latency is what the signal path really
// has, so it is reported as-is.
inline int effectivePluginLatency(const std::atomic<bool>& bypassed,
                                  const juce::AudioProcessor& instance)
{
    if (bypassed.load(std::memory_order_relaxed) && instance.getBypassParameter() == nullptr)
        return 0;
    return instance.getLatencySamples();
}

class PluginProcessorNode : public juce::AudioProcessor
{
public:
    PluginProcessorNode(juce::AudioProcessor& plugin, const std::atomic<bool>* bypassFlag)
        : plugin(plugin), bypassFlag(bypassFlag)
    {
        setPlayConfigDetails(plugin.getTotalNumInputChannels(),
                             plugin.getTotalNumOutputChannels(),
                             44100.0, 512);
        setLatencySamples(effectivePluginLatency(*bypassFlag, plugin));
    }

    const juce::String getName() const override { return plugin.getName(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override
    {
        plugin.prepareToPlay(sampleRate, samplesPerBlock);
        setLatencySamples(effectivePluginLatency(*bypassFlag, plugin));
    }
    void releaseResources() override { plugin.releaseResources(); }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override
    {
        if (bypassFlag != nullptr && bypassFlag->load(std::memory_order_relaxed))
        {
            // The plugin's own bypass path (VST3: sets the bypass parameter
            // and processes internally bypassed), so its latency reporting
            // reflects the bypass and the engine's latency sweep can rebuild
            // the graph's delay compensation.
            plugin.processBlockBypassed(buffer, midiMessages);
            return;
        }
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
