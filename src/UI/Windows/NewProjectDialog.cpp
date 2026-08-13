#include "NewProjectDialog.h"
#include "MessageDialog.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"

//==============================================================================
// Form content (the DocumentWindow's content component: sits below the title
// bar, owns the widgets and their layout). Row layout follows the form-page
// standard (UiDesign.md §8.8) via UiHelpers.

NewProjectDialog::Form::Form(NewProjectDialog& ownerRef)
    : owner(ownerRef)
{
    // --- Name row ---
    nameLabel.setText(juce::translate("Project Name"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(nameLabel);
    addAndMakeVisible(nameLabel);

    nameEditor.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontMd)); // §8.8
    nameEditor.setText(juce::translate("Untitled Project"));
    nameEditor.setSelectAllWhenFocused(true);
    addAndMakeVisible(nameEditor);

    // --- Location row ---
    locationLabel.setText(juce::translate("Location"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(locationLabel);
    addAndMakeVisible(locationLabel);

    locationDir = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    locationDisplay.setText(locationDir.getFullPathName(), juce::dontSendNotification);
    locationDisplay.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontMd)); // §8.8
    locationDisplay.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textColour);
    locationDisplay.setColour(juce::Label::backgroundColourId, MixotypeLookAndFeel::surfaceColour);
    locationDisplay.setJustificationType(juce::Justification::centredLeft);
    locationDisplay.setTooltip(locationDir.getFullPathName());
    addAndMakeVisible(locationDisplay);

    browseButton.setButtonText(juce::translate("Browse..."));
    browseButton.onClick = [this] { owner.browseForFolder(); };
    addAndMakeVisible(browseButton);

    // --- Sample rate row ---
    sampleRateLabel.setText(juce::translate("Sample Rate"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(sampleRateLabel);
    addAndMakeVisible(sampleRateLabel);

    static const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };
    for (double r : rates)
        sampleRateBox.addItem(juce::String((int) r) + " Hz", (int) r);
    int selected = (int) 48000.0;
    if (owner.initialDeviceRate > 0.0)
        for (double r : rates)
            if (juce::approximatelyEqual(r, owner.initialDeviceRate))
                selected = (int) r;
    sampleRateBox.setSelectedId(selected);
    addAndMakeVisible(sampleRateBox);

    // --- Bit depth row ---
    bitDepthLabel.setText(juce::translate("Bit Depth"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(bitDepthLabel);
    addAndMakeVisible(bitDepthLabel);

    bitDepthBox.addItem("16-bit", 16);
    bitDepthBox.addItem("24-bit", 24);
    bitDepthBox.addItem("32-bit float", 32);
    bitDepthBox.setSelectedId(24);
    addAndMakeVisible(bitDepthBox);

    // --- Copy-audio policy (default on: project stays self-contained) ---
    // Named "CheckBox" to opt into the checkbox style (UiDesign.md §5.2b).
    // The label is short enough for the control column at 17px (§8.8).
    copyAudioToggle.setName("CheckBox");
    copyAudioToggle.setButtonText(juce::translate("Copy imported audio into the project"));
    copyAudioToggle.setToggleState(true, juce::dontSendNotification);
    copyAudioToggle.setTooltip(juce::translate(
        "When enabled, importing a file copies the ORIGINAL audio into the project's "
        "Audio/ folder (the resampled audio is never written - only a Cache/ speed-up "
        "may be generated)."));
    addAndMakeVisible(copyAudioToggle);

    // --- Buttons ---
    cancelButton.setButtonText(juce::translate("Cancel"));
    cancelButton.onClick = [this] { owner.confirmOrCancel(false); };
    addAndMakeVisible(cancelButton);

    // "Create" rather than "Create Project": short enough to fit the 84px
    // button at natural width (button text never shrinks, §8.8).
    createButton.setButtonText(juce::translate("Create"));
    createButton.onClick = [this] { owner.confirmOrCancel(true); };
    addAndMakeVisible(createButton);
}

void NewProjectDialog::Form::paint(juce::Graphics& g)
{
    g.fillAll(MixotypeLookAndFeel::elevatedColour);
}

void NewProjectDialog::Form::resized()
{
    const auto area = getLocalBounds().reduced(MixotypeLookAndFeel::space5,
                                               MixotypeLookAndFeel::space5);
    int y = area.getY();
    y = UiHelpers::layoutFormRow(area, y, nameLabel, nameEditor);

    // Location: path display + browse button share the control column.
    locationLabel.setBounds(area.getX(), y, UiHelpers::formLabelWidth, UiHelpers::formRowHeight);
    locationDisplay.setBounds(area.getX() + UiHelpers::formLabelWidth + MixotypeLookAndFeel::space2,
                              y + 2, area.getWidth() - UiHelpers::formLabelWidth - MixotypeLookAndFeel::space2 - 92,
                              UiHelpers::formRowHeight - 4);
    browseButton.setBounds(area.getRight() - 84, y, 84, UiHelpers::formRowHeight - 4);
    y += UiHelpers::formRowHeight + MixotypeLookAndFeel::space2;

    y = UiHelpers::layoutFormRow(area, y, sampleRateLabel, sampleRateBox);
    y = UiHelpers::layoutFormRow(area, y, bitDepthLabel, bitDepthBox);

    // Copy-audio toggle spans the control column (13px text like M/S buttons).
    copyAudioToggle.setBounds(area.getX() + UiHelpers::formLabelWidth + MixotypeLookAndFeel::space2,
                              y, area.getWidth() - UiHelpers::formLabelWidth - MixotypeLookAndFeel::space2,
                              UiHelpers::formRowHeight);
    y += UiHelpers::formRowHeight + MixotypeLookAndFeel::space2;

    // Buttons bottom-right.
    const int buttonY = area.getBottom() - 30;
    cancelButton.setBounds(area.getRight() - 170, buttonY, 80, 28);
    createButton.setBounds(area.getRight() - 84, buttonY, 84, 28);
}

//==============================================================================
// Dialog

NewProjectDialog::NewProjectDialog(
    double currentDeviceRate,
    const std::function<void(const juce::String&, const juce::File&, double, int, bool)>& onConfirm)
    : ChromeWindow(juce::translate("New Project"), false),
      initialDeviceRate(currentDeviceRate),
      form(*this),
      onConfirmCallback(onConfirm)
{
    setContentNonOwned(&form, true);
    setResizable(false, false);
    setSize(480, 330);
    centreWithSize(480, 330);
    setVisible(true);
}

NewProjectDialog::~NewProjectDialog() = default;

void NewProjectDialog::browseForFolder()
{
    // The member keeps the chooser alive for the whole dialog, which outlives
    // the async dialog (destroying it would cancel the selection).
    folderChooser = std::make_unique<juce::FileChooser>(
        juce::translate("Choose Project Location"), form.locationDir, "");
    auto* raw = folderChooser.get();
    raw->launchAsync(juce::FileBrowserComponent::openMode
                         | juce::FileBrowserComponent::canSelectDirectories,
                     [this](const juce::FileChooser& fc)
    {
        const auto dir = fc.getResult();
        if (dir.isDirectory())
        {
            form.locationDir = dir;
            form.locationDisplay.setText(dir.getFullPathName(), juce::dontSendNotification);
            form.locationDisplay.setTooltip(dir.getFullPathName());
        }
    });
}

void NewProjectDialog::confirmOrCancel(bool create)
{
    if (!create)
    {
        closeButtonPressed();
        return;
    }

    auto name = form.nameEditor.getText().trim();
    if (name.isEmpty())
        name = juce::translate("Untitled Project");

    // Validate before creating anything: the target subfolder must not exist
    // yet, and the parent must be creatable.
    const auto target = form.locationDir.getChildFile(name);
    if (target.exists())
    {
        MessageDialog::showWarning(juce::translate("Create Project"),
                                   juce::translate("A file or folder named \"{1}\" already "
                                                   "exists at that location.")
                                       .replace("{1}", name));
        return;
    }
    if (!form.locationDir.isDirectory() && !form.locationDir.createDirectory().wasOk())
    {
        MessageDialog::showWarning(juce::translate("Create Project"),
                                   juce::translate("Cannot create the project folder:\n{1}")
                                       .replace("{1}", form.locationDir.getFullPathName()));
        return;
    }

    const double rate = form.sampleRateBox.getSelectedId();
    const int bits = form.bitDepthBox.getSelectedId();
    if (onConfirmCallback != nullptr)
        onConfirmCallback(name, form.locationDir, rate, bits,
                          form.copyAudioToggle.getToggleState());
}
