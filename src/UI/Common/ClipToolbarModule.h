#pragma once
#include <JuceHeader.h>
#include "../UiHelpers.h"
#include "../Arrangement/ArrangementView.h"
#include <functional>

// Icon button shared by the clip toolbar modules: a 24×24 square with the
// clip-operation glyph (UiHelpers::clipToolIconPath) stroked on a rounded
// surface. Colours follow the Follow button convention (UiDesign.md §6.8):
// surface off / accent on, hover/press intermediates; disabled = tertiary
// icon on surface.
class ClipIconButton : public juce::Button
{
public:
    ClipIconButton(UiHelpers::ClipToolIcon icon, const juce::String& tooltip)
        : juce::Button(tooltip), icon(icon)
    {
        setTooltip(tooltip);
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        auto bounds = getLocalBounds().reduced(2);
        const auto base = getToggleState() ? MixotypeLookAndFeel::accentColour
                         : down ? MixotypeLookAndFeel::activeColour
                         : highlighted ? MixotypeLookAndFeel::hoverColour
                                      : MixotypeLookAndFeel::surfaceColour;
        g.setColour(base);
        g.fillRoundedRectangle(bounds.toFloat(), MixotypeLookAndFeel::cornerRadius);
        g.setColour(getToggleState() ? MixotypeLookAndFeel::accentColour
                                     : MixotypeLookAndFeel::borderColour);
        g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f),
                               MixotypeLookAndFeel::cornerRadius, 1.0f);

        if (!isEnabled())
        {
            // Disabled: tertiary glyph on the plain surface (no fill tint).
            UiHelpers::drawClipToolIcon(g, bounds.toFloat().reduced(3), icon,
                                        MixotypeLookAndFeel::textTertiary.withAlpha(0.6f));
            return;
        }

        const auto iconColour = getToggleState() ? MixotypeLookAndFeel::textOnAccent()
                                                 : MixotypeLookAndFeel::textSecondary;
        UiHelpers::drawClipToolIcon(g, bounds.toFloat().reduced(3), icon, iconColour);
    }

private:
    UiHelpers::ClipToolIcon icon;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipIconButton)
};

// Clip edit toolbar module (UiDesign.md §6.8): split / copy / cut / paste /
// delete / mute — the arrangement's clipboard and selection operations on
// icon buttons. The module is a ToolbarItemComponent (not a button itself);
// drag-reorder / show-hide come from the standard JUCE toolbar mechanism.
// A 30 Hz Timer projects the selection / clipboard state onto the buttons'
// enable flags and the mute toggle (control state = engine/view state, not
// a local copy).
class ClipEditModule : public juce::ToolbarItemComponent,
                       public juce::Timer
{
public:
    ClipEditModule(int itemId,
                   std::function<int()> querySelectionCount,
                   std::function<bool()> queryPrimaryMuted,
                   std::function<void()> onSplit,
                   std::function<void()> onToggleMuted);
    ~ClipEditModule() override;

    bool getToolbarItemSizes(int toolbarThickness, bool isToolbarVertical,
                             int& preferredSize, int& minSize, int& maxSize) override;
    void paintButtonArea(juce::Graphics& g, int width, int height,
                         bool isMouseOver, bool isMouseDown) override;
    void contentAreaChanged(const juce::Rectangle<int>& newBounds) override;
    void timerCallback() override;

private:
    std::function<int()> querySelectionCount;
    std::function<bool()> queryPrimaryMuted;

    ClipIconButton splitBtn{UiHelpers::ClipToolIcon::Split, {}};
    ClipIconButton muteBtn{UiHelpers::ClipToolIcon::Mute, {}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipEditModule)
};

// Mouse tool module (UiDesign.md §6.8): Normal / Roam / Split — three
// mutually-exclusive toggle buttons. The active tool is a 30 Hz projection
// of the arrangement view's tool state; clicking forwards the tool change
// to MainContent.
class ToolModule : public juce::ToolbarItemComponent,
                   public juce::Timer
{
public:
    ToolModule(int itemId,
               std::function<void(ArrangementView::Tool)> onToolChanged,
               std::function<ArrangementView::Tool()> queryTool);
    ~ToolModule() override;

    bool getToolbarItemSizes(int toolbarThickness, bool isToolbarVertical,
                             int& preferredSize, int& minSize, int& maxSize) override;
    void paintButtonArea(juce::Graphics& g, int width, int height,
                         bool isMouseOver, bool isMouseDown) override;
    void contentAreaChanged(const juce::Rectangle<int>& newBounds) override;
    void timerCallback() override;

private:
    std::function<void(ArrangementView::Tool)> onToolChanged;
    std::function<ArrangementView::Tool()> queryTool;

    // The Split tool reuses the scissors glyph (the DAW convention for the
    // split tool).
    ClipIconButton selectBtn{UiHelpers::ClipToolIcon::Select, {}};
    ClipIconButton panBtn{UiHelpers::ClipToolIcon::Pan, {}};
    ClipIconButton splitToolBtn{UiHelpers::ClipToolIcon::Cut, {}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ToolModule)
};

// Clip process toolbar module (UiDesign.md §6.8): normalize / reverse /
// time-stretch / pitch-shift / crossfade — the offline content-processing
// operations. Reverse is a toggle (projecting the primary selection's
// reversed state); the parameter-carrying operations open the value editor
// (wired by MainContent through the callbacks).
class ClipProcessModule : public juce::ToolbarItemComponent,
                          public juce::Timer
{
public:
    ClipProcessModule(int itemId,
                      std::function<int()> querySelectionCount,
                      std::function<bool()> queryPrimaryReversed,
                      std::function<bool()> queryCanCrossfade,
                      std::function<void()> onNormalize,
                      std::function<void()> onToggleReverse,
                      std::function<void()> onStretch,
                      std::function<void()> onPitchShift,
                      std::function<void()> onCrossfade);
    ~ClipProcessModule() override;

    bool getToolbarItemSizes(int toolbarThickness, bool isToolbarVertical,
                             int& preferredSize, int& minSize, int& maxSize) override;
    void paintButtonArea(juce::Graphics& g, int width, int height,
                         bool isMouseOver, bool isMouseDown) override;
    void contentAreaChanged(const juce::Rectangle<int>& newBounds) override;
    void timerCallback() override;

private:
    std::function<int()> querySelectionCount;
    std::function<bool()> queryPrimaryReversed;
    std::function<bool()> queryCanCrossfade;

    ClipIconButton normalizeBtn{UiHelpers::ClipToolIcon::Normalize, {}};
    ClipIconButton reverseBtn{UiHelpers::ClipToolIcon::Reverse, {}};
    ClipIconButton stretchBtn{UiHelpers::ClipToolIcon::Stretch, {}};
    ClipIconButton pitchBtn{UiHelpers::ClipToolIcon::PitchShift, {}};
    ClipIconButton crossfadeBtn{UiHelpers::ClipToolIcon::Crossfade, {}};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipProcessModule)
};
