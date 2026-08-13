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
    fileLabel.setText(juce::translate("Output File"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(fileLabel);
    addAndMakeVisible(fileLabel);

    fileEditor.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontMd)); // §8.8
    fileEditor.setText(owner.defaultPath.getFullPathName());
    addAndMakeVisible(fileEditor);

    browseButton.setButtonText(juce::translate("Browse..."));
    browseButton.onClick = [this] { owner.browseForFile(); };
    addAndMakeVisible(browseButton);

    // --- Range row ---
    rangeLabel.setText(juce::translate("Range"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(rangeLabel);
    addAndMakeVisible(rangeLabel);

    rangeBox.addItem(juce::translate("Whole Project"), 1);
    rangeBox.addItem(juce::translate(owner.loopAvailable ? "Loop Region"
                                                         : "Loop Region (no loop set)"), 2);
    rangeBox.setSelectedId(1);
    if (!owner.loopAvailable)
        rangeBox.setItemEnabled(2, false);
    addAndMakeVisible(rangeBox);

    // --- Bit depth row ---
    bitDepthLabel.setText(juce::translate("Bit Depth"), juce::dontSendNotification);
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
    sampleRateLabel.setText(juce::translate("Sample Rate"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(sampleRateLabel);
    addAndMakeVisible(sampleRateLabel);

    // First item = follow the project sample rate (the default selection),
    // then fixed rates.
    sampleRateBox.addItem(juce::translate("Project ({1} Hz)")
                              .replace("{1}", juce::String((int) juce::roundToInt(
                                                        owner.projectSampleRate))),
                          owner.followProjectRateId);
    for (double r : { 44100.0, 48000.0, 88200.0, 96000.0 })
        sampleRateBox.addItem(juce::String((int) r) + " Hz", (int) r);
    sampleRateBox.setSelectedId(owner.followProjectRateId);
    addAndMakeVisible(sampleRateBox);

    // --- Export mode row ---
    // Offline (the default, renders without playing) vs. real-time (the
    // project plays through the device while the master output is recorded).
    exportModeLabel.setText(juce::translate("Export Mode"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(exportModeLabel);
    addAndMakeVisible(exportModeLabel);

    realTimeCheck.setName("CheckBox"); // opt into the checkbox style (§5.2b)
    realTimeCheck.setButtonText(juce::translate("Real-time export"));
    realTimeCheck.setTooltip(juce::translate(
        "Plays the project through the audio device while recording the master output; "
        "matches live playback (slower than offline)."));
    realTimeCheck.onStateChange = [this] { muteCheck.setEnabled(realTimeCheck.getToggleState()); };
    addAndMakeVisible(realTimeCheck);

    // --- Monitoring row (real-time only) ---
    monitoringLabel.setText(juce::translate("Monitoring"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(monitoringLabel);
    addAndMakeVisible(monitoringLabel);

    muteCheck.setName("CheckBox");
    muteCheck.setButtonText(juce::translate("Mute output during export"));
    muteCheck.setTooltip(juce::translate(
        "Keeps the device silent while a real-time export records the mix."));
    muteCheck.setEnabled(false); // only meaningful in real-time mode
    addAndMakeVisible(muteCheck);

    // --- Buttons ---
    cancelButton.setButtonText(juce::translate("Cancel"));
    cancelButton.onClick = [this] { owner.confirmOrCancel(false); };
    addAndMakeVisible(cancelButton);

    exportButton.setButtonText(juce::translate("Export"));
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
    : ChromeWindow(juce::translate("Export / Bounce"), false),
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

void ExportDialog::refreshTexts()
{
    setName(juce::translate("Export / Bounce"));
    auto& f = form;
    f.fileLabel.setText(juce::translate("Output File"), juce::dontSendNotification);
    f.rangeLabel.setText(juce::translate("Range"), juce::dontSendNotification);
    f.bitDepthLabel.setText(juce::translate("Bit Depth"), juce::dontSendNotification);
    f.sampleRateLabel.setText(juce::translate("Sample Rate"), juce::dontSendNotification);
    f.exportModeLabel.setText(juce::translate("Export Mode"), juce::dontSendNotification);
    f.monitoringLabel.setText(juce::translate("Monitoring"), juce::dontSendNotification);
    f.browseButton.setButtonText(juce::translate("Browse..."));
    f.exportButton.setButtonText(juce::translate("Export"));
    f.cancelButton.setButtonText(juce::translate("Cancel"));
    f.realTimeCheck.setButtonText(juce::translate("Real-time export"));
    f.realTimeCheck.setTooltip(juce::translate(
        "Plays the project through the audio device while recording the master output; "
        "matches live playback (slower than offline)."));
    f.muteCheck.setButtonText(juce::translate("Mute output during export"));
    f.muteCheck.setTooltip(juce::translate(
        "Keeps the device silent while a real-time export records the mix."));

    // The combos' items were added once in the constructor: rebuild them
    // with the selection restored (the range combo's enabled state too).
    const int rangeId = f.rangeBox.getSelectedId();
    f.rangeBox.clear(juce::dontSendNotification);
    f.rangeBox.addItem(juce::translate("Whole Project"), 1);
    f.rangeBox.addItem(juce::translate(loopAvailable ? "Loop Region"
                                                     : "Loop Region (no loop set)"), 2);
    f.rangeBox.setItemEnabled(2, loopAvailable);
    f.rangeBox.setSelectedId(rangeId, juce::dontSendNotification);

    const int bitId = f.bitDepthBox.getSelectedId();
    f.bitDepthBox.clear(juce::dontSendNotification);
    f.bitDepthBox.addItem("16-bit", 16);
    f.bitDepthBox.addItem("24-bit", 24);
    f.bitDepthBox.addItem("32-bit float", 32);
    f.bitDepthBox.setSelectedId(bitId, juce::dontSendNotification);

    const int rateId = f.sampleRateBox.getSelectedId();
    f.sampleRateBox.clear(juce::dontSendNotification);
    f.sampleRateBox.addItem(juce::translate("Project ({1} Hz)")
                                .replace("{1}", juce::String((int) juce::roundToInt(
                                                          projectSampleRate))),
                            followProjectRateId);
    for (double r : { 44100.0, 48000.0, 88200.0, 96000.0 })
        f.sampleRateBox.addItem(juce::String((int) r) + " Hz", (int) r);
    f.sampleRateBox.setSelectedId(rateId, juce::dontSendNotification);
}

void ExportDialog::browseForFile()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        juce::translate("Export / Bounce"),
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
        MessageDialog::showWarning(juce::translate("Export / Bounce"),
                                   juce::translate("Choose an output file first."));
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
