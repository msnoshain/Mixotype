#pragma once
#include <JuceHeader.h>
#include "ChromeWindow.h"
#include "../../App/ProjectManager.h"

// Export / Bounce dialog (UI_DESIGN.md §8.x): output file, render range
// (whole project / loop region), bit depth and sample rate. The project's
// bit depth and sample rate are the defaults; the caller owns this window and
// destroys it inside onExport (which runs on the message thread).
class ExportDialog : public ChromeWindow
{
public:
    // projectBitDepth / projectSampleRate: defaults for the combos
    // loopAvailable: whether "Loop Region" is a valid range choice
    // defaultPath: pre-filled output path (the project's Export/ folder when
    // the project is saved, the user's home otherwise)
    // onExport(file, options): the validated export request
    ExportDialog(int projectBitDepth, double projectSampleRate, bool loopAvailable,
                 const juce::File& defaultPath,
                 const std::function<void(const juce::File&,
                                          const ProjectManager::ExportOptions&)>& onExport);
    ~ExportDialog() override;

private:
    class Form : public juce::Component
    {
    public:
        explicit Form(ExportDialog& owner);
        void paint(juce::Graphics& g) override;
        void resized() override;

        ExportDialog& owner;
        juce::Label fileLabel, rangeLabel, bitDepthLabel, sampleRateLabel;
        juce::TextEditor fileEditor;
        juce::TextButton browseButton, exportButton, cancelButton;
        juce::ComboBox rangeBox, bitDepthBox, sampleRateBox;
    };

    int projectBitDepth = 32;
    double projectSampleRate = 48000.0;
    bool loopAvailable = false;
    juce::File defaultPath; // pre-filled output path
    std::function<void(const juce::File&, const ProjectManager::ExportOptions&)> onExportCallback;
    std::unique_ptr<juce::FileChooser> fileChooser; // must outlive the async dialog
    Form form; // declared last: its constructor reads the members above

    void browseForFile();
    void confirmOrCancel(bool confirm);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ExportDialog)
};
