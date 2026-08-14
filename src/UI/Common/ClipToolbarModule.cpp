#include "ClipToolbarModule.h"
#include "../MixotypeLookAndFeel.h"
#include "../Windows/ChromeWindow.h"

namespace
{
    constexpr int buttonW = 24;   // square icon buttons (same as the Follow button)
    constexpr int buttonH = 24;   // control height, vertically centred (UiDesign.md §6.8)
    constexpr int buttonGap = 4;  // inter-button gap inside a module

    // Module width = n buttons + (n-1) gaps.
    constexpr int editModuleWidth = 2 * buttonW + 1 * buttonGap;    // 52
    constexpr int processModuleWidth = 5 * buttonW + 4 * buttonGap; // 136
    constexpr int toolModuleWidth = 3 * buttonW + 2 * buttonGap;    // 80

    // Lays out a row of buttons vertically centred; returns the width used.
    void layoutButtons(juce::Component& module, juce::Component* const* buttons, int count,
                       const juce::Rectangle<int>& bounds)
    {
        int x = 0;
        for (int i = 0; i < count; ++i)
        {
            buttons[i]->setBounds(bounds.getX() + x,
                                  bounds.getY() + (bounds.getHeight() - buttonH) / 2,
                                  buttonW, buttonH);
            x += buttonW + buttonGap;
        }
    }
}

//==============================================================================
// ClipEditModule

ClipEditModule::ClipEditModule(int itemId,
                               std::function<int()> querySelectionCount_,
                               std::function<bool()> queryPrimaryMuted_,
                               std::function<void()> onSplit,
                               std::function<void()> onToggleMuted)
    : juce::ToolbarItemComponent(itemId, juce::translate("Clip Edit"), false),
      querySelectionCount(std::move(querySelectionCount_)),
      queryPrimaryMuted(std::move(queryPrimaryMuted_))
{
    splitBtn.setTooltip(juce::translate("Split at Playhead"));
    muteBtn.setTooltip(juce::translate("Mute Clip"));

    splitBtn.onClick = std::move(onSplit);
    muteBtn.onClick = std::move(onToggleMuted);

    addAndMakeVisible(splitBtn);
    addAndMakeVisible(muteBtn);

    startTimerHz(30);
}

ClipEditModule::~ClipEditModule() { stopTimer(); }

bool ClipEditModule::getToolbarItemSizes(int, bool, int& preferredSize, int& minSize, int& maxSize)
{
    preferredSize = editModuleWidth;
    minSize = editModuleWidth;
    maxSize = editModuleWidth;
    return true;
}

void ClipEditModule::paintButtonArea(juce::Graphics&, int, int, bool, bool)
{
    // All visuals come from the inner buttons.
}

void ClipEditModule::contentAreaChanged(const juce::Rectangle<int>&)
{
    // Layout from the full module area (the content-area inset only affects
    // paintButtonArea's clipping; same convention as TimeAxisModule).
    juce::Component* const buttons[] = { &splitBtn, &muteBtn };
    layoutButtons(*this, buttons, 2, getLocalBounds());
}

void ClipEditModule::timerCallback()
{
    // Skip the per-tick sync while a window drag runs in the message loop
    // (same policy as TimeAxisModule).
    if (ChromeWindow::isAnyWindowBeingDragged())
        return;

    const bool hasSelection = querySelectionCount && querySelectionCount() > 0;
    splitBtn.setEnabled(hasSelection);
    muteBtn.setEnabled(hasSelection);
    if (queryPrimaryMuted)
        muteBtn.setToggleState(queryPrimaryMuted(), juce::dontSendNotification);
}

//==============================================================================
// ToolModule

ToolModule::ToolModule(int itemId,
                       std::function<void(ArrangementView::Tool)> onToolChanged_,
                       std::function<ArrangementView::Tool()> queryTool_)
    : juce::ToolbarItemComponent(itemId, juce::translate("Mouse Tool"), false),
      onToolChanged(std::move(onToolChanged_)),
      queryTool(std::move(queryTool_))
{
    selectBtn.setTooltip(juce::translate("Select Tool"));
    panBtn.setTooltip(juce::translate("Pan Tool"));
    splitToolBtn.setTooltip(juce::translate("Split Tool"));

    selectBtn.onClick = [this] { if (onToolChanged) onToolChanged(ArrangementView::Tool::Normal); };
    panBtn.onClick = [this] { if (onToolChanged) onToolChanged(ArrangementView::Tool::Roam); };
    splitToolBtn.onClick = [this] { if (onToolChanged) onToolChanged(ArrangementView::Tool::Split); };

    addAndMakeVisible(selectBtn);
    addAndMakeVisible(panBtn);
    addAndMakeVisible(splitToolBtn);

    startTimerHz(30);
}

ToolModule::~ToolModule() { stopTimer(); }

bool ToolModule::getToolbarItemSizes(int, bool, int& preferredSize, int& minSize, int& maxSize)
{
    preferredSize = toolModuleWidth;
    minSize = toolModuleWidth;
    maxSize = toolModuleWidth;
    return true;
}

void ToolModule::paintButtonArea(juce::Graphics&, int, int, bool, bool)
{
    // All visuals come from the inner buttons.
}

void ToolModule::contentAreaChanged(const juce::Rectangle<int>&)
{
    juce::Component* const buttons[] = { &selectBtn, &panBtn, &splitToolBtn };
    layoutButtons(*this, buttons, 3, getLocalBounds());
}

void ToolModule::timerCallback()
{
    if (ChromeWindow::isAnyWindowBeingDragged())
        return;

    // Project the arrangement view's tool onto the three mutually-exclusive
    // toggles (control state = view state, not a local copy).
    const auto tool = queryTool ? queryTool() : ArrangementView::Tool::Normal;
    selectBtn.setToggleState(tool == ArrangementView::Tool::Normal, juce::dontSendNotification);
    panBtn.setToggleState(tool == ArrangementView::Tool::Roam, juce::dontSendNotification);
    splitToolBtn.setToggleState(tool == ArrangementView::Tool::Split, juce::dontSendNotification);
}

//==============================================================================
// ClipProcessModule

ClipProcessModule::ClipProcessModule(int itemId,
                                     std::function<int()> querySelectionCount_,
                                     std::function<bool()> queryPrimaryReversed_,
                                     std::function<bool()> queryCanCrossfade_,
                                     std::function<void()> onNormalize,
                                     std::function<void()> onToggleReverse,
                                     std::function<void()> onStretch,
                                     std::function<void()> onPitchShift,
                                     std::function<void()> onCrossfade)
    : juce::ToolbarItemComponent(itemId, juce::translate("Clip Process"), false),
      querySelectionCount(std::move(querySelectionCount_)),
      queryPrimaryReversed(std::move(queryPrimaryReversed_)),
      queryCanCrossfade(std::move(queryCanCrossfade_))
{
    normalizeBtn.setTooltip(juce::translate("Normalize..."));
    reverseBtn.setTooltip(juce::translate("Reverse"));
    stretchBtn.setTooltip(juce::translate("Time Stretch..."));
    pitchBtn.setTooltip(juce::translate("Pitch Shift..."));
    crossfadeBtn.setTooltip(juce::translate("Create Crossfade"));

    normalizeBtn.onClick = std::move(onNormalize);
    reverseBtn.onClick = std::move(onToggleReverse);
    stretchBtn.onClick = std::move(onStretch);
    pitchBtn.onClick = std::move(onPitchShift);
    crossfadeBtn.onClick = std::move(onCrossfade);

    addAndMakeVisible(normalizeBtn);
    addAndMakeVisible(reverseBtn);
    addAndMakeVisible(stretchBtn);
    addAndMakeVisible(pitchBtn);
    addAndMakeVisible(crossfadeBtn);

    startTimerHz(30);
}

ClipProcessModule::~ClipProcessModule() { stopTimer(); }

bool ClipProcessModule::getToolbarItemSizes(int, bool, int& preferredSize, int& minSize, int& maxSize)
{
    preferredSize = processModuleWidth;
    minSize = processModuleWidth;
    maxSize = processModuleWidth;
    return true;
}

void ClipProcessModule::paintButtonArea(juce::Graphics&, int, int, bool, bool)
{
    // All visuals come from the inner buttons.
}

void ClipProcessModule::contentAreaChanged(const juce::Rectangle<int>&)
{
    juce::Component* const buttons[] = { &normalizeBtn, &reverseBtn, &stretchBtn,
                                         &pitchBtn, &crossfadeBtn };
    layoutButtons(*this, buttons, 5, getLocalBounds());
}

void ClipProcessModule::timerCallback()
{
    if (ChromeWindow::isAnyWindowBeingDragged())
        return;

    const bool hasSelection = querySelectionCount && querySelectionCount() > 0;
    normalizeBtn.setEnabled(hasSelection);
    reverseBtn.setEnabled(hasSelection);
    stretchBtn.setEnabled(hasSelection);
    pitchBtn.setEnabled(hasSelection);
    crossfadeBtn.setEnabled(queryCanCrossfade && queryCanCrossfade());
    if (queryPrimaryReversed)
        reverseBtn.setToggleState(queryPrimaryReversed(), juce::dontSendNotification);
}
