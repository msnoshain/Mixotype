#pragma once
#include <JuceHeader.h>
#include "../../PluginHost/PluginFactory.h"
#include <functional>

// A plugin browser widget wrapping a TreeView, used both as a popup (the
// mixer "+" button) and as the docked right-side panel. Three display modes
// are switchable at the top: flat alphabetical list, grouped by manufacturer
// or grouped by category (the last pipe-separated segment of the VST3
// category string, e.g. "Reverb" / "EQ"). A search bar above the tree
// refilters live on every keystroke; clearing it restores the full list.
//
// Leaf rows are draggable ("PLUGIN:<id>" drag source descriptions) so the
// docked panel can add plugins to mixer strips via drag-and-drop, and
// double-clicking a leaf reports it through onPluginSelected.
class PluginBrowser : public juce::Component
{
public:
    explicit PluginBrowser(PluginFactory& pluginFactory);

    enum class DisplayMode { Flat, ByManufacturer, ByCategory };

    void resized() override;

    // Rebuilds the tree from the current plugin list. Called by MainContent
    // when a background plugin scan finishes (the docked panel is created
    // before a slow scan completes, so it must refresh on arrival).
    void refresh() { rebuildTree(); }

    // Reports the plugin the user double-clicked in the tree. The description
    // is a value copy owned by the browser, safe to keep after the click.
    std::function<void(const juce::PluginDescription&)> onPluginSelected;

    // Docked panel width, used by MainContent::resized (clamped to
    // [minPanelWidth, maxPanelWidth]).
    int getPanelWidth() const { return panelWidth; }
    void setPanelWidth(int w) { panelWidth = juce::jlimit(minPanelWidth, maxPanelWidth, w); }

    // UI_DESIGN.md §6.2: 300px default, draggable between 180-500px
    static constexpr int preferredWidth = 300;
    static constexpr int minPanelWidth = 180;
    static constexpr int maxPanelWidth = 500;

private:
    // A group header row (manufacturer / category). This JUCE version draws
    // items entirely via paintItem, so the header paints itself.
    class PluginGroupItem : public juce::TreeViewItem
    {
    public:
        explicit PluginGroupItem(juce::String name);
        bool mightContainSubItems() override { return true; }
        void paintItem(juce::Graphics& g, int width, int height) override;
        int getItemHeight() const override; // matches the leaf row height (24px)
    private:
        juce::String groupName;
    };

    // A leaf row: one plugin. Double-clicking fires onSelect; dragging it
    // starts a "PLUGIN:<identifier>" drag that mixer strips accept. Holds a
    // value copy of its PluginDescription so selection / drag data stays
    // valid even after the browser's list is refreshed.
    class PluginLeafItem : public juce::TreeViewItem
    {
    public:
        PluginLeafItem(juce::PluginDescription description,
                       const std::function<void(const juce::PluginDescription&)>& onSelect);
        bool mightContainSubItems() override { return false; }
        void paintItem(juce::Graphics& g, int width, int height) override;
        int getItemHeight() const override; // 24px row height (§5.11)
        void itemDoubleClicked(const juce::MouseEvent&) override;
        juce::var getDragSourceDescription() override;
    private:
        juce::PluginDescription description;
        std::function<void(const juce::PluginDescription&)> onSelect;
    };

    // Hidden root: TreeViewItem is abstract (pure mightContainSubItems), so
    // the root needs a concrete subclass.
    class RootItem : public juce::TreeViewItem
    {
    public:
        bool mightContainSubItems() override { return true; }
    };

    // Re-reads the plugin list from the factory and sorts it by name (kept
    // in sync with the scan result; called before every rebuild).
    void refreshFromFactory();
    // Destroys and rebuilds the tree from allPlugins, filtered by the search
    // bar text and grouped by the current display mode.
    void rebuildTree();
    // Applies the search text to the given plugin array in place (matches
    // name / manufacturer / descriptive name, case-insensitive; empty text
    // keeps everything).
    void applyFilter(juce::Array<juce::PluginDescription>& result) const;
    // Returns the tree group key for one plugin (manufacturer name, or the
    // last category segment); used by rebuildTree's grouping paths.
    juce::String groupKeyFor(const juce::PluginDescription& desc) const;

    PluginFactory& pluginFactory;
    juce::Array<juce::PluginDescription> allPlugins;

    juce::TextEditor searchBar;
    juce::TextButton flatBtn;
    juce::TextButton manufacturerBtn;
    juce::TextButton categoryBtn;
    DisplayMode currentMode = DisplayMode::Flat;

    // Hidden root owning the tree items (TreeView does not own it).
    RootItem root;
    juce::TreeView treeView;

    // Docked panel width (drag-resized by MainContent's resize bar).
    int panelWidth = preferredWidth;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginBrowser)
};
