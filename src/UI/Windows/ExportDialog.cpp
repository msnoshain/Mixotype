#include "ExportDialog.h"
#include "../MixotypeLookAndFeel.h"
#include "../../Utils/NativeDialogs.h"

namespace
{
    constexpr int rowHeight = 28;
    constexpr int labelWidth = 110;
}

//==============================================================================
// Form content (the DocumentWindow's content component).

ExportDialog::Form::Form(ExportDialog& ownerRef)
    : owner(ownerRef)
{
    // --- Output file row ---
    fileLabel.setText("Output File", juce::dontSendNotification);
    fileLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
    fileLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    fileLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(fileLabel);

    fileEditor.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
    fileEditor.setText(owner.defaultPath.getFullPathName());
    addAndMakeVisible(fileEditor);

    browseButton.setButtonText("Browse...");
    browseButton.onClick = [this] { owner.browseForFile(); };
    addAndMakeVisible(browseButton);

    // --- Range row ---
    rangeLabel.setText("Range", juce::dontSendNotification);
    rangeLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
    rangeLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    rangeLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(rangeLabel);

    rangeBox.addItem("Whole Project", 1);
    rangeBox.addItem(owner.loopAvailable ? "Loop Region" : "Loop Region (no loop set)", 2);
    rangeBox.setSelectedId(1);
    if (!owner.loopAvailable)
        rangeBox.setItemEnabled(2, false);
    addAndMakeVisible(rangeBox);

    // --- Bit depth row ---
    bitDepthLabel.setText("Bit Depth", juce::dontSendNotification);
    bitDepthLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
    bitDepthLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    bitDepthLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(bitDepthLabel);

    bitDepthBox.addItem("16-bit", 16);
    bitDepthBox.addItem("24-bit", 24);
    bitDepthBox.addItem("32-bit float", 32);
    const int bits = (owner.projectBitDepth == 16 || owner.projectBitDepth == 24)
                         ? owner.projectBitDepth : 32;
    bitDepthBox.setSelectedId(bits);
    addAndMakeVisible(bitDepthBox);

    // --- Sample rate row ---
    sampleRateLabel.setText("Sample Rate", juce::dontSendNotification);
    sampleRateLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
    sampleRateLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    sampleRateLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(sampleRateLabel);

    // First item = follow the project sample rate (id 0), then fixed rates.
    sampleRateBox.addItem("Project (" + juce::String((int) juce::roundToInt(owner.projectSampleRate))
                              + " Hz)", 0);
    for (double r : { 44100.0, 48000.0, 88200.0, 96000.0 })
        sampleRateBox.addItem(juce::String((int) r) + " Hz", (int) r);
    sampleRateBox.setSelectedId(0);
    addAndMakeVisible(sampleRateBox);

    // --- Buttons ---
    cancelButton.setButtonText("Cancel");
    cancelButton.onClick = [this] { owner.confirmOrCancel(false); };
    addAndMakeVisible(cancelButton);

    exportButton.setButtonText("Export");
    exportButton.onClick = [this] { owner.confirmOrCancel(true); };
    addAndMakeVisible(exportButton);
}

void ExportDialog::Form::paint(juce::Graphics& g)
{
    g.fillAll(MixotypeLookAndFeel::elevatedColour);
}

void ExportDialog::Form::resized()
{
    const auto area = getLocalBounds().reduced(MixotypeLookAndFeel::space5,
                                               MixotypeLookAndFeel::space5);
    int y = area.getY();
    const auto row = [&](juce::Component& label, juce::Component& control)
    {
        label.setBounds(area.getX(), y, labelWidth, rowHeight);
        control.setBounds(area.getX() + labelWidth + MixotypeLookAndFeel::space2,
                          y + 2, area.getWidth() - labelWidth - MixotypeLookAndFeel::space2,
                          rowHeight - 4);
        y += rowHeight + MixotypeLookAndFeel::space2;
    };

    // File: editor + browse button share the control column.
    fileLabel.setBounds(area.getX(), y, labelWidth, rowHeight);
    fileEditor.setBounds(area.getX() + labelWidth + MixotypeLookAndFeel::space2,
                         y + 2, area.getWidth() - labelWidth - MixotypeLookAndFeel::space2 - 92,
                         rowHeight - 4);
    browseButton.setBounds(area.getRight() - 84, y, 84, rowHeight - 4);
    y += rowHeight + MixotypeLookAndFeel::space2;

    row(rangeLabel, rangeBox);
    row(bitDepthLabel, bitDepthBox);
    row(sampleRateLabel, sampleRateBox);

    const int buttonY = area.getBottom() - 30;
    cancelButton.setBounds(area.getRight() - 170, buttonY, 80, 28);
    exportButton.setBounds(area.getRight() - 84, buttonY, 84, 28);
}

//==============================================================================
// Dialog

ExportDialog::ExportDialog(int projectBitDepth, double projectSampleRate, bool loopAvailable,
                           const juce::File& defaultPath,
                           const std::function<void(const juce::File&,
                                                    const ProjectManager::ExportOptions&)>& onExport)
    : ChromeWindow("Export / Bounce", false),
      projectBitDepth(projectBitDepth),
      projectSampleRate(projectSampleRate),
      loopAvailable(loopAvailable),
      defaultPath(defaultPath),
      form(*this),
      onExportCallback(onExport)
{
    setContentNonOwned(&form, true);
    setResizable(false, false);
    setSize(500, 320);
    centreWithSize(500, 320);
    setVisible(true);
}

ExportDialog::~ExportDialog() = default;

void ExportDialog::browseForFile()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Export / Bounce",
        juce::File(form.fileEditor.getText().trim()).getParentDirectory()
            .getChildFile("Mixotype_Export.wav"),
        "*.wav");
    auto* raw = fileChooser.get();
    raw->launchAsync(juce::FileBrowserComponent::saveMode
                         | juce::FileBrowserComponent::canSelectFiles,
                     [this](const juce::FileChooser& fc)
    {
        auto target = fc.getResult();
        if (target == juce::File{})
            return; // cancelled
        if (target.getFileExtension().isEmpty())
            target = target.withFileExtension("wav");
        form.fileEditor.setText(target.getFullPathName(), juce::dontSendNotification);
    });
}

void ExportDialog::confirmOrCancel(bool confirm)
{
    if (!confirm)
    {
        closeButtonPressed();
        return;
    }

    auto path = form.fileEditor.getText().trim();
    if (path.isEmpty())
    {
        NativeDialogs::showWarning("Export / Bounce", "Choose an output file first.");
        return;
    }
    if (!path.endsWithIgnoreCase(".wav"))
        path += ".wav";

    ProjectManager::ExportOptions options;
    options.useLoopRange = form.rangeBox.getSelectedId() == 2;
    options.bitDepth = form.bitDepthBox.getSelectedId();
    options.sampleRate = form.sampleRateBox.getSelectedId(); // 0 = follow project

    if (onExportCallback != nullptr)
        onExportCallback(juce::File(path), options);
}
