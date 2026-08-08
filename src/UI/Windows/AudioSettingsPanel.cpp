#include "AudioSettingsPanel.h"
#include "../MixotypeLookAndFeel.h"

AudioSettingsPanel::AudioSettingsPanel(juce::AudioDeviceManager& dm)
    : deviceManager(dm)
{
    deviceSelector = std::make_unique<juce::AudioDeviceSelectorComponent>(
        deviceManager,
        0,      // minAudioInputChannels
        256,    // maxAudioInputChannels
        0,      // minAudioOutputChannels
        256,    // maxAudioOutputChannels
        true,   // showMidiInputOptions
        false,  // showMidiOutputSelector
        true,   // showChannelsAsStereoPairs
        true    // hideAdvancedOptionsWithButton
    );
    deviceSelector->setSize(getWidth(), 800);

    viewport = std::make_unique<juce::Viewport>();
    viewport->setViewedComponent(deviceSelector.get(), false);
    viewport->setScrollBarsShown(true, false);
    addAndMakeVisible(viewport.get());

    // Status bar (prototype .status-bar): 12px monospace numeric readout
    latencyLabel.setJustificationType(juce::Justification::centredLeft);
    latencyLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm, juce::Font::bold));
    latencyLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textColour);
    addAndMakeVisible(latencyLabel);

    updateLatencyLabel();
    deviceManager.addChangeListener(this);
}

AudioSettingsPanel::~AudioSettingsPanel()
{
    deviceManager.removeChangeListener(this);
}

void AudioSettingsPanel::paint(juce::Graphics& g)
{
    g.fillAll(MixotypeLookAndFeel::backgroundColour);
    // Status bar backdrop (prototype .status-bar: surface background, 3px rounded corners)
    g.setColour(MixotypeLookAndFeel::surfaceColour);
    g.fillRoundedRectangle(latencyLabel.getBounds().expanded(MixotypeLookAndFeel::space2,
                                                             MixotypeLookAndFeel::space1).toFloat(),
                           MixotypeLookAndFeel::radiusMd);
}

void AudioSettingsPanel::resized()
{
    // Panel padding 20px (spec §4.2 --space-5 panel padding); status bar 40px
    auto area = getLocalBounds().reduced(MixotypeLookAndFeel::space5);
    latencyLabel.setBounds(area.removeFromTop(32).reduced(MixotypeLookAndFeel::space2, 0));
    area.removeFromTop(MixotypeLookAndFeel::space4);
    viewport->setBounds(area);
    deviceSelector->setSize(area.getWidth(), deviceSelector->getHeight());
}

void AudioSettingsPanel::changeListenerCallback(juce::ChangeBroadcaster*)
{
    updateLatencyLabel();
    repaint();
}

void AudioSettingsPanel::updateLatencyLabel()
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        const auto sampleRate = device->getCurrentSampleRate();
        const auto outMs = (sampleRate > 0) ? device->getOutputLatencyInSamples() * 1000.0 / sampleRate : 0.0;
        const auto inMs = (sampleRate > 0) ? device->getInputLatencyInSamples() * 1000.0 / sampleRate : 0.0;
        latencyLabel.setText(
            juce::String::formatted("Sample rate: %d Hz   Buffer: %d samples   "
                                    "Output latency: %.1f ms   Input latency: %.1f ms",
                                    (int) sampleRate,
                                    device->getCurrentBufferSizeSamples(),
                                    outMs,
                                    inMs),
            juce::dontSendNotification);
    }
    else
    {
        latencyLabel.setText("No audio device active", juce::dontSendNotification);
    }
}
