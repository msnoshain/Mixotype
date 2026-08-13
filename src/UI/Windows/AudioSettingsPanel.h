#pragma once
#include <JuceHeader.h>
#include "../UiHelpers.h"

// A settings panel for selecting audio devices, sample rates, buffer sizes
// and for displaying the current latency of the selected device.
//
// The panel is a custom form (UiDesign.md §8.4/§8.8) replacing JUCE's
// AudioDeviceSelectorComponent so every "info + controls" page follows the
// form-page standard: a 110px left label column (monospace 15px secondary
// colour, left-aligned) + a control column, rows 28px with 24px controls.
// The device logic (enumeration, config application, channel toggling with
// min/max enforcement, MIDI enablement) is ported faithfully from the JUCE
// component, so the behaviour is unchanged.
class AudioSettingsPanel : public juce::Component,
                           public juce::ChangeListener,
                           public TextRefreshable
{
public:
    explicit AudioSettingsPanel(juce::AudioDeviceManager& deviceManager);
    ~AudioSettingsPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;

    // TextRefreshable: re-applies the form labels / buttons / tooltips in
    // place (the rows are created once; a device change rebuilds them).
    void refreshTexts() override;

private:
    // Live input level meter (next to the input row): polls the device's
    // input level at 20Hz and renders via MixotypeLookAndFeel::drawLevelMeter.
    class InputLevelMeter : public juce::Component, public juce::Timer
    {
    public:
        explicit InputLevelMeter(juce::AudioDeviceManager& dm);
        void paint(juce::Graphics& g) override;
        void timerCallback() override;

    private:
        juce::AudioDeviceManager& deviceManager;
        juce::AudioDeviceManager::LevelMeter::Ptr inputLevelGetter;
        float level = 0.0f;
    };

    // Scrollable form content: owns every row widget. Rows are created by
    // updateAllControls (persistent rows: device type + MIDI inputs; the
    // rows in between are per-device-type and rebuilt when the type
    // changes) and laid out in resized() against the form-page constants
    // (UiHelpers, UiDesign.md §8.8).
    class Form : public juce::Component
    {
    public:
        void resized() override;

        // Persistent rows.
        std::unique_ptr<juce::Label> deviceTypeLabel;
        std::unique_ptr<juce::ComboBox> deviceTypeBox;
        std::unique_ptr<juce::Label> midiLabel;
        std::vector<std::unique_ptr<juce::ToggleButton>> midiToggles;

        // Per-device-type rows.
        std::unique_ptr<juce::Label> outputLabel, inputLabel;
        std::unique_ptr<juce::ComboBox> outputBox, inputBox;
        std::unique_ptr<juce::TextButton> testButton;
        std::unique_ptr<InputLevelMeter> inputLevelMeter;
        std::unique_ptr<juce::Label> outputChanLabel, inputChanLabel;
        std::vector<std::unique_ptr<juce::ToggleButton>> outputChanToggles, inputChanToggles;
        std::unique_ptr<juce::TextButton> advancedButton;
        std::unique_ptr<juce::Label> sampleRateLabel, bufferSizeLabel;
        std::unique_ptr<juce::ComboBox> sampleRateBox, bufferSizeBox;
        std::unique_ptr<juce::TextButton> controlPanelButton, resetDeviceButton;
        bool advancedOpen = false; // sample rate / buffer rows revealed
    };

    juce::AudioDeviceManager& deviceManager;
    std::unique_ptr<juce::Viewport> viewport;
    std::unique_ptr<Form> form;
    juce::Label latencyLabel;

    juce::String currentDeviceType; // rebuild trigger for the per-type rows

    juce::AudioIODeviceType* getCurrentType() const;
    void updateAllControls();
    void clearPerTypeRows();
    void updatePerTypeRows();
    void updateDeviceTypeComboBox();
    void updateMidiToggles();
    void updateChannelToggles(std::vector<std::unique_ptr<juce::ToggleButton>>& toggles,
                              const juce::StringArray& channelNames, bool isInput);
    void updateSampleRateComboBox();
    void updateBufferSizeComboBox();
    void updateControlPanelButton();
    void addDeviceNames(juce::ComboBox& box, bool isInput);
    void updateSelectedDevice(juce::ComboBox& box, bool isInput);
    int findSelectedDeviceIndex(bool isInput) const;
    void updateConfig(bool updateOutput, bool updateInput, bool updateSampleRate, bool updateBufferSize);
    void flipChannel(bool isInput, int row);
    void changeDeviceType();
    void toggleAdvanced();
    void playTestTone();
    void showDeviceControlPanel();
    void resetDevice();
    void updateLatencyLabel();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioSettingsPanel)
};
