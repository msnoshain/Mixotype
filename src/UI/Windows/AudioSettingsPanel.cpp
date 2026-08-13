#include "AudioSettingsPanel.h"
#include "MessageDialog.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"

namespace
{
    // Channel rows are 24px tick toggles (the "CheckBox" style of
    // UiDesign.md §5.2b, same as the new-project dialog's copy policy).
    constexpr int toggleRowHeight = 24;
    // Channel display as stereo pairs (config: showChannelsAsStereoPairs).
    constexpr bool useStereoPairs = true;
    // The channel range of the old AudioDeviceSelectorComponent config
    // (min 0 / max 256 channels; the min/max argument of flipChannelBit is
    // in pair units when useStereoPairs).
    constexpr int channelRange = 256;
    // "-1" sentinel item for "no device" in the device combos.
    constexpr int noDeviceId = -1;

    // Flips one channel bit while keeping the active count within
    // [minNumber, maxNumber] (ported from JUCE's AudioDeviceSettingsPanel).
    void flipChannelBit(juce::BigInteger& chans, int index, int minNumber, int maxNumber)
    {
        const auto numActive = chans.countNumberOfSetBits();
        if (chans[index])
        {
            if (numActive > minNumber)
                chans.setBit(index, false);
        }
        else
        {
            if (numActive >= maxNumber)
            {
                const auto firstActiveChan = chans.findNextSetBit(0);
                chans.clearBit(index > firstActiveChan ? firstActiveChan : chans.getHighestBit());
            }
            chans.setBit(index, true);
        }
    }

    // "Left/Right" → "Left + Right"; the split lands on a whitespace
    // boundary so "input 11 + 12" does not become "input 11 + 2".
    juce::String nameForChannelPair(const juce::String& name1, const juce::String& name2)
    {
        juce::String commonBit;
        for (int j = 0; j < name1.length(); ++j)
            if (name1.substring(0, j).equalsIgnoreCase(name2.substring(0, j)))
                commonBit = name1.substring(0, j);
        while (commonBit.isNotEmpty() && !juce::CharacterFunctions::isWhitespace(commonBit.getLastCharacter()))
            commonBit = commonBit.dropLastCharacters(1);
        return name1.trim() + " + " + name2.substring(commonBit.length()).trim();
    }

    juce::String bufferSizeText(int samples, double currentRate)
    {
        return juce::String(samples) + " samples (" + juce::String(samples * 1000.0 / currentRate, 1) + " ms)";
    }

    // A form-row label per UiDesign.md §8.8 (monospace 15px secondary,
    // left-aligned); the caller adds it to the form.
    std::unique_ptr<juce::Label> makeFormLabel(const juce::String& text)
    {
        auto label = std::make_unique<juce::Label>("", text);
        UiHelpers::styleFormLabel(*label);
        return label;
    }
}

//==============================================================================
// Input level meter

AudioSettingsPanel::InputLevelMeter::InputLevelMeter(juce::AudioDeviceManager& dm)
    : deviceManager(dm)
{
    startTimerHz(20);
    inputLevelGetter = deviceManager.getInputLevelGetter();
}

void AudioSettingsPanel::InputLevelMeter::timerCallback()
{
    if (isShowing())
    {
        const auto newLevel = (float) inputLevelGetter->getCurrentLevel();
        if (std::abs(newLevel - level) > 0.005f)
        {
            level = newLevel;
            repaint();
        }
    }
    else
    {
        level = 0.0f;
    }
}

void AudioSettingsPanel::InputLevelMeter::paint(juce::Graphics& g)
{
    getLookAndFeel().drawLevelMeter(g, getWidth(), getHeight(), level);
}

//==============================================================================
// Form layout

void AudioSettingsPanel::Form::resized()
{
    const auto area = getLocalBounds().reduced(MixotypeLookAndFeel::space5,
                                               MixotypeLookAndFeel::space5);
    int y = area.getY();

    // A tick list (channels / MIDI): label centred against the block of
    // toggle rows, toggles stacked at 24px in the control column.
    const auto layoutToggleList = [&](juce::Label& label,
                                      std::vector<std::unique_ptr<juce::ToggleButton>>& toggles)
    {
        if (toggles.empty())
        {
            label.setVisible(false);
            return;
        }
        label.setVisible(true);
        const auto listHeight = (int) toggles.size() * toggleRowHeight;
        label.setBounds(area.getX(), y + jmax(0, (listHeight - UiHelpers::formRowHeight) / 2),
                        UiHelpers::formLabelWidth, UiHelpers::formRowHeight);
        int ty = y;
        for (auto& toggle : toggles)
        {
            toggle->setBounds(area.getX() + UiHelpers::formLabelWidth + MixotypeLookAndFeel::space2,
                              ty, area.getWidth() - UiHelpers::formLabelWidth - MixotypeLookAndFeel::space2,
                              toggleRowHeight);
            ty += toggleRowHeight;
        }
        y += listHeight + MixotypeLookAndFeel::space2;
    };

    if (deviceTypeBox != nullptr)
        y = UiHelpers::layoutFormRow(area, y, *deviceTypeLabel, *deviceTypeBox);

    // Output row: combo + "Test" button sharing the control column.
    if (outputBox != nullptr)
    {
        outputLabel->setBounds(area.getX(), y, UiHelpers::formLabelWidth, UiHelpers::formRowHeight);
        constexpr int testButtonWidth = 64;
        const auto controlWidth = area.getWidth() - UiHelpers::formLabelWidth - MixotypeLookAndFeel::space2;
        outputBox->setBounds(area.getX() + UiHelpers::formLabelWidth + MixotypeLookAndFeel::space2,
                             y + 2, controlWidth - testButtonWidth - MixotypeLookAndFeel::space2,
                             UiHelpers::formRowHeight - 4);
        testButton->setBounds(area.getRight() - testButtonWidth, y + 2, testButtonWidth,
                              UiHelpers::formRowHeight - 4);
        y += UiHelpers::formRowHeight + MixotypeLookAndFeel::space2;
    }

    // Input row: combo + live input meter sharing the control column.
    if (inputBox != nullptr)
    {
        inputLabel->setBounds(area.getX(), y, UiHelpers::formLabelWidth, UiHelpers::formRowHeight);
        constexpr int meterWidth = 44;
        const auto controlWidth = area.getWidth() - UiHelpers::formLabelWidth - MixotypeLookAndFeel::space2;
        inputBox->setBounds(area.getX() + UiHelpers::formLabelWidth + MixotypeLookAndFeel::space2,
                            y + 2, controlWidth - meterWidth - MixotypeLookAndFeel::space2,
                            UiHelpers::formRowHeight - 4);
        inputLevelMeter->setBounds(area.getRight() - meterWidth, y + 2, meterWidth,
                                   UiHelpers::formRowHeight - 4);
        y += UiHelpers::formRowHeight + MixotypeLookAndFeel::space2;
    }

    if (outputChanLabel != nullptr)
        layoutToggleList(*outputChanLabel, outputChanToggles);
    if (inputChanLabel != nullptr)
        layoutToggleList(*inputChanLabel, inputChanToggles);

    // Advanced section: the toggle button is always shown; the sample rate /
    // buffer rows and the device buttons appear only while it is open.
    if (advancedButton != nullptr)
    {
        advancedButton->setBounds(area.getX() + UiHelpers::formLabelWidth + MixotypeLookAndFeel::space2,
                                  y, area.getWidth() - UiHelpers::formLabelWidth - MixotypeLookAndFeel::space2,
                                  UiHelpers::formRowHeight);
        y += UiHelpers::formRowHeight + MixotypeLookAndFeel::space2;

        if (sampleRateLabel != nullptr)
            sampleRateLabel->setVisible(advancedOpen);
        if (sampleRateBox != nullptr)
            sampleRateBox->setVisible(advancedOpen);
        if (bufferSizeLabel != nullptr)
            bufferSizeLabel->setVisible(advancedOpen);
        if (bufferSizeBox != nullptr)
            bufferSizeBox->setVisible(advancedOpen);
        if (controlPanelButton != nullptr)
            controlPanelButton->setVisible(advancedOpen);
        if (resetDeviceButton != nullptr)
            resetDeviceButton->setVisible(advancedOpen);

        if (advancedOpen)
        {
            if (sampleRateBox != nullptr)
                y = UiHelpers::layoutFormRow(area, y, *sampleRateLabel, *sampleRateBox);
            if (bufferSizeBox != nullptr)
                y = UiHelpers::layoutFormRow(area, y, *bufferSizeLabel, *bufferSizeBox);

            if (controlPanelButton != nullptr || resetDeviceButton != nullptr)
            {
                constexpr int deviceButtonWidth = 140;
                auto bx = area.getX() + UiHelpers::formLabelWidth + MixotypeLookAndFeel::space2;
                if (controlPanelButton != nullptr)
                {
                    controlPanelButton->setBounds(bx, y + 2, deviceButtonWidth, UiHelpers::formRowHeight - 4);
                    bx += deviceButtonWidth + MixotypeLookAndFeel::space2;
                }
                if (resetDeviceButton != nullptr)
                    resetDeviceButton->setBounds(bx, y + 2, deviceButtonWidth, UiHelpers::formRowHeight - 4);
                y += UiHelpers::formRowHeight + MixotypeLookAndFeel::space2;
            }
        }
    }

    if (midiLabel != nullptr)
        layoutToggleList(*midiLabel, midiToggles);

    // Grow/shrink the content height so the viewport scrolls correctly.
    const auto contentHeight = y + MixotypeLookAndFeel::space5;
    if (getHeight() != contentHeight)
        setSize(getWidth(), contentHeight);
}

//==============================================================================
// Panel

AudioSettingsPanel::AudioSettingsPanel(juce::AudioDeviceManager& dm)
    : deviceManager(dm)
{
    form = std::make_unique<Form>();
    viewport = std::make_unique<juce::Viewport>();
    viewport->setViewedComponent(form.get(), false);
    viewport->setScrollBarsShown(true, false);
    addAndMakeVisible(viewport.get());

    // Status bar (prototype .status-bar): monospace bold numeric readout,
    // 16px per the form-page standard (§8.8)
    latencyLabel.setJustificationType(juce::Justification::centredLeft);
    latencyLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontMd, juce::Font::bold));
    latencyLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textColour);
    addAndMakeVisible(latencyLabel);

    updateLatencyLabel();
    deviceManager.addChangeListener(this);
    updateAllControls();
}

AudioSettingsPanel::~AudioSettingsPanel()
{
    deviceManager.removeChangeListener(this);
}

void AudioSettingsPanel::paint(juce::Graphics& g)
{
    g.fillAll(MixotypeLookAndFeel::elevatedColour);
    // Status bar backdrop (prototype .status-bar: surface background, 3px rounded corners)
    g.setColour(MixotypeLookAndFeel::surfaceColour);
    g.fillRoundedRectangle(latencyLabel.getBounds().expanded(MixotypeLookAndFeel::space2,
                                                             MixotypeLookAndFeel::space1).toFloat(),
                           MixotypeLookAndFeel::radiusMd);
}

void AudioSettingsPanel::resized()
{
    // Panel padding 20px (spec §4.2 --space-5); status bar 32px
    auto area = getLocalBounds().reduced(MixotypeLookAndFeel::space5);
    latencyLabel.setBounds(area.removeFromTop(32).reduced(MixotypeLookAndFeel::space2, 0));
    area.removeFromTop(MixotypeLookAndFeel::space4);
    viewport->setBounds(area);
    form->setSize(area.getWidth(), form->getHeight());
    form->resized(); // rows may have changed without a size change — refresh the content height
}

void AudioSettingsPanel::changeListenerCallback(juce::ChangeBroadcaster*)
{
    updateLatencyLabel();
    updateAllControls();
    repaint();
}

//==============================================================================
// Device logic (ported from JUCE's AudioDeviceSelectorComponent / its
// per-type settings panel — behaviour unchanged, layout restyled).

void AudioSettingsPanel::updateAllControls()
{
    const auto typeName = deviceManager.getCurrentAudioDeviceType();
    if (typeName != currentDeviceType)
    {
        currentDeviceType = typeName;
        clearPerTypeRows();
        if (auto* type = getCurrentType())
            type->scanForDevices();
    }

    updateDeviceTypeComboBox();
    updatePerTypeRows();
    updateMidiToggles();
    resized();
}

void AudioSettingsPanel::refreshTexts()
{
    // Re-apply the existing rows' texts in place (rows are created once and
    // kept; the device-dependent ones are rebuilt when the device changes,
    // so only the rows that exist right now need re-labelling).
    const bool separateIO = [this]
    {
        if (auto* type = getCurrentType())
            return type->hasSeparateInputsAndOutputs();
        return false;
    }();

    auto reapply = [&form = this->form](const std::unique_ptr<juce::Label>& label,
                                        const juce::String& text)
    {
        if (label != nullptr)
            label->setText(text, juce::dontSendNotification);
    };

    reapply(form->deviceTypeLabel, juce::translate("Device Type"));
    reapply(form->outputLabel, juce::translate(separateIO ? "Output" : "Device"));
    reapply(form->inputLabel, juce::translate("Input"));
    reapply(form->outputChanLabel, juce::translate("Out Channels"));
    reapply(form->inputChanLabel, juce::translate("In Channels"));
    reapply(form->sampleRateLabel, juce::translate("Sample Rate"));
    reapply(form->bufferSizeLabel, juce::translate("Buffer Size"));
    reapply(form->midiLabel, juce::translate("MIDI Inputs"));

    if (form->testButton != nullptr)
    {
        form->testButton->setButtonText(juce::translate("Test"));
        form->testButton->setTooltip(juce::translate("Plays a test tone"));
    }
    if (form->advancedButton != nullptr)
        form->advancedButton->setButtonText(form->advancedOpen
                                                ? juce::translate("Hide advanced settings...")
                                                : juce::translate("Show advanced settings..."));
    if (form->controlPanelButton != nullptr)
    {
        form->controlPanelButton->setButtonText(juce::translate("Control Panel"));
        form->controlPanelButton->setTooltip(
            juce::translate("Opens the device's own control panel"));
    }
    if (form->resetDeviceButton != nullptr)
    {
        form->resetDeviceButton->setButtonText(juce::translate("Reset Device"));
        form->resetDeviceButton->setTooltip(juce::translate(
            "Resets the audio interface - sometimes needed after changing a device's "
            "properties in its custom control panel"));
    }

    // The device-name combos keep their device names (external content) and
    // selection; only the "<< none >>" placeholder item is translated, in
    // place (changeItemText keeps the selection).
    if (form->outputBox != nullptr)
        form->outputBox->changeItemText(noDeviceId, juce::translate("<< none >>"));
    if (form->inputBox != nullptr)
        form->inputBox->changeItemText(noDeviceId, juce::translate("<< none >>"));

    updateLatencyLabel();
}

void AudioSettingsPanel::clearPerTypeRows()
{
    form->outputLabel.reset();
    form->outputBox.reset();
    form->testButton.reset();
    form->inputLabel.reset();
    form->inputBox.reset();
    form->inputLevelMeter.reset();
    form->outputChanLabel.reset();
    form->outputChanToggles.clear();
    form->inputChanLabel.reset();
    form->inputChanToggles.clear();
    form->advancedButton.reset();
    form->sampleRateLabel.reset();
    form->sampleRateBox.reset();
    form->bufferSizeLabel.reset();
    form->bufferSizeBox.reset();
    form->controlPanelButton.reset();
    form->resetDeviceButton.reset();
    form->advancedOpen = false;
}

juce::AudioIODeviceType* AudioSettingsPanel::getCurrentType() const
{
    const auto& types = deviceManager.getAvailableDeviceTypes();
    const auto typeName = deviceManager.getCurrentAudioDeviceType();
    for (auto* type : types)
        if (type->getTypeName() == typeName)
            return type;
    return types.isEmpty() ? nullptr : types.getFirst();
}

void AudioSettingsPanel::updateDeviceTypeComboBox()
{
    const auto& types = deviceManager.getAvailableDeviceTypes();
    if (types.size() <= 1)
    {
        form->deviceTypeLabel.reset();
        form->deviceTypeBox.reset();
        return;
    }

    if (form->deviceTypeBox == nullptr)
    {
        form->deviceTypeLabel = makeFormLabel(juce::translate("Device Type"));
        form->addAndMakeVisible(form->deviceTypeLabel.get());
        form->deviceTypeBox = std::make_unique<juce::ComboBox>();
        form->deviceTypeBox->onChange = [this] { changeDeviceType(); };
        form->addAndMakeVisible(form->deviceTypeBox.get());
    }
    form->deviceTypeBox->clear(juce::dontSendNotification);
    const auto typeName = deviceManager.getCurrentAudioDeviceType();
    for (int i = 0; i < types.size(); ++i)
    {
        form->deviceTypeBox->addItem(types.getUnchecked(i)->getTypeName(), i + 1);
        if (types.getUnchecked(i)->getTypeName() == typeName)
            form->deviceTypeBox->setSelectedId(i + 1, juce::dontSendNotification);
    }
}

void AudioSettingsPanel::updatePerTypeRows()
{
    auto* type = getCurrentType();
    if (type == nullptr)
        return;
    const bool separateIO = type->hasSeparateInputsAndOutputs();

    // --- Output device row (with the Test tone button on the right) ---
    if (form->outputBox == nullptr)
    {
        form->outputLabel = makeFormLabel(juce::translate(separateIO ? "Output" : "Device"));
        form->addAndMakeVisible(form->outputLabel.get());
        form->outputBox = std::make_unique<juce::ComboBox>();
        form->outputBox->onChange = [this] { updateConfig(true, false, false, false); };
        form->addAndMakeVisible(form->outputBox.get());
        form->testButton = std::make_unique<juce::TextButton>(juce::translate("Test"));
        form->testButton->setTooltip(juce::translate("Plays a test tone"));
        form->testButton->onClick = [this] { playTestTone(); };
        form->addAndMakeVisible(form->testButton.get());
    }
    addDeviceNames(*form->outputBox, false);
    updateSelectedDevice(*form->outputBox, false);
    if (form->testButton != nullptr)
        form->testButton->setEnabled(findSelectedDeviceIndex(false) >= 0);

    // --- Input device row (with the live input meter) ---
    if (separateIO)
    {
        if (form->inputBox == nullptr)
        {
            form->inputLabel = makeFormLabel(juce::translate("Input"));
            form->addAndMakeVisible(form->inputLabel.get());
            form->inputBox = std::make_unique<juce::ComboBox>();
            form->inputBox->onChange = [this] { updateConfig(false, true, false, false); };
            form->addAndMakeVisible(form->inputBox.get());
            form->inputLevelMeter = std::make_unique<InputLevelMeter>(deviceManager);
            form->addAndMakeVisible(form->inputLevelMeter.get());
        }
        addDeviceNames(*form->inputBox, true);
        updateSelectedDevice(*form->inputBox, true);
    }
    else
    {
        form->inputLabel.reset();
        form->inputBox.reset();
        form->inputLevelMeter.reset();
    }

    // --- Channel lists, sample rate and buffer size (need a device) ---
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        const auto outputNames = device->getOutputChannelNames();
        if (!outputNames.isEmpty())
        {
            if (form->outputChanLabel == nullptr)
            {
                form->outputChanLabel = makeFormLabel(juce::translate("Out Channels")); // fits the 110px label column
                form->addAndMakeVisible(form->outputChanLabel.get());
            }
            updateChannelToggles(form->outputChanToggles, outputNames, false);
        }
        else
        {
            form->outputChanLabel.reset();
            form->outputChanToggles.clear();
        }

        const auto inputNames = device->getInputChannelNames();
        if (separateIO && !inputNames.isEmpty())
        {
            if (form->inputChanLabel == nullptr)
            {
                form->inputChanLabel = makeFormLabel(juce::translate("In Channels")); // fits the 110px label column
                form->addAndMakeVisible(form->inputChanLabel.get());
            }
            updateChannelToggles(form->inputChanToggles, inputNames, true);
        }
        else
        {
            form->inputChanLabel.reset();
            form->inputChanToggles.clear();
        }

        if (form->sampleRateBox == nullptr)
        {
            form->sampleRateLabel = makeFormLabel(juce::translate("Sample Rate"));
            form->addAndMakeVisible(form->sampleRateLabel.get());
            form->sampleRateBox = std::make_unique<juce::ComboBox>();
            form->addAndMakeVisible(form->sampleRateBox.get());
            form->bufferSizeLabel = makeFormLabel(juce::translate("Buffer Size"));
            form->addAndMakeVisible(form->bufferSizeLabel.get());
            form->bufferSizeBox = std::make_unique<juce::ComboBox>();
            form->addAndMakeVisible(form->bufferSizeBox.get());
        }
        updateSampleRateComboBox();
        updateBufferSizeComboBox();
    }
    else
    {
        // No current device: nothing left to configure.
        form->outputChanLabel.reset();
        form->outputChanToggles.clear();
        form->inputChanLabel.reset();
        form->inputChanToggles.clear();
        form->sampleRateLabel.reset();
        form->sampleRateBox.reset();
        form->bufferSizeLabel.reset();
        form->bufferSizeBox.reset();
    }

    // --- Advanced settings toggle ---
    if (form->advancedButton == nullptr)
    {
        form->advancedButton = std::make_unique<juce::TextButton>(
            juce::translate("Show advanced settings..."));
        form->advancedButton->setClickingTogglesState(true);
        form->advancedButton->onClick = [this] { toggleAdvanced(); };
        form->addAndMakeVisible(form->advancedButton.get());
    }
    updateControlPanelButton();
}

void AudioSettingsPanel::updateMidiToggles()
{
    const auto devices = juce::MidiInput::getAvailableDevices();

    if (form->midiLabel == nullptr)
    {
        form->midiLabel = makeFormLabel("MIDI Inputs"); // fits the 110px label column
        form->addAndMakeVisible(form->midiLabel.get());
    }

    while ((int) form->midiToggles.size() < devices.size())
    {
        auto toggle = std::make_unique<juce::ToggleButton>();
        toggle->setName("CheckBox"); // checkbox style (UiDesign.md §5.2b)
        toggle->onClick = [this, index = (int) form->midiToggles.size()]
        {
            const auto current = juce::MidiInput::getAvailableDevices();
            if (juce::isPositiveAndBelow(index, current.size()))
            {
                const auto& id = current[index].identifier;
                deviceManager.setMidiInputDeviceEnabled(id, !deviceManager.isMidiInputDeviceEnabled(id));
            }
        };
        form->midiToggles.push_back(std::move(toggle));
        form->addAndMakeVisible(form->midiToggles.back().get());
    }
    while ((int) form->midiToggles.size() > devices.size())
        form->midiToggles.pop_back();

    for (int i = 0; i < devices.size(); ++i)
    {
        auto* toggle = form->midiToggles[i].get();
        toggle->setButtonText(devices[i].name);
        toggle->setToggleState(deviceManager.isMidiInputDeviceEnabled(devices[i].identifier),
                               juce::dontSendNotification);
    }
}

void AudioSettingsPanel::updateChannelToggles(std::vector<std::unique_ptr<juce::ToggleButton>>& toggles,
                                              const juce::StringArray& channelNames, bool isInput)
{
    // Present the channels as stereo pairs ("Left + Right") when enabled.
    juce::StringArray items;
    if (useStereoPairs)
    {
        for (int i = 0; i < channelNames.size(); i += 2)
            items.add(i + 1 >= channelNames.size() ? channelNames[i].trim()
                                                   : nameForChannelPair(channelNames[i], channelNames[i + 1]));
    }
    else
    {
        items = channelNames;
    }

    while ((int) toggles.size() < items.size())
    {
        auto toggle = std::make_unique<juce::ToggleButton>();
        toggle->setName("CheckBox");
        toggle->onClick = [this, isInput, index = (int) toggles.size()]
        { flipChannel(isInput, index); };
        toggles.push_back(std::move(toggle));
        form->addAndMakeVisible(toggles.back().get());
    }
    while ((int) toggles.size() > items.size())
        toggles.pop_back();

    // The toggles are a projection of the device config (Agents.md §2.4).
    const auto config = deviceManager.getAudioDeviceSetup();
    const auto& bits = isInput ? config.inputChannels : config.outputChannels;
    for (int i = 0; i < items.size(); ++i)
    {
        auto* toggle = toggles[i].get();
        toggle->setButtonText(items[i]);
        toggle->setToggleState(useStereoPairs ? (bits[i * 2] || bits[i * 2 + 1]) : bits[i],
                               juce::dontSendNotification);
    }
}

void AudioSettingsPanel::updateSampleRateComboBox()
{
    auto* device = deviceManager.getCurrentAudioDevice();
    if (device == nullptr)
        return;

    form->sampleRateBox->clear();
    form->sampleRateBox->onChange = nullptr;
    for (auto rate : device->getAvailableSampleRates())
    {
        const auto intRate = juce::roundToInt(rate);
        form->sampleRateBox->addItem(juce::String(intRate) + " Hz", intRate);
    }
    form->sampleRateBox->setText(juce::String(juce::roundToInt(device->getCurrentSampleRate())) + " Hz",
                                 juce::dontSendNotification);
    form->sampleRateBox->onChange = [this] { updateConfig(false, false, true, false); };
}

void AudioSettingsPanel::updateBufferSizeComboBox()
{
    auto* device = deviceManager.getCurrentAudioDevice();
    if (device == nullptr)
        return;

    form->bufferSizeBox->clear();
    form->bufferSizeBox->onChange = nullptr;

    auto currentRate = device->getCurrentSampleRate();
    if (juce::exactlyEqual(currentRate, 0.0))
        currentRate = 48000.0;

    for (auto bs : device->getAvailableBufferSizes())
        form->bufferSizeBox->addItem(bufferSizeText(bs, currentRate), bs);

    form->bufferSizeBox->setText(bufferSizeText(device->getCurrentBufferSizeSamples(), currentRate),
                                 juce::dontSendNotification);
    form->bufferSizeBox->onChange = [this] { updateConfig(false, false, false, true); };
}

void AudioSettingsPanel::updateControlPanelButton()
{
    auto* device = deviceManager.getCurrentAudioDevice();
    if (device != nullptr && device->hasControlPanel())
    {
        if (form->controlPanelButton == nullptr)
        {
            form->controlPanelButton = std::make_unique<juce::TextButton>(
                juce::translate("Control Panel"),
                juce::translate("Opens the device's own control panel"));
            form->controlPanelButton->onClick = [this] { showDeviceControlPanel(); };
            form->addAndMakeVisible(form->controlPanelButton.get());
        }
        if (form->resetDeviceButton == nullptr)
        {
            form->resetDeviceButton = std::make_unique<juce::TextButton>(
                juce::translate("Reset Device"),
                juce::translate("Resets the audio interface - sometimes needed after changing "
                                "a device's properties in its custom control panel"));
            form->resetDeviceButton->onClick = [this] { resetDevice(); };
            form->addAndMakeVisible(form->resetDeviceButton.get());
        }
    }
    else
    {
        form->controlPanelButton.reset();
        form->resetDeviceButton.reset();
    }
}

void AudioSettingsPanel::addDeviceNames(juce::ComboBox& box, bool isInput)
{
    auto* type = getCurrentType();
    if (type == nullptr)
        return;

    const auto names = type->getDeviceNames(isInput);
    box.clear(juce::dontSendNotification);
    for (int i = 0; i < names.size(); ++i)
        box.addItem(names[i], i + 1);
    box.addItem(juce::translate("<< none >>"), noDeviceId);
    box.setSelectedId(noDeviceId, juce::dontSendNotification);
}

void AudioSettingsPanel::updateSelectedDevice(juce::ComboBox& box, bool isInput)
{
    const auto index = findSelectedDeviceIndex(isInput);
    box.setSelectedId(index < 0 ? noDeviceId : index + 1, juce::dontSendNotification);
}

int AudioSettingsPanel::findSelectedDeviceIndex(bool isInput) const
{
    auto* type = getCurrentType();
    if (type == nullptr)
        return -1;
    const auto setup = deviceManager.getAudioDeviceSetup();
    const auto& deviceName = isInput ? setup.inputDeviceName : setup.outputDeviceName;
    return type->getDeviceNames(isInput).indexOf(deviceName);
}

void AudioSettingsPanel::updateConfig(bool updateOutput, bool updateInput,
                                      bool updateSampleRate, bool updateBufferSize)
{
    auto config = deviceManager.getAudioDeviceSetup();
    juce::String error;

    if (updateOutput || updateInput)
    {
        if (form->outputBox != nullptr)
            config.outputDeviceName = form->outputBox->getSelectedId() < 0 ? juce::String()
                                                                          : form->outputBox->getText();
        if (form->inputBox != nullptr)
            config.inputDeviceName = form->inputBox->getSelectedId() < 0 ? juce::String()
                                                                        : form->inputBox->getText();

        if (auto* type = getCurrentType())
            if (!type->hasSeparateInputsAndOutputs())
                config.inputDeviceName = config.outputDeviceName;

        if (updateInput)
            config.useDefaultInputChannels = true;
        else
            config.useDefaultOutputChannels = true;

        error = deviceManager.setAudioDeviceSetup(config, true);

        updateSelectedDevice(*form->outputBox, false);
        if (form->inputBox != nullptr)
            updateSelectedDevice(*form->inputBox, true);
        updateControlPanelButton();
        resized();
    }
    else if (updateSampleRate)
    {
        if (form->sampleRateBox->getSelectedId() > 0)
        {
            config.sampleRate = form->sampleRateBox->getSelectedId();
            error = deviceManager.setAudioDeviceSetup(config, true);
        }
    }
    else if (updateBufferSize)
    {
        if (form->bufferSizeBox->getSelectedId() > 0)
        {
            config.bufferSize = form->bufferSizeBox->getSelectedId();
            error = deviceManager.setAudioDeviceSetup(config, true);
        }
    }

    if (error.isNotEmpty())
        MessageDialog::showWarning(juce::translate("Audio Device"), error);
}

void AudioSettingsPanel::flipChannel(bool isInput, int row)
{
    auto config = deviceManager.getAudioDeviceSetup();
    auto& chans = isInput ? config.inputChannels : config.outputChannels;

    if (useStereoPairs)
    {
        // Operate on a half-size pair bitset, then mirror it back.
        juce::BigInteger pairs;
        for (int i = 0; i < channelRange; i += 2)
            pairs.setBit(i / 2, chans[i] || chans[i + 1]);
        flipChannelBit(pairs, row, 0, channelRange / 2);
        for (int i = 0; i < channelRange; ++i)
            chans.setBit(i, pairs[i / 2]);
    }
    else
    {
        flipChannelBit(chans, row, 0, channelRange);
    }

    if (isInput)
        config.useDefaultInputChannels = false;
    else
        config.useDefaultOutputChannels = false;

    deviceManager.setAudioDeviceSetup(config, true);
}

void AudioSettingsPanel::changeDeviceType()
{
    const auto& types = deviceManager.getAvailableDeviceTypes();
    const int index = form->deviceTypeBox->getSelectedId() - 1;
    if (juce::isPositiveAndBelow(index, types.size()))
    {
        deviceManager.setCurrentAudioDeviceType(types.getUnchecked(index)->getTypeName(), true);
        updateAllControls(); // in case the type did not actually change
    }
}

void AudioSettingsPanel::toggleAdvanced()
{
    form->advancedOpen = form->advancedButton->getToggleState();
    form->advancedButton->setButtonText(form->advancedOpen
                                            ? juce::translate("Hide advanced settings...")
                                            : juce::translate("Show advanced settings..."));
    resized();
}

void AudioSettingsPanel::playTestTone()
{
    deviceManager.playTestSound();
}

void AudioSettingsPanel::showDeviceControlPanel()
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        juce::Component modalWindow;
        modalWindow.setOpaque(true);
        modalWindow.addToDesktop(0);
        modalWindow.enterModalState();

        if (device->showControlPanel())
        {
            deviceManager.closeAudioDevice();
            deviceManager.restartLastAudioDevice();
            getTopLevelComponent()->toFront(true);
        }
    }
}

void AudioSettingsPanel::resetDevice()
{
    deviceManager.closeAudioDevice();
    deviceManager.restartLastAudioDevice();
}

void AudioSettingsPanel::updateLatencyLabel()
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        const auto sampleRate = device->getCurrentSampleRate();
        const auto outMs = (sampleRate > 0) ? device->getOutputLatencyInSamples() * 1000.0 / sampleRate : 0.0;
        const auto inMs = (sampleRate > 0) ? device->getInputLatencyInSamples() * 1000.0 / sampleRate : 0.0;
        // Compact readout: the full wording would not fit one line at 17px
        // (the buffer/rate values are also visible in the form itself).
        // {1}..{4} placeholders + replace (I18n.md §2.2): String::formatted
        // mangles non-ASCII format strings (JUCE 9 converts the format via
        // raw bytes), so translated text must not go through it.
        latencyLabel.setText(
            juce::translate("Sample rate: {1} Hz   Buffer: {2}   Out: {3} ms   In: {4} ms")
                .replace("{1}", juce::String((int) sampleRate))
                .replace("{2}", juce::String(device->getCurrentBufferSizeSamples()))
                .replace("{3}", juce::String(outMs, 1))
                .replace("{4}", juce::String(inMs, 1)),
            juce::dontSendNotification);
    }
    else
    {
        latencyLabel.setText(juce::translate("No audio device active"),
                             juce::dontSendNotification);
    }
}
