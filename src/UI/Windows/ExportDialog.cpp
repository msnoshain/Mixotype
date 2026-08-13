#include "ExportDialog.h"
#include "MessageDialog.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"

//==============================================================================
// Form content (the DocumentWindow's content component). Row layout follows
// the form-page standard (UiDesign.md §8.8) via UiHelpers.

ExportDialog::Form::Form(ExportDialog& ownerRef)
    : owner(ownerRef)
{
    // --- Output file row ---
    fileLabel.setText("Output File", juce::dontSendNotification);
    UiHelpers::styleFormLabel(fileLabel);
    addAndMakeVisible(fileLabel);

    fileEditor.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontMd)); // §8.8
    fileEditor.setText(owner.defaultPath.getFullPathName());
    addAndMakeVisible(fileEditor);

    browseButton.setButtonText("Browse...");
    browseButton.onClick = [this] { owner.browseForFile(); };
    addAndMakeVisible(browseButton);

    // --- Range row ---
    rangeLabel.setText("Range", juce::dontSendNotification);
    UiHelpers::styleFormLabel(rangeLabel);
    addAndMakeVisible(rangeLabel);

    rangeBox.addItem("Whole Project", 1);
    rangeBox.addItem(owner.loopAvailable ? "Loop Region" : "Loop Region (no loop set)", 2);
    rangeBox.setSelectedId(1);
    if (!owner.loopAvailable)
        rangeBox.setItemEnabled(2, false);
    addAndMakeVisible(rangeBox);

    // --- Bit depth row ---
    bitDepthLabel.setText("Bit Depth", juce::dontSendNotification);
    UiHelpers::styleFormLabel(bitDepthLabel);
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
    UiHelpers::styleFormLabel(sampleRateLabel);
    addAndMakeVisible(sampleRateLabel);

    // First item = follow the project sample rate (the default selection),
    // then fixed rates.
    sampleRateBox.addItem("Project (" + juce::String((int) juce::roundToInt(owner.projectSampleRate))
                              + " Hz)", owner.followProjectRateId);
    for (double r : { 44100.0, 48000.0, 88200.0, 96000.0 })
        sampleRateBox.addItem(juce::String((int) r) + " Hz", (int) r);
    sampleRateBox.setSelectedId(owner.followProjectRateId);
    addAndMakeVisible(sampleRateBox);

    // --- Export mode row ---
    // Offline (the default, renders without playing) vs. real-time (the
    // project plays through the device while the master output is recorded).
    exportModeLabel.setText("Export Mode", juce::dontSendNotification);
    UiHelpers::styleFormLabel(exportModeLabel);
    addAndMakeVisible(exportModeLabel);

    realTimeCheck.setName("CheckBox"); // opt into the checkbox style (§5.2b)
    realTimeCheck.setButtonText("Real-time export");
    realTimeCheck.setTooltip("Plays the project through the audio device while recording "
                             "the master output; matches live playback (slower than offline).");
    realTimeCheck.onStateChange = [this] { muteCheck.setEnabled(realTimeCheck.getToggleState()); };
    addAndMakeVisible(realTimeCheck);

    // --- Monitoring row (real-time only) ---
    monitoringLabel.setText("Monitoring", juce::dontSendNotification);
    UiHelpers::styleFormLabel(monitoringLabel);
    addAndMakeVisible(monitoringLabel);

    muteCheck.setName("CheckBox");
    muteCheck.setButtonText("Mute output during export");
    muteCheck.setTooltip("Keeps the device silent while a real-time export records the mix.");
    muteCheck.setEnabled(false); // only meaningful in real-time mode
    addAndMakeVisible(muteCheck);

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

    // File: editor + browse button share the control column.
    fileLabel.setBounds(area.getX(), y, UiHelpers::formLabelWidth, UiHelpers::formRowHeight);
    fileEditor.setBounds(area.getX() + UiHelpers::formLabelWidth + MixotypeLookAndFeel::space2,
                         y + 2, area.getWidth() - UiHelpers::formLabelWidth - MixotypeLookAndFeel::space2 - 92,
                         UiHelpers::formRowHeight - 4);
    browseButton.setBounds(area.getRight() - 84, y, 84, UiHelpers::formRowHeight - 4);
    y += UiHelpers::formRowHeight + MixotypeLookAndFeel::space2;

    y = UiHelpers::layoutFormRow(area, y, rangeLabel, rangeBox);
    y = UiHelpers::layoutFormRow(area, y, bitDepthLabel, bitDepthBox);
    y = UiHelpers::layoutFormRow(area, y, sampleRateLabel, sampleRateBox);
    y = UiHelpers::layoutFormRow(area, y, exportModeLabel, realTimeCheck);
    y = UiHelpers::layoutFormRow(area, y, monitoringLabel, muteCheck);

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
        MessageDialog::showWarning("Export / Bounce", "Choose an output file first.");
        return;
    }
    if (!path.endsWithIgnoreCase(".wav"))
        path += ".wav";

    ProjectManager::ExportOptions options;
    options.useLoopRange = form.rangeBox.getSelectedId() == 2;
    options.bitDepth = form.bitDepthBox.getSelectedId();
    // The "Project" item (-1) and any no-selection state both mean 0 = follow
    // the project rate (ProjectManager::exportAudio resolves it).
    const int rateId = form.sampleRateBox.getSelectedId();
    options.sampleRate = rateId > 0 ? (double) rateId : 0.0;
    options.realTime = form.realTimeCheck.getToggleState();
    options.muteOutput = form.muteCheck.getToggleState();

    if (onExportCallback != nullptr)
        onExportCallback(juce::File(path), options);
}
