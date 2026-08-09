#include "NewProjectDialog.h"
#include "MessageDialog.h"
#include "../MixotypeLookAndFeel.h"

namespace
{
    // A form row: label on the left, control on the right (see Form::resized).
    constexpr int rowHeight = 28;
    constexpr int labelWidth = 110;
}

//==============================================================================
// Form content (the DocumentWindow's content component: sits below the title
// bar, owns the widgets and their layout).

NewProjectDialog::Form::Form(NewProjectDialog& ownerRef)
    : owner(ownerRef)
{
    // --- Name row ---
    nameLabel.setText("Project Name", juce::dontSendNotification);
    nameLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    nameLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    nameLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(nameLabel);

    nameEditor.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    nameEditor.setText("Untitled Project");
    nameEditor.setSelectAllWhenFocused(true);
    addAndMakeVisible(nameEditor);

    // --- Location row ---
    locationLabel.setText("Location", juce::dontSendNotification);
    locationLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    locationLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    locationLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(locationLabel);

    locationDir = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    locationDisplay.setText(locationDir.getFullPathName(), juce::dontSendNotification);
    locationDisplay.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    locationDisplay.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textColour);
    locationDisplay.setColour(juce::Label::backgroundColourId, MixotypeLookAndFeel::surfaceColour);
    locationDisplay.setJustificationType(juce::Justification::centredLeft);
    locationDisplay.setTooltip(locationDir.getFullPathName());
    addAndMakeVisible(locationDisplay);

    browseButton.setButtonText("Browse...");
    browseButton.onClick = [this] { owner.browseForFolder(); };
    addAndMakeVisible(browseButton);

    // --- Sample rate row ---
    sampleRateLabel.setText("Sample Rate", juce::dontSendNotification);
    sampleRateLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    sampleRateLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    sampleRateLabel.setJustificationType(juce::Justification::centredLeft);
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
    bitDepthLabel.setText("Bit Depth", juce::dontSendNotification);
    bitDepthLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    bitDepthLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    bitDepthLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(bitDepthLabel);

    bitDepthBox.addItem("16-bit", 16);
    bitDepthBox.addItem("24-bit", 24);
    bitDepthBox.addItem("32-bit float", 32);
    bitDepthBox.setSelectedId(24);
    addAndMakeVisible(bitDepthBox);

    // --- Copy-audio policy (default on: project stays self-contained) ---
    // Named "CheckBox" to opt into the checkbox style (UiDesign.md §5.2b).
    copyAudioToggle.setName("CheckBox");
    copyAudioToggle.setButtonText("Copy imported audio into the project folder");
    copyAudioToggle.setToggleState(true, juce::dontSendNotification);
    copyAudioToggle.setTooltip("When enabled, importing a file copies the ORIGINAL audio "
                               "into the project's Audio/ folder (the resampled audio is "
                               "never written - only a Cache/ speed-up may be generated).");
    addAndMakeVisible(copyAudioToggle);

    // --- Buttons ---
    cancelButton.setButtonText("Cancel");
    cancelButton.onClick = [this] { owner.confirmOrCancel(false); };
    addAndMakeVisible(cancelButton);

    createButton.setButtonText("Create Project");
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
    const auto row = [&](juce::Component& label, juce::Component& control)
    {
        label.setBounds(area.getX(), y, labelWidth, rowHeight);
        control.setBounds(area.getX() + labelWidth + MixotypeLookAndFeel::space2,
                          y + 2, area.getWidth() - labelWidth - MixotypeLookAndFeel::space2,
                          rowHeight - 4);
        y += rowHeight + MixotypeLookAndFeel::space2;
    };

    row(nameLabel, nameEditor);

    // Location: path display + browse button share the control column.
    locationLabel.setBounds(area.getX(), y, labelWidth, rowHeight);
    locationDisplay.setBounds(area.getX() + labelWidth + MixotypeLookAndFeel::space2,
                              y + 2, area.getWidth() - labelWidth - MixotypeLookAndFeel::space2 - 92,
                              rowHeight - 4);
    browseButton.setBounds(area.getRight() - 84, y, 84, rowHeight - 4);
    y += rowHeight + MixotypeLookAndFeel::space2;

    row(sampleRateLabel, sampleRateBox);
    row(bitDepthLabel, bitDepthBox);

    // Copy-audio toggle spans the control column (13px text like M/S buttons).
    copyAudioToggle.setBounds(area.getX() + labelWidth + MixotypeLookAndFeel::space2,
                              y, area.getWidth() - labelWidth - MixotypeLookAndFeel::space2,
                              rowHeight);
    y += rowHeight + MixotypeLookAndFeel::space2;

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
    : ChromeWindow("New Project", false),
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
        "Choose Project Location", form.locationDir, "");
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
        name = "Untitled Project";

    // Validate before creating anything: the target subfolder must not exist
    // yet, and the parent must be creatable.
    const auto target = form.locationDir.getChildFile(name);
    if (target.exists())
    {
        MessageDialog::showWarning("Create Project",
                                   "A file or folder named \"" + name
                                       + "\" already exists at that location.");
        return;
    }
    if (!form.locationDir.isDirectory() && !form.locationDir.createDirectory().wasOk())
    {
        MessageDialog::showWarning("Create Project",
                                   "Cannot create the project folder:\n"
                                       + form.locationDir.getFullPathName());
        return;
    }

    const double rate = form.sampleRateBox.getSelectedId();
    const int bits = form.bitDepthBox.getSelectedId();
    if (onConfirmCallback != nullptr)
        onConfirmCallback(name, form.locationDir, rate, bits,
                          form.copyAudioToggle.getToggleState());
}
