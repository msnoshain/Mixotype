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
// Display-mode tab bar

int PluginBrowser::ModeTabBar::segmentAt(juce::Point<int> position) const
{
    const int segmentWidth = getWidth() / 3;
    if (segmentWidth <= 0 || ! getLocalBounds().contains(position))
        return -1;
    return juce::jmin(2, position.x / segmentWidth);
}

void PluginBrowser::ModeTabBar::setMode(Mode newMode)
{
    if (newMode == mode)
        return;
    mode = newMode;
    repaint();
    if (onModeChanged)
        onModeChanged(mode);
}

void PluginBrowser::ModeTabBar::paint(juce::Graphics& g)
{
    // One connected tab control (§5.12): three flush segments sharing a
    // single rounded outline with 1px dividers between them; the active
    // segment is accent-filled, the inactive ones sit on the surface colour
    // and get a hover highlight only.
    const auto bounds = getLocalBounds();
    const int segmentWidth = bounds.getWidth() / 3;

    auto segmentRect = [&bounds, segmentWidth](int index)
    {
        auto rect = juce::Rectangle<int>(index * segmentWidth, 0, segmentWidth, bounds.getHeight());
        if (index == 2)
            rect.setRight(bounds.getRight()); // absorb the division remainder
        return rect;
    };

    // Clip the segment fills to the rounded outline path: the fills are plain
    // rectangles, which would otherwise poke past the 3px corner radius at
    // the bar's outer corners (visible with the accent/hover highlights).
    juce::Path outline;
    outline.addRoundedRectangle(bounds.toFloat(), MixotypeLookAndFeel::radiusMd);
    g.saveState();
    g.reduceClipRegion(outline);

    for (int i = 0; i < 3; ++i)
    {
        const bool active = (i == static_cast<int>(mode));
        g.setColour(active ? MixotypeLookAndFeel::accentColour
                           : (i == hoveredSegment ? MixotypeLookAndFeel::hoverColour
                                                  : MixotypeLookAndFeel::surfaceColour));
        g.fillRect(segmentRect(i));
    }

    g.restoreState();

    // Shared outline around the whole bar + dividers between the segments.
    g.setColour(MixotypeLookAndFeel::borderColour);
    g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), MixotypeLookAndFeel::radiusMd, 1.0f);
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(segmentWidth, 0, 1, bounds.getHeight());
    g.fillRect(2 * segmentWidth, 0, 1, bounds.getHeight());

    // Labels: on-accent white for the active tab, primary otherwise.
    // Translated at paint time (not cached): a language switch only repaints.
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontSm)); // 14px (§3.3)
    const juce::String labels[] = { juce::translate("All"), juce::translate("Vendor"),
                                    juce::translate("Type") };
    for (int i = 0; i < 3; ++i)
    {
        g.setColour(i == static_cast<int>(mode) ? MixotypeLookAndFeel::textOnAccent()
                                                : MixotypeLookAndFeel::textColour);
        g.drawText(labels[i], segmentRect(i), juce::Justification::centred);
    }
}

void PluginBrowser::ModeTabBar::mouseMove(const juce::MouseEvent& event)
{
    const int segment = segmentAt(event.getPosition());
    if (segment != hoveredSegment)
    {
        hoveredSegment = segment;
        repaint();
    }
}

void PluginBrowser::ModeTabBar::mouseExit(const juce::MouseEvent&)
{
    if (hoveredSegment != -1)
    {
        hoveredSegment = -1;
        repaint();
    }
}

void PluginBrowser::ModeTabBar::mouseDown(const juce::MouseEvent& event)
{
    const int segment = segmentAt(event.getPosition());
    if (segment != -1)
        setMode(static_cast<Mode>(segment));
}

bool PluginBrowser::ModeTabBar::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
    {
        const int direction = (key == juce::KeyPress::rightKey) ? 1 : -1;
        setMode(static_cast<Mode>(juce::jlimit(0, 2, static_cast<int>(mode) + direction)));
        return true;
    }
    // Space/Enter confirm the focused tab (the mode bar has nothing else to do).
    return key == juce::KeyPress::spaceKey || key == juce::KeyPress::returnKey;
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
    searchBar.setTextToShowWhenEmpty(juce::translate("Search..."),
                                     MixotypeLookAndFeel::textTertiary);
    searchBar.onTextChange = [this] { rebuildTree(); };
    addAndMakeVisible(searchBar);

    // Display-mode tabs: a single connected tab control (§5.12); picking a
    // tab rebuilds the tree in the corresponding grouping.
    modeTabs.onModeChanged = [this](ModeTabBar::Mode mode)
    {
        currentMode = (mode == ModeTabBar::Mode::All) ? DisplayMode::Flat
                     : (mode == ModeTabBar::Mode::Vendor) ? DisplayMode::ByManufacturer
                                                          : DisplayMode::ByCategory;
        rebuildTree();
    };
    modeTabs.setWantsKeyboardFocus(true);
    addAndMakeVisible(modeTabs);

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
    // The fallback group names are translated at build time (the tree is
    // rebuilt on mode changes / refresh); vendor and category names come
    // from the plugins themselves and stay as-is.
    if (currentMode == DisplayMode::ByManufacturer)
        return desc.manufacturerName.isEmpty() ? juce::translate("Unknown")
                                               : desc.manufacturerName;

    // ByCategory: the last pipe-separated segment ("Fx|EQ" -> "EQ") is the
    // actual type the user expects to browse by (Reverb / EQ / Dynamics...).
    const auto parts = juce::StringArray::fromTokens(desc.category, "|", "");
    return parts.size() > 0 ? parts[parts.size() - 1]
                            : juce::translate("Uncategorized");
}

void PluginBrowser::refreshTexts()
{
    searchBar.setTextToShowWhenEmpty(juce::translate("Search..."),
                                     MixotypeLookAndFeel::textTertiary);
    rebuildTree(); // the fallback group names ("Unknown" / "Uncategorized") are translated
    repaint();     // the mode tabs are translated in paint()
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
    // Layout (UiDesign.md §6.7): 32px search bar at the top → 28px tab
    // bar → the tree fills the remainder.
    auto area = getLocalBounds();

    // Row 1: the search bar spans the full width (it must stay usable even
    // when the docked panel is narrow). 24px is the smallest box that fits
    // the 15px text without dead space above/below (§5.12); 8px padding
    // above and below (prototype .search-bar padding).
    auto searchRow = area.removeFromTop(24 + 2 * MixotypeLookAndFeel::space2);
    searchBar.setBounds(searchRow.reduced(MixotypeLookAndFeel::space2, MixotypeLookAndFeel::space2));

    // Row 2: the display-mode tab bar — one connected tab control spanning
    // the row (28px tall, three equal flush segments; §6.7).
    auto buttonRow = area.removeFromTop(28 + 2 * MixotypeLookAndFeel::space2);
    modeTabs.setBounds(buttonRow.reduced(MixotypeLookAndFeel::space2, MixotypeLookAndFeel::space2));

    treeView.setBounds(area);
}
