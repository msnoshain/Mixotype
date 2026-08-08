#include "PluginBrowser.h"
#include "../MixotypeLookAndFeel.h"
#include <algorithm>
#include <map>

//==============================================================================
// Tree items

PluginBrowser::PluginGroupItem::PluginGroupItem(juce::String name)
    : groupName(std::move(name))
{
}

int PluginBrowser::PluginGroupItem::getItemHeight() const
{
    return 24; // same as the leaf row height (14px SemiBold group heading)
}

void PluginBrowser::PluginGroupItem::paintItem(juce::Graphics& g, int width, int height)
{
    // Group heading (§5.11): 14px SemiBold, secondary colour
    g.setColour(MixotypeLookAndFeel::textSecondary);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::labelFontSize, juce::Font::bold));
    g.drawText(groupName, 4, 0, width - 8, height, juce::Justification::centredLeft);
}

PluginBrowser::PluginLeafItem::PluginLeafItem(
    juce::PluginDescription pluginDescription,
    const std::function<void(const juce::PluginDescription&)>& selectCallback)
    : description(std::move(pluginDescription)), onSelect(selectCallback)
{
}

void PluginBrowser::PluginLeafItem::paintItem(juce::Graphics& g, int width, int height)
{
    // List item (§5.11): 13px primary text, 22px row height
    g.setColour(MixotypeLookAndFeel::textColour);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    g.drawText(description.name, 4, 0, width - 8, height, juce::Justification::centredLeft);
}

int PluginBrowser::PluginLeafItem::getItemHeight() const
{
    return 24; // §5.11: leaf rows 24px tall (15px text, scales with the font scale)
}

void PluginBrowser::PluginLeafItem::itemDoubleClicked(const juce::MouseEvent&)
{
    if (onSelect)
        onSelect(description);
}

juce::var PluginBrowser::PluginLeafItem::getDragSourceDescription()
{
    // Consumed by the mixer panel's DragAndDropTarget: "PLUGIN:" + the
    // scanner identifier used to instantiate the plugin.
    return "PLUGIN:" + description.createIdentifierString();
}

//==============================================================================
// Browser

PluginBrowser::PluginBrowser(PluginFactory& factory)
    : pluginFactory(factory)
{
    refreshFromFactory();

    // Search bar: refilters the tree live on every keystroke; clearing the
    // text restores the full list. A fresh TextEditor is single-line by
    // default in this JUCE version. Style (§5.11): 13px monospace, placeholder
    // in the tertiary colour.
    searchBar.setScrollbarsShown(true);
    searchBar.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    searchBar.setTextToShowWhenEmpty("Search...", MixotypeLookAndFeel::textTertiary);
    searchBar.onTextChange = [this] { rebuildTree(); };
    addAndMakeVisible(searchBar);

    // Display-mode toggle (radio group: exactly one active).
    flatBtn.setButtonText("All");
    manufacturerBtn.setButtonText("Vendor");
    categoryBtn.setButtonText("Type");
    for (auto* button : { &flatBtn, &manufacturerBtn, &categoryBtn })
    {
        button->setRadioGroupId(1);
        button->setClickingTogglesState(true);
        addAndMakeVisible(button);
    }
    flatBtn.setToggleState(true, juce::dontSendNotification);
    flatBtn.onClick = [this] { currentMode = DisplayMode::Flat; rebuildTree(); };
    manufacturerBtn.onClick = [this] { currentMode = DisplayMode::ByManufacturer; rebuildTree(); };
    categoryBtn.onClick = [this] { currentMode = DisplayMode::ByCategory; rebuildTree(); };

    treeView.setRootItem(&root);
    treeView.setRootItemVisible(false);
    treeView.setIndentSize(14);
    treeView.setColour(juce::TreeView::backgroundColourId, MixotypeLookAndFeel::panelColour);
    treeView.setColour(juce::TreeView::selectedItemBackgroundColourId,
                       MixotypeLookAndFeel::accentMuted()); // selection: accent-muted (§5.11)
    addAndMakeVisible(treeView);

    rebuildTree();
}

void PluginBrowser::refreshFromFactory()
{
    allPlugins = pluginFactory.getAvailablePluginTypes();
    std::sort(allPlugins.begin(), allPlugins.end(),
              [](const juce::PluginDescription& a, const juce::PluginDescription& b)
              {
                  return a.name.compareIgnoreCase(b.name) < 0;
              });
}

void PluginBrowser::applyFilter(juce::Array<juce::PluginDescription>& result) const
{
    const auto query = searchBar.getText().trim();
    if (query.isEmpty())
        return;

    for (int i = result.size(); --i >= 0;)
    {
        const auto& desc = result[i];
        if (!desc.name.containsIgnoreCase(query)
            && !desc.manufacturerName.containsIgnoreCase(query)
            && !desc.descriptiveName.containsIgnoreCase(query))
            result.remove(i);
    }
}

juce::String PluginBrowser::groupKeyFor(const juce::PluginDescription& desc) const
{
    if (currentMode == DisplayMode::ByManufacturer)
        return desc.manufacturerName.isEmpty() ? "Unknown" : desc.manufacturerName;

    // ByCategory: the last pipe-separated segment ("Fx|EQ" -> "EQ") is the
    // actual type the user expects to browse by (Reverb / EQ / Dynamics...).
    const auto parts = juce::StringArray::fromTokens(desc.category, "|", "");
    return parts.size() > 0 ? parts[parts.size() - 1] : juce::String("Uncategorized");
}

void PluginBrowser::rebuildTree()
{
    refreshFromFactory();

    juce::Array<juce::PluginDescription> filtered(allPlugins);
    applyFilter(filtered);

    const std::function<void(const juce::PluginDescription&)> selectCallback =
        [this](const juce::PluginDescription& desc)
        {
            if (onPluginSelected)
                onPluginSelected(desc);
        };

    // Detach the root while mutating it: with no owner view, clearSubItems
    // only drops the list, and the tree is repopulated before re-attaching,
    // so the TreeView never sees a partially-built tree.
    treeView.setRootItem(nullptr);
    root.clearSubItems();

    if (currentMode == DisplayMode::Flat)
    {
        for (const auto& desc : filtered)
            root.addSubItem(new PluginLeafItem(desc, selectCallback));
    }
    else
    {
        // Group plugins by key (std::map keeps group names sorted), keeping
        // the alphabetical order inside each group (filtered is name-sorted).
        std::map<juce::String, std::vector<int>> groups;
        for (int i = 0; i < filtered.size(); ++i)
            groups[groupKeyFor(filtered[i])].push_back(i);

        // Groups start collapsed so the user gets an overview of vendors /
        // types first and expands the ones they care about.
        for (const auto& [groupName, indices] : groups)
        {
            auto* group = new PluginGroupItem(groupName);
            for (int index : indices)
                group->addSubItem(new PluginLeafItem(filtered[index], selectCallback));
            root.addSubItem(group);
        }
    }

    treeView.setRootItem(&root);
}

void PluginBrowser::resized()
{
    // Layout (UI_DESIGN.md §6.7): 32px search bar at the top → 28px tab
    // bar → the tree fills the remainder.
    auto area = getLocalBounds();

    // Row 1: the search bar spans the full width (it must stay usable even
    // when the docked panel is narrow). 8px padding above and below (prototype
    // .search-bar padding).
    auto searchRow = area.removeFromTop(32 + 2 * MixotypeLookAndFeel::space2);
    searchBar.setBounds(searchRow.reduced(MixotypeLookAndFeel::space2, MixotypeLookAndFeel::space2));

    // Row 2: the display-mode buttons share the width evenly (28px tall, 2px
    // gap; prototype .tab-bar: gap 2px, .tab-btn height 28px).
    auto buttonRow = area.removeFromTop(28 + 2 * MixotypeLookAndFeel::space2);
    buttonRow.reduce(MixotypeLookAndFeel::space2, MixotypeLookAndFeel::space2);
    constexpr int gap = 2;
    const int buttonWidth = (buttonRow.getWidth() - gap * 2) / 3;
    flatBtn.setBounds(buttonRow.removeFromLeft(buttonWidth));
    buttonRow.removeFromLeft(gap);
    manufacturerBtn.setBounds(buttonRow.removeFromLeft(buttonWidth));
    buttonRow.removeFromLeft(gap);
    categoryBtn.setBounds(buttonRow.removeFromLeft(buttonWidth));

    treeView.setBounds(area);
}
