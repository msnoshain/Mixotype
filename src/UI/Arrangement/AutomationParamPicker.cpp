#include "AutomationParamPicker.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"
#include <algorithm>

//==============================================================================
// Tree items

AutomationParamPicker::ParamItem::ParamItem(
    juce::String id, juce::String name, bool on,
    const std::function<void(const juce::String&, bool)>& toggle,
    const std::function<void(const juce::String&, const std::function<void(bool)>&)>& requestDisable)
    : paramId(std::move(id)), displayName(std::move(name)), enabled(on),
      onToggle(toggle), onRequestDisable(requestDisable)
{
}

int AutomationParamPicker::ParamItem::getItemHeight() const
{
    return 24; // row height: 15px parameter-name text, scales with the font size (UiDesign.md §8.5)
}

void AutomationParamPicker::ParamItem::paintItem(juce::Graphics& g, int width, int height)
{
    // Check box (prototype .checkbox-mark: 3px rounded corners, accent fill)
    const auto box = juce::Rectangle<int>(6, (height - 14) / 2, 14, 14);
    g.setColour(enabled ? MixotypeLookAndFeel::accentColour
                        : MixotypeLookAndFeel::surfaceColour);
    g.fillRoundedRectangle(box.toFloat(), MixotypeLookAndFeel::radiusMd);
    g.setColour(MixotypeLookAndFeel::borderColour);
    g.drawRoundedRectangle(box.toFloat().reduced(0.5f), MixotypeLookAndFeel::radiusMd, 1.0f);

    // Parameter name (13px mono, matching the plugin browser list)
    g.setColour(MixotypeLookAndFeel::textColour);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::fontBase));
    g.drawText(displayName, box.getRight() + 6, 0, width - box.getRight() - 6, height,
               juce::Justification::centredLeft);
}

void AutomationParamPicker::ParamItem::itemClicked(const juce::MouseEvent&)
{
    const bool newState = !enabled;

    // Enabling commits immediately. Un-checking deletes the curve on the
    // owner's side, so it is gated: the owner confirms first (typically a
    // "delete the curve?" dialog - an accidental click must not wipe curve
    // data) and reports the verdict via the result callback. The check box
    // only flips once the owner confirms, so a declined question never
    // leaves a stale visual state behind.
    if (newState || onRequestDisable == nullptr)
    {
        commitToggle(newState);
        return;
    }

    // The verdict callback captures this item: safe because the item is owned
    // by this picker's tree (CallOutBox-owned), and the confirmation dialog is
    // modal, so the callout cannot be dismissed while it is open and the
    // verdict runs on the message thread within the dialog's close.
    onRequestDisable(displayName,
                     [this, newState](bool accepted)
                     {
                         if (accepted)
                             commitToggle(newState);
                     });
}

void AutomationParamPicker::ParamItem::commitToggle(bool newState)
{
    enabled = newState;
    if (onToggle)
        onToggle(paramId, enabled);
    repaintItem();
}

AutomationParamPicker::CategoryItem::CategoryItem(juce::String name)
    : name(std::move(name))
{
    // Open state is set by the picker per level: the three top-level
    // categories start expanded, deeper groups (per-plugin) stay collapsed.
}

int AutomationParamPicker::CategoryItem::getItemHeight() const
{
    return 24; // same height as the leaf rows (14px SemiBold group title)
}

void AutomationParamPicker::CategoryItem::paintItem(juce::Graphics& g, int width, int height)
{
    // Group title: 14px SemiBold in secondary colour (matching the plugin browser groups)
    g.setColour(MixotypeLookAndFeel::textSecondary);
    g.setFont(MixotypeLookAndFeel::monoFont(MixotypeLookAndFeel::labelFontSize, juce::Font::bold));
    g.drawText(name, 4, 0, width - 8, height, juce::Justification::centredLeft);
}

//==============================================================================
// Picker

AutomationParamPicker::AutomationParamPicker(
    int trackId_, Engine& engine_,
    const std::vector<juce::String>& enabledParams_,
    const std::function<void(const juce::String&, bool)>& onToggle_,
    const std::function<void(const juce::String&, const std::function<void(bool)>&)>& onRequestDisable_)
    : trackId(trackId_), engine(engine_), enabledParams(enabledParams_),
      onToggle(onToggle_), onRequestDisable(onRequestDisable_)
{
    setSize(preferredWidth, preferredHeight);

    buildCategories();
    treeView.setRootItem(&root);
    treeView.setRootItemVisible(false);
    treeView.setIndentSize(14);
    treeView.setColour(juce::TreeView::backgroundColourId, MixotypeLookAndFeel::panelColour);
    treeView.setColour(juce::TreeView::selectedItemBackgroundColourId,
                       MixotypeLookAndFeel::accentColour.withAlpha(0.25f));
    addAndMakeVisible(treeView);
}

void AutomationParamPicker::buildCategories()
{
    const auto isEnabled = [this](const juce::String& paramId)
    {
        return std::find(enabledParams.begin(), enabledParams.end(), paramId)
               != enabledParams.end();
    };

    // NOTE: this JUCE version's TreeViewItem::addSubItem takes raw pointers
    // and takes ownership; children are deleted by their parent item.
    auto* track = engine.getTrack(trackId);

    // 1. Basic: volume / pan / mute
    {
        auto* category = new CategoryItem(juce::translate("Basic"));
        category->setOpen(true); // top-level category: expanded
        category->addSubItem(new ParamItem("volume", juce::translate("Volume"),
                                           isEnabled("volume"), onToggle, onRequestDisable));
        category->addSubItem(new ParamItem("pan", juce::translate("Pan"),
                                           isEnabled("pan"), onToggle, onRequestDisable));
        category->addSubItem(new ParamItem("mute", juce::translate("Mute"),
                                           isEnabled("mute"), onToggle, onRequestDisable));
        root.addSubItem(category);
    }

    // 2. Inserts: one sub-category per plugin (collapsed), one row per parameter
    {
        auto* category = new CategoryItem(juce::translate("Inserts"));
        category->setOpen(true); // top-level category: expanded
        if (track != nullptr)
        {
            const int numPlugins = track->getNumPlugins();
            for (int pluginIndex = 0; pluginIndex < numPlugins; ++pluginIndex)
            {
                auto* plugin = track->getPlugin(pluginIndex);
                if (plugin == nullptr)
                    continue;

                auto* pluginItem = new CategoryItem(plugin->getName());
                const auto& parameters = plugin->getParameters();
                for (int p = 0; p < parameters.size(); ++p)
                {
                    const juce::String paramId =
                        "plugin:" + juce::String(pluginIndex) + ":" + juce::String(p);
                    pluginItem->addSubItem(new ParamItem(
                        paramId, parameters[p]->getName(40), isEnabled(paramId), onToggle, onRequestDisable));
                }
                category->addSubItem(pluginItem);
            }
        }
        root.addSubItem(category);
    }

    // 3. Sends: one row trio (volume / pan / mute) per send
    {
        auto* category = new CategoryItem(juce::translate("Sends"));
        category->setOpen(true); // top-level category: expanded
        if (track != nullptr)
        {
            const int numSends = track->getNumSends();
            for (int sendIndex = 0; sendIndex < numSends; ++sendIndex)
            {
                const juce::String volumeParamId =
                    "send:" + juce::String(sendIndex) + ":volume";
                const juce::String panParamId =
                    "send:" + juce::String(sendIndex) + ":pan";
                const juce::String muteParamId =
                    "send:" + juce::String(sendIndex) + ":mute";

                // translateAutomationParamName yields "Send <n> (<target>)
                // Volume / Pan / Mute" for the three ids (translated at
                // display time — the engine-side display name stays English
                // for the RPC layer).
                category->addSubItem(new ParamItem(
                    volumeParamId,
                    UiHelpers::translateAutomationParamName(engine, *track, volumeParamId),
                    isEnabled(volumeParamId), onToggle, onRequestDisable));
                category->addSubItem(new ParamItem(
                    panParamId,
                    UiHelpers::translateAutomationParamName(engine, *track, panParamId),
                    isEnabled(panParamId), onToggle, onRequestDisable));
                category->addSubItem(new ParamItem(
                    muteParamId,
                    UiHelpers::translateAutomationParamName(engine, *track, muteParamId),
                    isEnabled(muteParamId), onToggle, onRequestDisable));
            }
        }
        root.addSubItem(category);
    }
}

void AutomationParamPicker::resized()
{
    treeView.setBounds(getLocalBounds());
}
