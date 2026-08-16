#pragma once

#include <JuceHeader.h>

// MixoGain：示例增益插件，验证整条插件构建链路（DSP + 参数 + 编辑器 + 多格式打包）。
// 实时规则与 DAW 引擎一致：processBlock 零分配、零锁、零 I/O（见 docs/Agents.md §6.1）。
class MixoGainAudioProcessor final : public juce::AudioProcessor
{
public:
    MixoGainAudioProcessor();
    ~MixoGainAudioProcessor() override;

    // AudioProcessor 纯虚接口
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;
    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    double getTailLengthSeconds() const override;
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    std::atomic<float>* gainParam = nullptr; // apvts 参数缓存指针（音频线程免锁读）
    juce::dsp::Gain<float> gainProcessor;    // 内置平滑（ramp），参数变化不爆音

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixoGainAudioProcessor)
};
