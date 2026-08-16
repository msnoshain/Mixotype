#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace
{
// 编辑器背景：调音台面板色（--bg-panel #1A1A24，UiDesign.md §2.1 同源；
// 插件样式自成体系，颜色值在插件内自洽，见 plugins/AGENTS.md §4）
const auto editorBackgroundColour = juce::Colour (0xFF1A1A24);
} // namespace

MixoGainAudioProcessorEditor::MixoGainAudioProcessorEditor (MixoGainAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    setOpaque (true); // 编辑器自绘背景，不透出宿主窗口底色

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

    setSize (220, 240); // 旋钮半径减半，窗口随之缩小
}

MixoGainAudioProcessorEditor::~MixoGainAudioProcessorEditor() = default;

void MixoGainAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (editorBackgroundColour);
}

void MixoGainAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (20);
    // 旋钮区高度 = 气泡区(32) + 旋钮直径(92) + 数值框(22) + 间距余量(24)；
    // 旋钮在气泡区下顶对齐，余量形成旋钮与数值框之间约 18px 的间距
    gainSlider.setBounds (area.removeFromTop (170));
    gainLabel.setBounds (area);
}
