#pragma once

#include <JuceHeader.h>

#include "../common/ui/MixoKnob.h"

class MixoGainAudioProcessor;

// MixoGain 编辑器：系列标准旋钮（MixoKnob，见 common/ui/MixoKnob.h）+ 数值框
// （SliderAttachment 与参数双向同步——宿主/RPC/自动化改参数时控件自动更新，
// 见 docs/Agents.md §2 约定 4 的状态投影原则）。
class MixoGainAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit MixoGainAudioProcessorEditor (MixoGainAudioProcessor&);
    ~MixoGainAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    MixoGainAudioProcessor& audioProcessor;
    MixoKnob gainSlider { 46.0f }; // 固定旋钮半径 46px（原自适应约 92px，减半；半径参数见 MixoKnob）
    juce::Label gainLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixoGainAudioProcessorEditor)
};
