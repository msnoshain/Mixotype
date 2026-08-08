#pragma once
#include <JuceHeader.h>
#include "ChromeWindow.h"

// New-Project dialog (UI_DESIGN.md §8.x): asks for the project name, location
// folder, sample rate and bit depth before creating the project directory
// (Name/Name.mxp + Audio/ + Cache/). Cancel runs nothing; onConfirm runs on
// the message thread when the user clicks Create (the caller owns this window
// and is expected to destroy it inside the callback).
//
// Styling comes from the global MixotypeLookAndFeel (all widgets use the
// standard tokens); this class only handles the form layout and validation.
class NewProjectDialog : public ChromeWindow
{
public:
    // currentDeviceRate: pre-selects the sample rate matching the audio device
    // onConfirm(name, location, sampleRate, bitDepth, copyAudioOnImport)
    NewProjectDialog(double currentDeviceRate,
                     const std::function<void(const juce::String&, const juce::File&,
                                              double, int, bool)>& onConfirm);
    ~NewProjectDialog() override;

private:
    class Form : public juce::Component
    {
    public:
        explicit Form(NewProjectDialog& owner);
        void paint(juce::Graphics& g) override;
        void resized() override;

        NewProjectDialog& owner;
        juce::Label nameLabel, locationLabel, sampleRateLabel, bitDepthLabel;
        juce::TextEditor nameEditor;
        juce::Label locationDisplay;
        juce::TextButton browseButton, createButton, cancelButton;
        juce::ComboBox sampleRateBox, bitDepthBox;
        juce::ToggleButton copyAudioToggle;
        juce::File locationDir;
    };

    double initialDeviceRate = 0.0; // pre-selection for the sample-rate combo
    std::function<void(const juce::String&, const juce::File&, double, int, bool)> onConfirmCallback;
    std::unique_ptr<juce::FileChooser> folderChooser; // must outlive the async dialog
    Form form; // declared last: its constructor reads the members above

    void browseForFolder();
    void confirmOrCancel(bool create);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NewProjectDialog)
};
