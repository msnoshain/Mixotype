#include "PluginEditor.h"
#include "PluginProcessor.h"

MixoGainAudioProcessorEditor::MixoGainAudioProcessorEditor (MixoGainAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    gainSlider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    gainSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 20);
    addAndMakeVisible (gainSlider);

    // SliderAttachment 生命周期与编辑器一致（成员持有），销毁时自动断连
    gainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        audioProcessor.apvts, "gain", gainSlider);

    gainLabel.setText ("Gain (dB)", juce::dontSendNotification);
    gainLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (gainLabel);

    setSize (300, 260);
}

MixoGainAudioProcessorEditor::~MixoGainAudioProcessorEditor() = default;

void MixoGainAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (20);
    gainSlider.setBounds (area.removeFromTop (200));
    gainLabel.setBounds (area);
}
