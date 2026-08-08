#pragma once
#include <JuceHeader.h>

// A settings panel for selecting audio devices, sample rates, buffer sizes
// and for displaying the current latency of the selected device.
class AudioSettingsPanel : public juce::Component,
                           public juce::ChangeListener
{
public:
    explicit AudioSettingsPanel(juce::AudioDeviceManager& deviceManager);
    ~AudioSettingsPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;

private:
    juce::AudioDeviceManager& deviceManager;
    std::unique_ptr<juce::Viewport> viewport;
    std::unique_ptr<juce::AudioDeviceSelectorComponent> deviceSelector;
    juce::Label latencyLabel;

    void updateLatencyLabel();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioSettingsPanel)
};
