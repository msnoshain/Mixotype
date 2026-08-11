#pragma once
#include <JuceHeader.h>
#include "../../Audio/Engine.h"
#include <functional>

// A small tree picker listing all automatable parameters of one track,
// grouped into three categories: Basic (volume / pan / mute), Inserts (each
// plugin's parameters) and Sends (each send's volume / pan / mute). Leaf rows show
// a check box reflecting whether the parameter is already enabled; clicking
// a row toggles it and reports the change via onToggle(paramId, enabled).
// Un-checking an enabled row is gated by onRequestDisable: the owner confirms
// first (typically a "delete the curve?" dialog, since un-checking deletes
// the curve data) and only a confirmed uncheck is committed and reported.
// The picker itself is a snapshot: the enabled set is captured at open time,
// so external changes while the callout is open are not reflected (the
// owning track panel repopulates its combo at 30 Hz anyway).
class AutomationParamPicker : public juce::Component
{
public:
    AutomationParamPicker(int trackId, Engine& engine,
                          const std::vector<juce::String>& enabledParams,
                          const std::function<void(const juce::String&, bool)>& onToggle,
                          const std::function<void(const juce::String&, const std::function<void(bool)>&)>& onRequestDisable);

    // Fixed content size the CallOutBox uses for its popup.
    static constexpr int preferredWidth = 280;
    static constexpr int preferredHeight = 360;

    void resized() override;

private:
    // A leaf row: check box + parameter display name. Clicking a row asks the
    // owner first when it means un-checking an enabled param (onRequestDisable
    // - typically a "delete the curve?" confirmation), then commits the toggle
    // and reports it via onToggle.
    class ParamItem : public juce::TreeViewItem
    {
    public:
        ParamItem(juce::String paramId, juce::String displayName, bool enabled,
                  const std::function<void(const juce::String&, bool)>& onToggle,
                  const std::function<void(const juce::String&, const std::function<void(bool)>&)>& onRequestDisable);

        bool mightContainSubItems() override { return false; }
        void paintItem(juce::Graphics& g, int width, int height) override;
        int getItemHeight() const override; // 24px row height
        void itemClicked(const juce::MouseEvent&) override;

    private:
        void commitToggle(bool newState);

        juce::String paramId;
        juce::String displayName;
        bool enabled;
        std::function<void(const juce::String&, bool)> onToggle;
        std::function<void(const juce::String&, const std::function<void(bool)>&)> onRequestDisable;
    };

    // A group header row (Basic / Inserts / Sends). This JUCE version draws items
    // entirely via paintItem (no text accessor), so the header paints itself.
    class CategoryItem : public juce::TreeViewItem
    {
    public:
        explicit CategoryItem(juce::String name);
        bool mightContainSubItems() override { return true; }
        void paintItem(juce::Graphics& g, int width, int height) override;
        int getItemHeight() const override; // 24px row height

    private:
        juce::String name;
    };

    // Hidden root: TreeViewItem is abstract (pure mightContainSubItems), so
    // the root needs a concrete subclass.
    class RootItem : public juce::TreeViewItem
    {
    public:
        bool mightContainSubItems() override { return true; }
    };

    void buildCategories();

    int trackId;
    Engine& engine;
    std::vector<juce::String> enabledParams;
    std::function<void(const juce::String&, bool)> onToggle;
    std::function<void(const juce::String&, const std::function<void(bool)>&)> onRequestDisable;

    // Hidden root owning the category items (TreeView does not own it).
    RootItem root;
    juce::TreeView treeView;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AutomationParamPicker)
};
