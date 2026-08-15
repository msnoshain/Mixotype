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

    void resized() override;

private:
    MixoGainAudioProcessor& audioProcessor;
    MixoKnob gainSlider;
    juce::Label gainLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixoGainAudioProcessorEditor)
};
