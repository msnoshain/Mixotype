#pragma once
#include <JuceHeader.h>
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"
#include "../Arrangement/ArrangementView.h"
#include <functional>

// Toolbar module factory: registers every available module with juce::Toolbar (the standard
// ToolbarItemFactory mechanism). The module list is the ItemIds enum; add a new module here
// and one branch in createItem.
// Module drag-reordering / per-module show-hide / layout persistence come from the standard
// JUCE toolbar (edit mode / showCustomisationDialog + ToolbarItemPalette / toString).
// See UiDesign.md §6.8.
class ToolBarFactory : public juce::ToolbarItemFactory
{
public:
    // Module IDs: increasing positive numbers (0 and -1/-2/-3 are reserved by JUCE:
    // separator/spacer/flexible-spacer)
    enum ItemIds
    {
        timeAxisModule = 1,      // timeline settings (Time Sig / Snap / Follow, TimeAxisModule)
        toolModule = 2,          // mouse tool switch (Normal / Roam / Split, ToolModule)
        clipEditModule = 3,      // clip split + mute (ClipEditModule)
        clipProcessModule = 4,   // clip offline processing (ClipProcessModule)
        // append further modules here
    };

    ToolBarFactory(Engine& engine, ProjectManager& projectManager);

    // ToolbarItemFactory
    void getAllToolbarItemIds(juce::Array<int>& ids) override;
    void getDefaultItemSet(juce::Array<int>& ids) override;
    juce::ToolbarItemComponent* createItem(int itemId) override;

    // Module callbacks (injected by MainContent, forwarded to the modules in createItem)
    std::function<void(int)> onSnapChanged;
    std::function<void(bool)> onFollowChanged;
    std::function<bool()> queryFollowPlayhead;
    std::function<void(ArrangementView::Timebase)> onTimebaseChanged;
    std::function<ArrangementView::Timebase()> queryTimebase;

    // Mouse tool module: the arrangement view's tool state, projected at 30 Hz.
    std::function<void(ArrangementView::Tool)> onToolChanged;
    std::function<ArrangementView::Tool()> queryTool;

    // Clip toolbar modules: selection queries + action callbacks (all
    // forwarded to ArrangementView, UiDesign.md §6.8).
    std::function<int()> queryClipSelectionCount;
    std::function<bool()> queryClipPrimaryMuted;
    std::function<bool()> queryClipPrimaryReversed;
    std::function<bool()> queryClipCanCrossfade;
    std::function<void()> onClipSplit;
    std::function<void()> onClipToggleMuted;
    std::function<void()> onClipNormalize;
    std::function<void()> onClipToggleReverse;
    std::function<void()> onClipStretch;
    std::function<void()> onClipPitchShift;
    std::function<void()> onClipCrossfade;

private:
    Engine& engine;
    ProjectManager& projectManager;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ToolBarFactory)
};
