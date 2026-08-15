#include "PluginEditor.h"
#include "PluginProcessor.h"

MixoGainAudioProcessorEditor::MixoGainAudioProcessorEditor (MixoGainAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    gainSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 20);
    gainSlider.setNumDecimalPlacesToDisplay (1);
    gainSlider.setTextValueSuffix (" dB"); // 数值框与悬浮气泡共用此格式
    addAndMakeVisible (gainSlider);

    // SliderAttachment 生命周期与编辑器一致（成员持有），销毁时自动断连
    gainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        audioProcessor.apvts, "gain", gainSlider);

    gainLabel.setText ("Gain (dB)", juce::dontSendNotification);
    gainLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (gainLabel);

    setSize (300, 320);
}

MixoGainAudioProcessorEditor::~MixoGainAudioProcessorEditor() = default;

void MixoGainAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (20);
    gainSlider.setBounds (area.removeFromTop (250)); // 顶部预留旋钮气泡区
    gainLabel.setBounds (area);
}
