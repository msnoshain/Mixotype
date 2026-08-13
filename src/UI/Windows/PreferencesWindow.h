#pragma once
#include <JuceHeader.h>
#include "ChromeWindow.h"
#include "AudioSettingsPanel.h"
#include "../UiHelpers.h"
#include "../../PluginHost/PluginScanner.h"
#include "../../App/ProjectManager.h"

// The Preferences dialog (UiDesign.md §8.4): a ChromeWindow whose content is a
// left vertical tab column + a page area that switches with the selected tab.
// Audio carries the device settings form; General carries app preferences
// persisted in preferences.xml (see AppSettings, placeholder for now);
// Projects edits the CURRENT project's settings (sample rate / bit depth /
// duration — persisted in the .mxp, disabled without a project); Plugins
// edits the plugin scan paths and blacklist.
class PreferencesWindow : public ChromeWindow
{
public:
    PreferencesWindow(juce::AudioDeviceManager& deviceManager, PluginScanner& scanner,
                      ProjectManager& projectManager);
    ~PreferencesWindow() override;

    // Switches to the Projects page (the Project menu's "Project Settings..."
    // opens straight on it; see §8.4). No-op when already on that page.
    void showProjectSettingsPage() { content.showPage(Page::Projects); }

private:
    enum class Page { Audio, General, Projects, Plugins }; // display order

    // Left tab column: one accent-filled active tab + transparent inactive
    // tabs with a hover highlight — the same state pattern as the plugin
    // browser tab bar (UiDesign.md §5.12), rotated vertical.
    class TabList : public juce::Component, public TextRefreshable
    {
    public:
        TabList();
        void setSelected(Page page);
        std::function<void(Page)> onPageSelected;

        void refreshTexts() override; // the tab names are drawn in paint()
        void paint(juce::Graphics& g) override;
        void mouseMove(const juce::MouseEvent&) override;
        void mouseExit(const juce::MouseEvent&) override;
        void mouseDown(const juce::MouseEvent&) override;

    private:
        juce::Rectangle<int> tabRect(int index) const;
        int tabAt(juce::Point<int> position) const;

        Page selected = Page::Audio;
        int hoveredIndex = -1;
    };

    // Theme-colour swatch row (General page): preset accent colours, click to
    // select. Persisted, but the theme is not applied yet.
    class ThemeSwatches : public juce::Component
    {
    public:
        ThemeSwatches();
        void setSelected(const juce::String& hex);
        std::function<void(const juce::String&)> onSelected;

        void paint(juce::Graphics& g) override;
        void mouseMove(const juce::MouseEvent&) override;
        void mouseExit(const juce::MouseEvent&) override;
        void mouseDown(const juce::MouseEvent&) override;

        static const juce::StringArray presetHexes;

    private:
        juce::String selectedHex;
        int hoveredIndex = -1;
    };

    // General page: language / theme colour / dark-mode rows. Language is
    // live (switching installs the table and refreshes every window); theme
    // colour and dark mode persist to AppSettings but do not change the app
    // yet.
    class GeneralPage : public juce::Component, public TextRefreshable
    {
    public:
        GeneralPage();
        void refreshTexts() override;
        void resized() override;

    private:
        juce::Label languageLabel, themeLabel, appearanceLabel;
        juce::ComboBox languageBox;
        ThemeSwatches themeSwatches;
        juce::ToggleButton darkToggle;
    };

    // Projects page: the CURRENT project's settings (sample rate / bit depth
    // / duration). Edits go straight to the project (ProjectManager) and are
    // persisted in the .mxp; the controls are disabled without a project and
    // re-synced from the project periodically (the Content timer) so external
    // changes (project switch / load) stay projected.
    class ProjectsPage : public juce::Component, public TextRefreshable
    {
    public:
        explicit ProjectsPage(ProjectManager& projectManager);
        void refreshTexts() override;
        void resized() override;
        // Re-reads the current project's values (also called on a timer);
        // skips the duration editor while it has focus (in-progress edit).
        void refreshFromProject();

    private:
        juce::String formatDuration() const; // "M" or "M:SS"
        bool commitDuration();               // parse (minutes or M:SS) + apply; false = revert

        ProjectManager& projectManager;
        juce::Label sampleRateLabel, bitDepthLabel, durationLabel;
        juce::ComboBox sampleRateBox, bitDepthBox;
        juce::TextEditor durationEditor;
        juce::Label durationUnitLabel;
    };

    // Plugins page: the custom scan-path list (add/remove; the paths are
    // scanned by PluginScanner::scanDefaultPaths on the next scan) and the
    // blacklist of plugins that crashed during scanning (JUCE auto-blacklists
    // them; cleared here to allow a retry).
    class PluginsPage : public juce::Component, public TextRefreshable
    {
    public:
        explicit PluginsPage(PluginScanner& scanner);
        void refreshTexts() override;
        void resized() override;
        // Re-reads the settings / scanner state (also called when the page
        // becomes visible, so the lists reflect external changes).
        void refresh();

    private:
        // The scan-path list shows the standard locations (read-only,
        // secondary colour) above the user-configured ones (removable).
        class PathListModel : public juce::ListBoxModel
        {
        public:
            int getNumRows() override { return defaults.size() + custom.size(); }
            void paintListBoxItem(int row, juce::Graphics& g, int w, int h,
                                  bool selected) override;
            juce::String getTooltipForRow(int row) override;
            bool isDefaultRow(int row) const { return row < (int) defaults.size(); }
            juce::StringArray defaults; // standard VST3 locations
            juce::StringArray custom;   // user-configured (removable)
        };
        class BlacklistModel : public juce::ListBoxModel
        {
        public:
            int getNumRows() override { return files.size(); }
            void paintListBoxItem(int row, juce::Graphics& g, int w, int h,
                                  bool selected) override;
            juce::StringArray files;
        };

        void addPath();
        void removePath();
        void clearBlacklist();

        PluginScanner& scanner;
        juce::Label pathsLabel, blacklistLabel;
        PathListModel pathModel;
        BlacklistModel blacklistModel;
        juce::ListBox pathsList, blacklistList;
        juce::TextButton addPathButton, removePathButton, clearBlacklistButton;
        std::unique_ptr<juce::FileChooser> folderChooser; // must outlive the async dialog
    };

    // Window content (below the title bar): the tab column on the left, the
    // selected page filling the rest. One persistent page per tab — switching
    // only toggles visibility, so the Audio page keeps its device state. A
    // slow timer keeps the Projects page projected from the current project
    // (its values change with the project, and the project can change while
    // this window stays open).
    class Content : public juce::Component, public juce::Timer
    {
    public:
        Content(juce::AudioDeviceManager& deviceManager, PluginScanner& scanner,
                ProjectManager& projectManager);
        ~Content() override;
        void paint(juce::Graphics& g) override;
        void resized() override;
        void timerCallback() override;
        // Switches the visible page (tab clicks and the PreferencesWindow
        // entry point both take this path). Public: the enclosing window
        // (showProjectSettingsPage) must be able to reach it.
        void showPage(Page page);

    private:
        TabList tabList;
        AudioSettingsPanel audioPage;
        GeneralPage generalPage;
        ProjectsPage projectsPage;
        PluginsPage pluginsPage;
    };

    Content content;

    static constexpr int tabListWidth = 160;
    static constexpr int tabHeight = 36; // per-row height of the tab column

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PreferencesWindow)
};
