#pragma once
#include <JuceHeader.h>
#include "ChromeWindow.h"
#include "../UiHelpers.h"
#include "../../App/ProjectManager.h"

// Export / Bounce dialog (UiDesign.md §8.5): output file, render range
// (whole project / loop region), bit depth and sample rate. The project's
// bit depth and sample rate are the defaults; the caller owns this window and
// destroys it inside onExport (which runs on the message thread).
class ExportDialog : public ChromeWindow, public TextRefreshable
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

    // TextRefreshable: re-applies the window title and the form texts (the
    // combos' fixed-rate items are rebuilt with the selection restored; the
    // "Project (...)" item is rebuilt from the project rate).
    void refreshTexts() override;

private:
    class Form : public juce::Component
    {
    public:
        explicit Form(ExportDialog& owner);
        void paint(juce::Graphics& g) override;
        void resized() override;

        ExportDialog& owner;
        juce::Label fileLabel, rangeLabel, bitDepthLabel, sampleRateLabel;
        juce::Label exportModeLabel, monitoringLabel;
        juce::TextEditor fileEditor;
        juce::TextButton browseButton, exportButton, cancelButton;
        juce::ComboBox rangeBox, bitDepthBox, sampleRateBox;
        juce::ToggleButton realTimeCheck, muteCheck; // §5.2b checkboxes
    };

    int projectBitDepth = 32;
    double projectSampleRate = 48000.0;
    bool loopAvailable = false;
    // Sample-rate combo: the "Project (follow the project rate)" item id;
    // fixed rates use their Hz value as the id. Negative on purpose — JUCE
    // ComboBox treats id 0 as "no selection" and silently drops such items
    // (asserted in debug builds), which left the combo blank instead of
    // defaulting to the project rate.
    static constexpr int followProjectRateId = -1;
    juce::File defaultPath; // pre-filled output path
    std::function<void(const juce::File&, const ProjectManager::ExportOptions&)> onExportCallback;
    std::unique_ptr<juce::FileChooser> fileChooser; // must outlive the async dialog
    Form form; // declared last: its constructor reads the members above

    void browseForFile();
    void confirmOrCancel(bool confirm);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ExportDialog)
};
