#include "PreferencesWindow.h"
#include "MessageDialog.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"
#include "../../Utils/AppSettings.h"
#include "../../Utils/I18n.h"

//==============================================================================
// Tab list (left column)

PreferencesWindow::TabList::TabList()
{
    // Rows are hit-tested in mouseDown — the component itself needs no focus.
    setWantsKeyboardFocus(false);
}

juce::Rectangle<int> PreferencesWindow::TabList::tabRect(int index) const
{
    return { 0, index * tabHeight, getWidth(), tabHeight };
}

int PreferencesWindow::TabList::tabAt(juce::Point<int> position) const
{
    if (!getLocalBounds().contains(position))
        return -1;
    return juce::jmin(static_cast<int>(Page::Plugins), position.y / tabHeight);
}

void PreferencesWindow::TabList::setSelected(Page page)
{
    if (page == selected)
        return; // also stops the mouse -> onPageSelected -> setSelected ping-pong
    selected = page;
    repaint();
    if (onPageSelected)
        onPageSelected(page);
}

void PreferencesWindow::TabList::paint(juce::Graphics& g)
{
    // Translated at paint time (not cached): a language switch only repaints.
    const juce::String names[] = { juce::translate("Audio"), juce::translate("General"),
                                   juce::translate("Projects"), juce::translate("Plugins") };
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontMd)); // 16px

    for (int i = 0; i < 4; ++i)
    {
        const bool active = (i == static_cast<int>(selected));
        g.setColour(active ? MixotypeLookAndFeel::accentColour
                           : (i == hoveredIndex ? MixotypeLookAndFeel::hoverColour
                                                : juce::Colours::transparentBlack));
        g.fillRect(tabRect(i));

        // Labels: on-accent white for the active tab, primary otherwise
        // (left-aligned with the tab padding, like the form rows §8.8).
        g.setColour(active ? MixotypeLookAndFeel::textOnAccent()
                           : MixotypeLookAndFeel::textColour);
        g.drawText(names[i], tabRect(i).withTrimmedLeft(MixotypeLookAndFeel::space3),
                   juce::Justification::centredLeft);
    }

    // Right-edge divider: separates the tab column from the page area.
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(getWidth() - 1, 0, 1, getHeight());
}

void PreferencesWindow::TabList::mouseMove(const juce::MouseEvent& event)
{
    const int index = tabAt(event.getPosition());
    if (index != hoveredIndex)
    {
        hoveredIndex = index;
        repaint();
    }
}

void PreferencesWindow::TabList::mouseExit(const juce::MouseEvent&)
{
    if (hoveredIndex != -1)
    {
        hoveredIndex = -1;
        repaint();
    }
}

void PreferencesWindow::TabList::mouseDown(const juce::MouseEvent& event)
{
    const int index = tabAt(event.getPosition());
    if (index >= 0)
        setSelected(static_cast<Page>(index));
}

void PreferencesWindow::TabList::refreshTexts()
{
    repaint(); // the tab names are translated in paint()
}

//==============================================================================
// Theme swatches (General page)

const juce::StringArray PreferencesWindow::ThemeSwatches::presetHexes = {
    "6C5CE7", // current accent (purple)
    "4FC3F7", // light blue
    "00C853", // green
    "FFB300", // amber
    "FF5252", // red
    "BA68C8", // mauve
};

PreferencesWindow::ThemeSwatches::ThemeSwatches()
{
    setWantsKeyboardFocus(false);
}

void PreferencesWindow::ThemeSwatches::setSelected(const juce::String& hex)
{
    if (hex == selectedHex)
        return;
    selectedHex = hex;
    repaint();
}

void PreferencesWindow::ThemeSwatches::paint(juce::Graphics& g)
{
    constexpr int swatchSize = 24;
    constexpr int gap = 8;
    const int y = (getHeight() - swatchSize) / 2;

    for (int i = 0; i < presetHexes.size(); ++i)
    {
        const auto rect = juce::Rectangle<int>(i * (swatchSize + gap), y, swatchSize, swatchSize);
        const auto colour = juce::Colour::fromString("FF" + presetHexes[i]);

        g.setColour(colour);
        g.fillRoundedRectangle(rect.toFloat(), MixotypeLookAndFeel::radiusMd);

        // Selected: accent ring; otherwise a subtle border, brightened on
        // hover (hovered swatch = the one under the mouse).
        const bool hovered = (i == hoveredIndex);
        const bool selected = (presetHexes[i] == selectedHex);
        g.setColour(selected ? MixotypeLookAndFeel::accentColour
                             : (hovered ? MixotypeLookAndFeel::textTertiary
                                        : MixotypeLookAndFeel::borderColour));
        g.drawRoundedRectangle(rect.toFloat().reduced(selected ? 0.5f : 1.0f),
                               MixotypeLookAndFeel::radiusMd,
                               selected ? 2.0f : 1.0f);
    }
}

void PreferencesWindow::ThemeSwatches::mouseMove(const juce::MouseEvent& event)
{
    constexpr int swatchSize = 24;
    constexpr int gap = 8;
    const int index = event.getPosition().x / (swatchSize + gap);
    if (index != hoveredIndex)
    {
        hoveredIndex = index;
        repaint();
    }
}

void PreferencesWindow::ThemeSwatches::mouseExit(const juce::MouseEvent&)
{
    if (hoveredIndex != -1)
    {
        hoveredIndex = -1;
        repaint();
    }
}

void PreferencesWindow::ThemeSwatches::mouseDown(const juce::MouseEvent& event)
{
    constexpr int swatchSize = 24;
    constexpr int gap = 8;
    const int index = event.getPosition().x / (swatchSize + gap);
    if (index >= 0 && index < presetHexes.size())
    {
        setSelected(presetHexes[index]);
        if (onSelected)
            onSelected(presetHexes[index]);
    }
}

//==============================================================================
// General page

PreferencesWindow::GeneralPage::GeneralPage()
{
    languageLabel.setText(juce::translate("Language"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(languageLabel);
    addAndMakeVisible(languageLabel);

    // The choice list mirrors the tables found in <exe>/lang/ (I18n); a
    // selection applies immediately — install the table and refresh every
    // open window's text.
    languageBox.addItemList(I18n::availableLanguages(), 1);
    const auto& settings = AppSettings::get();
    int langId = languageBox.getItemId(0);
    for (int i = 0; i < languageBox.getNumItems(); ++i)
        if (languageBox.getItemText(i) == settings.language)
        {
            langId = languageBox.getItemId(i);
            break;
        }
    languageBox.setSelectedId(langId, juce::dontSendNotification);
    languageBox.onChange = [this]
    {
        const auto name = languageBox.getText();
        AppSettings::update([name](AppSettings::Values& v)
        {
            v.language = name;
        });
        I18n::applyLanguage(name);
        refreshAllTexts();
    };
    addAndMakeVisible(languageBox);

    themeLabel.setText(juce::translate("Theme Colour"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(themeLabel);
    addAndMakeVisible(themeLabel);

    themeSwatches.setSelected(settings.themeColour);
    themeSwatches.onSelected = [](const juce::String& hex)
    {
        AppSettings::update([hex](AppSettings::Values& v) { v.themeColour = hex; });
    };
    addAndMakeVisible(themeSwatches);

    appearanceLabel.setText(juce::translate("Appearance"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(appearanceLabel);
    addAndMakeVisible(appearanceLabel);

    // Named "CheckBox" to opt into the checkbox style (UiDesign.md §5.2b).
    darkToggle.setName("CheckBox");
    darkToggle.setButtonText(juce::translate("Dark Mode"));
    darkToggle.setToggleState(settings.darkMode, juce::dontSendNotification);
    darkToggle.onClick = [this]
    {
        AppSettings::update([this](AppSettings::Values& v)
        {
            v.darkMode = darkToggle.getToggleState();
        });
    };
    addAndMakeVisible(darkToggle);
}

void PreferencesWindow::GeneralPage::refreshTexts()
{
    // The language box keeps its own selection — only the static texts need
    // re-applying (the labels would otherwise keep their old language).
    languageLabel.setText(juce::translate("Language"), juce::dontSendNotification);
    themeLabel.setText(juce::translate("Theme Colour"), juce::dontSendNotification);
    appearanceLabel.setText(juce::translate("Appearance"), juce::dontSendNotification);
    darkToggle.setButtonText(juce::translate("Dark Mode"));
}

void PreferencesWindow::GeneralPage::resized()
{
    const auto area = getLocalBounds().reduced(MixotypeLookAndFeel::space5);
    int y = area.getY();
    y = UiHelpers::layoutFormRow(area, y, languageLabel, languageBox);

    themeLabel.setBounds(area.getX(), y, UiHelpers::formLabelWidth, UiHelpers::formRowHeight);
    themeSwatches.setBounds(area.getX() + UiHelpers::formLabelWidth + MixotypeLookAndFeel::space2,
                            y + 2, area.getWidth() - UiHelpers::formLabelWidth - MixotypeLookAndFeel::space2,
                            UiHelpers::formRowHeight - 4);
    y += UiHelpers::formRowHeight + MixotypeLookAndFeel::space2;

    y = UiHelpers::layoutFormRow(area, y, appearanceLabel, darkToggle);
}

//==============================================================================
// Projects page

PreferencesWindow::ProjectsPage::ProjectsPage(ProjectManager& projectManagerRef)
    : projectManager(projectManagerRef)
{
    sampleRateLabel.setText(juce::translate("Sample Rate"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(sampleRateLabel);
    addAndMakeVisible(sampleRateLabel);

    static const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };
    for (double r : rates)
        sampleRateBox.addItem(juce::String((int) r) + " Hz", (int) r);
    sampleRateBox.setTooltip(juce::translate(
        "The current project's sample rate; changing it switches the audio "
        "device (persisted in the .mxp)"));
    sampleRateBox.onChange = [this]
    {
        // The sync path uses dontSendNotification, so this only fires on a
        // user selection. Switching the device can fail (unsupported rate).
        const double rate = sampleRateBox.getSelectedId();
        const auto error = projectManager.setProjectSampleRate(rate);
        if (error.failed())
        {
            MessageDialog::showWarning(juce::translate("Project Sample Rate"),
                                       error.getErrorMessage());
            refreshFromProject(); // revert the combo to the actual rate
        }
    };
    addAndMakeVisible(sampleRateBox);

    bitDepthLabel.setText(juce::translate("Bit Depth"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(bitDepthLabel);
    addAndMakeVisible(bitDepthLabel);

    bitDepthBox.addItem("16-bit", 16);
    bitDepthBox.addItem("24-bit", 24);
    bitDepthBox.addItem("32-bit float", 32);
    bitDepthBox.setTooltip(juce::translate("The current project's bit depth "
                                           "(export default, persisted in the .mxp)"));
    bitDepthBox.onChange = [this]
    {
        projectManager.setBitDepth(bitDepthBox.getSelectedId());
    };
    addAndMakeVisible(bitDepthBox);

    durationLabel.setText(juce::translate("Duration"), juce::dontSendNotification);
    UiHelpers::styleFormLabel(durationLabel);
    addAndMakeVisible(durationLabel);

    durationEditor.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontMd)); // §8.8
    durationEditor.setSelectAllWhenFocused(true);
    durationEditor.setTooltip(juce::translate(
        "Project length: minutes (e.g. 5 or 5.5), or M:SS (e.g. 5:30). The "
        "timeline's maximum range; persisted in the .mxp"));
    durationEditor.onReturnKey = [this] { commitDuration(); };
    durationEditor.onFocusLost = [this] { commitDuration(); };
    addAndMakeVisible(durationEditor);

    durationUnitLabel.setText("min", juce::dontSendNotification);
    durationUnitLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
    durationUnitLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    durationUnitLabel.setJustificationType(juce::Justification::centredRight);
    // Transparent labels intercept mouse clicks by default — this one sits
    // over the editor's right edge and would make it unclickable.
    durationUnitLabel.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(durationUnitLabel);

    refreshFromProject();
}

void PreferencesWindow::ProjectsPage::refreshTexts()
{
    sampleRateLabel.setText(juce::translate("Sample Rate"), juce::dontSendNotification);
    bitDepthLabel.setText(juce::translate("Bit Depth"), juce::dontSendNotification);
    durationLabel.setText(juce::translate("Duration"), juce::dontSendNotification);
    // The tooltips hold the same prose as the labels; re-apply them so a
    // language switch is reflected everywhere.
    sampleRateBox.setTooltip(juce::translate(
        "The current project's sample rate; changing it switches the audio "
        "device (persisted in the .mxp)"));
    bitDepthBox.setTooltip(juce::translate("The current project's bit depth "
                                           "(export default, persisted in the .mxp)"));
    durationEditor.setTooltip(juce::translate(
        "Project length: minutes (e.g. 5 or 5.5), or M:SS (e.g. 5:30). The "
        "timeline's maximum range; persisted in the .mxp"));
}

void PreferencesWindow::ProjectsPage::resized()
{
    const auto area = getLocalBounds().reduced(MixotypeLookAndFeel::space5);
    int y = area.getY();
    y = UiHelpers::layoutFormRow(area, y, sampleRateLabel, sampleRateBox);
    y = UiHelpers::layoutFormRow(area, y, bitDepthLabel, bitDepthBox);

    durationLabel.setBounds(area.getX(), y, UiHelpers::formLabelWidth, UiHelpers::formRowHeight);
    durationEditor.setBounds(area.getX() + UiHelpers::formLabelWidth + MixotypeLookAndFeel::space2,
                             y + 2, area.getWidth() - UiHelpers::formLabelWidth
                                          - MixotypeLookAndFeel::space2 - 40,
                             UiHelpers::formRowHeight - 4);
    durationUnitLabel.setBounds(area.getX() + UiHelpers::formLabelWidth
                                    + MixotypeLookAndFeel::space2 + 4, y,
                                area.getWidth() - UiHelpers::formLabelWidth
                                    - MixotypeLookAndFeel::space2 - 8,
                                UiHelpers::formRowHeight);
}

juce::String PreferencesWindow::ProjectsPage::formatDuration() const
{
    // The project duration is stored in samples; display it in whole seconds
    // (rounded) as "M" or "M:SS" (e.g. 5, 5:30, 0:45).
    const double rate = projectManager.getProjectSampleRate();
    const juce::int64 seconds = rate > 0.0
        ? (juce::int64) std::round(projectManager.getProjectDuration() / rate)
        : 0;
    const juce::int64 total = juce::jmax<juce::int64>(1, seconds);
    const juce::int64 minutes = total / 60, secs = total % 60;
    if (secs == 0)
        return juce::String(minutes);
    return juce::String(minutes) + ":"
           + (secs < 10 ? "0" : "") + juce::String(secs);
}

bool PreferencesWindow::ProjectsPage::commitDuration()
{
    const auto text = durationEditor.getText().trim();
    double minutes = -1.0;
    const int colon = text.indexOfChar(':');
    if (colon >= 0) // "5:30" = 5 minutes 30 seconds
    {
        const double m = text.substring(0, colon).trim().getDoubleValue();
        const double s = text.substring(colon + 1).trim().getDoubleValue();
        if (std::isfinite(m) && std::isfinite(s) && m >= 0.0 && s >= 0.0 && s < 60.0)
            minutes = m + s / 60.0;
    }
    else if (text.containsAnyOf("0123456789")) // "5" or "5.5" = minutes
    {
        const double m = text.getDoubleValue();
        if (std::isfinite(m) && m > 0.0)
            minutes = m;
    }
    if (minutes < 0.0 || !projectManager.isProjectOpen())
    {
        durationEditor.setText(formatDuration(), juce::dontSendNotification);
        return false;
    }
    // Clamp to [1 s, 24 h], apply at the project sample rate.
    const juce::int64 seconds = juce::jlimit<juce::int64>(
        1, 24 * 60 * 60, (juce::int64) std::round(minutes * 60.0));
    projectManager.setProjectDuration(
        seconds * (juce::int64) projectManager.getProjectSampleRate());
    durationEditor.setText(formatDuration(), juce::dontSendNotification);
    return true;
}

void PreferencesWindow::ProjectsPage::refreshFromProject()
{
    // Project settings only exist with a project open (they live in the
    // .mxp, not in the app preferences).
    const bool hasProject = projectManager.isProjectOpen();
    sampleRateBox.setEnabled(hasProject);
    bitDepthBox.setEnabled(hasProject);
    durationEditor.setEnabled(hasProject);
    durationUnitLabel.setEnabled(hasProject);
    if (!hasProject)
        return;

    // Sync the combos from the project (dontSendNotification: the handlers
    // only run on user selections).
    static const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };
    const double projectRate = projectManager.getProjectSampleRate();
    for (double r : rates)
        if (juce::approximatelyEqual(r, projectRate)
            && sampleRateBox.getSelectedId() != (int) r)
        {
            sampleRateBox.setSelectedId((int) r, juce::dontSendNotification);
            break;
        }
    const int bits = projectManager.getBitDepth();
    if (bits == 16 || bits == 24 || bits == 32)
        bitDepthBox.setSelectedId(bits, juce::dontSendNotification);

    // Duration text: skip while the user is editing it (the timer would
    // otherwise clobber the in-progress text).
    if (!durationEditor.hasKeyboardFocus(true))
    {
        const auto text = formatDuration();
        if (durationEditor.getText() != text)
            durationEditor.setText(text, juce::dontSendNotification);
    }
}

//==============================================================================
// Plugins page

void PreferencesWindow::PluginsPage::PathListModel::paintListBoxItem(int row, juce::Graphics& g,
                                                                     int w, int h, bool selected)
{
    if (selected)
        g.fillAll(MixotypeLookAndFeel::accentMuted(0.35f));
    // Standard locations in the secondary colour: present but not editable.
    g.setColour(isDefaultRow(row) ? MixotypeLookAndFeel::textSecondary
                                  : MixotypeLookAndFeel::textColour);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
    const auto text = isDefaultRow(row) ? defaults[row]
                                        : custom[row - (int) defaults.size()];
    g.drawText(text, juce::Rectangle<int>(6, 0, w - 12, h), juce::Justification::centredLeft);
}

juce::String PreferencesWindow::PluginsPage::PathListModel::getTooltipForRow(int row)
{
    // Translated at query time (like TabList::paint): tooltips are fetched
    // on hover, so no refresh is needed for them.
    if (isDefaultRow(row))
        return juce::translate("Standard VST3 location (not removable)");
    return {};
}

void PreferencesWindow::PluginsPage::BlacklistModel::paintListBoxItem(int row, juce::Graphics& g,
                                                                      int w, int h, bool selected)
{
    if (selected)
        g.fillAll(MixotypeLookAndFeel::accentMuted(0.35f));
    g.setColour(MixotypeLookAndFeel::textColour);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm));
    g.drawText(files[row], juce::Rectangle<int>(6, 0, w - 12, h), juce::Justification::centredLeft);
}

PreferencesWindow::PluginsPage::PluginsPage(PluginScanner& scannerRef)
    : scanner(scannerRef)
{
    pathsLabel.setText(juce::translate("Scan Paths"), juce::dontSendNotification);
    pathsLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm,
                                                     juce::Font::bold));
    pathsLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    addAndMakeVisible(pathsLabel);

    auto styleList = [](juce::ListBox& list)
    {
        list.setRowHeight(24);
        list.setColour(juce::ListBox::backgroundColourId, MixotypeLookAndFeel::surfaceColour);
        list.setColour(juce::ListBox::outlineColourId, MixotypeLookAndFeel::borderColour);
    };
    styleList(pathsList);
    pathsList.setModel(&pathModel);
    addAndMakeVisible(pathsList);

    addPathButton.setButtonText(juce::translate("Add..."));
    addPathButton.onClick = [this] { addPath(); };
    addAndMakeVisible(addPathButton);

    removePathButton.setButtonText(juce::translate("Remove"));
    removePathButton.onClick = [this] { removePath(); };
    addAndMakeVisible(removePathButton);

    blacklistLabel.setText(juce::translate("Blacklisted Plugins"), juce::dontSendNotification);
    blacklistLabel.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm,
                                                         juce::Font::bold));
    blacklistLabel.setColour(juce::Label::textColourId, MixotypeLookAndFeel::textSecondary);
    addAndMakeVisible(blacklistLabel);

    styleList(blacklistList);
    blacklistList.setModel(&blacklistModel);
    addAndMakeVisible(blacklistList);

    clearBlacklistButton.setButtonText(juce::translate("Clear"));
    clearBlacklistButton.setTooltip(juce::translate(
        "Un-blacklist all plugins so the next scan retries them"));
    clearBlacklistButton.onClick = [this] { clearBlacklist(); };
    addAndMakeVisible(clearBlacklistButton);

    refresh();
}

void PreferencesWindow::PluginsPage::refreshTexts()
{
    pathsLabel.setText(juce::translate("Scan Paths"), juce::dontSendNotification);
    blacklistLabel.setText(juce::translate("Blacklisted Plugins"), juce::dontSendNotification);
    addPathButton.setButtonText(juce::translate("Add..."));
    removePathButton.setButtonText(juce::translate("Remove"));
    clearBlacklistButton.setButtonText(juce::translate("Clear"));
    clearBlacklistButton.setTooltip(juce::translate(
        "Un-blacklist all plugins so the next scan retries them"));
}

void PreferencesWindow::PluginsPage::resized()
{
    const auto area = getLocalBounds().reduced(MixotypeLookAndFeel::space5);
    constexpr int listHeight = 140;
    int y = area.getY();

    pathsLabel.setBounds(area.getX(), y, area.getWidth(), 24);
    y += 24 + MixotypeLookAndFeel::space1;
    pathsList.setBounds(area.getX(), y, area.getWidth(), listHeight);
    y += listHeight + MixotypeLookAndFeel::space2;
    addPathButton.setBounds(area.getX(), y, 88, 24);
    removePathButton.setBounds(area.getX() + 96, y, 88, 24);
    y += 24 + MixotypeLookAndFeel::space5;

    blacklistLabel.setBounds(area.getX(), y, area.getWidth(), 24);
    y += 24 + MixotypeLookAndFeel::space1;
    blacklistList.setBounds(area.getX(), y, area.getWidth(), listHeight);
    y += listHeight + MixotypeLookAndFeel::space2;
    clearBlacklistButton.setBounds(area.getX(), y, 88, 24);
}

void PreferencesWindow::PluginsPage::refresh()
{
    pathModel.defaults = PluginScanner::getDefaultScanPaths();
    pathModel.custom = AppSettings::get().pluginScanPaths;
    blacklistModel.files = scanner.getPluginList().getBlacklistedFiles();
    pathsList.updateContent();
    blacklistList.updateContent();
    pathsList.deselectAllRows();
    blacklistList.deselectAllRows();
}

void PreferencesWindow::PluginsPage::addPath()
{
    // The member keeps the chooser alive for the whole dialog, which outlives
    // the async dialog (destroying it would cancel the selection).
    folderChooser = std::make_unique<juce::FileChooser>(
        juce::translate("Choose a Plugin Search Directory"),
        juce::File::getSpecialLocation(juce::File::userHomeDirectory), "");
    auto* raw = folderChooser.get();
    raw->launchAsync(juce::FileBrowserComponent::openMode
                         | juce::FileBrowserComponent::canSelectDirectories,
                     [this](const juce::FileChooser& fc)
    {
        const auto dir = fc.getResult();
        if (!dir.isDirectory())
            return;
        const auto path = dir.getFullPathName();
        if (AppSettings::get().pluginScanPaths.contains(path))
            return; // already listed
        AppSettings::update([path](AppSettings::Values& v)
        {
            v.pluginScanPaths.add(path);
        });
        refresh();
    });
}

void PreferencesWindow::PluginsPage::removePath()
{
    const int row = pathsList.getSelectedRow();
    if (row < 0 || row >= pathModel.getNumRows() || pathModel.isDefaultRow(row))
        return; // the standard locations are not removable
    const auto path = pathModel.custom[row - (int) pathModel.defaults.size()];
    AppSettings::update([path](AppSettings::Values& v)
    {
        v.pluginScanPaths.removeString(path);
    });
    refresh();
}

void PreferencesWindow::PluginsPage::clearBlacklist()
{
    // Blacklisted plugins never scan again until the list is cleared; the
    // cache file is rewritten so the change survives a restart.
    scanner.getPluginList().clearBlacklistedFiles();
    scanner.saveListToXml(PluginScanner::getCacheFile());
    refresh();
}

//==============================================================================
// Content (sits below the title bar)

PreferencesWindow::Content::Content(juce::AudioDeviceManager& deviceManager,
                                    PluginScanner& scanner,
                                    ProjectManager& projectManager)
    : audioPage(deviceManager),
      projectsPage(projectManager),
      pluginsPage(scanner)
{
    tabList.onPageSelected = [this](Page page) { showPage(page); };
    addAndMakeVisible(tabList);
    addAndMakeVisible(audioPage);
    addAndMakeVisible(generalPage);
    addAndMakeVisible(projectsPage);
    addAndMakeVisible(pluginsPage);
    showPage(Page::Audio); // start on the device settings page
    // Keep the Projects page projected from the current project: the project
    // can change (open/close/switch) while this window stays open.
    startTimerHz(4);
}

PreferencesWindow::Content::~Content()
{
    stopTimer();
}

void PreferencesWindow::Content::paint(juce::Graphics& g)
{
    // Dialog content on the elevated background (same as the message dialog).
    g.fillAll(MixotypeLookAndFeel::elevatedColour);
}

void PreferencesWindow::Content::resized()
{
    auto area = getLocalBounds();
    tabList.setBounds(area.removeFromLeft(tabListWidth));
    audioPage.setBounds(area);
    generalPage.setBounds(area);
    projectsPage.setBounds(area);
    pluginsPage.setBounds(area);
}

void PreferencesWindow::Content::timerCallback()
{
    projectsPage.refreshFromProject();
}

void PreferencesWindow::Content::showPage(Page page)
{
    tabList.setSelected(page); // no-op when already selected (no recursion)
    audioPage.setVisible(page == Page::Audio);
    generalPage.setVisible(page == Page::General);
    projectsPage.setVisible(page == Page::Projects);
    pluginsPage.setVisible(page == Page::Plugins);
    if (page == Page::Plugins)
        pluginsPage.refresh(); // the lists read live state each time the page shows
}

//==============================================================================
// Window

PreferencesWindow::PreferencesWindow(juce::AudioDeviceManager& deviceManager,
                                     PluginScanner& scanner,
                                     ProjectManager& projectManager)
    : ChromeWindow("Preferences", true,
                   [this] { setVisible(false); }), // closing = hide (does not quit the app)
      content(deviceManager, scanner, projectManager)
{
    setContentNonOwned(&content, true);
    setResizable(true, false); // no bottom-right resize handle (kept from the audio settings window)
    setSize(720, 520);
    centreWithSize(720, 520);
    setVisible(true);
}

PreferencesWindow::~PreferencesWindow() = default;
