#pragma once
#include <JuceHeader.h>
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"
#include "../Arrangement/ArrangementView.h"
#include "../UiHelpers.h"
#include <functional>

// Timeline settings module (one of the modules loadable into the toolbar, registered with
// juce::Toolbar via ToolBarFactory): five control groups — Timebase (bars/time)
// + Time Sig (numerator/denominator) + Snap Precision + Snap Mode + Follow; layout spec
// see UiDesign.md §6.8.
//
// The module is a ToolbarItemComponent subclass with `isBeingUsedAsAButton = false` — as a
// whole it is not a button and does not respond to clicks; its inner controls interact on
// their own. Drag-reordering / per-module show-hide come from the standard JUCE toolbar
// mechanism (edit mode / ToolbarItemPalette customisation dialog).
// A 30Hz Timer polls the engine and arrangement-view state — the controls are projections
// of engine state (Agents.md §2.4).
class TimeAxisModule : public juce::ToolbarItemComponent,
                       public juce::Timer,
                       public TextRefreshable
{
public:
    // Follow toggle (playhead follows): square toggle button with a "→|" glyph (no text);
    // surface + secondary-colour icon when off; accent background + on-accent icon when on
    class FollowButton : public juce::ToggleButton
    {
    public:
        FollowButton() : juce::ToggleButton("Follow") {}

        void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    };

    // Multi-select snap-mode dropdown (UiDesign.md §6.8): the popup lists the
    // two snap targets (grid lines / audio-clip edges) with tick marks; a
    // click toggles that mode and re-opens the popup, so both can be switched
    // in one interaction (dismissal via outside click / Esc). The box shows
    // the enabled modes as its text. ComboBox::showPopup is overridden — the
    // stock single-select popup cannot represent multiple enabled items.
    class SnapModeCombo : public juce::ComboBox
    {
    public:
        enum ItemIds
        {
            gridItemId = 1,  // grid lines (bar/beat at the chosen precision)
            clipsItemId = 2, // audio-clip start/end edges
        };

        SnapModeCombo();

        // Enabled-mode state (the combo is the source of truth; the
        // arrangement view mirrors it via onModesChanged, like the snap
        // precision). Default both on — matching the arrangement view.
        bool gridEnabled = true;
        bool clipsEnabled = true;
        std::function<void(bool, bool)> onModesChanged;

        // Rebuilds the box text from the enabled modes (also called on a
        // language switch — the translated names have different lengths, and
        // the toolbar re-queries the module width).
        void refreshSummary();

        void showPopup() override;

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SnapModeCombo)
    };

    // itemId comes from ToolBarFactory's registry; callbacks are injected by MainContent
    // via the factory
    TimeAxisModule(int itemId, Engine& engine, ProjectManager& projectManager,
                   std::function<void(int)> onSnapChanged,
                   std::function<void(bool, bool)> onSnapModesChanged,
                   std::function<void(bool)> onFollowChanged,
                   std::function<bool()> queryFollowPlayhead,
                   std::function<void(ArrangementView::Timebase)> onTimebaseChanged,
                   std::function<ArrangementView::Timebase()> queryTimebase);
    ~TimeAxisModule() override;

    // ToolbarItemComponent (width = sum of the inner controls, fixed size)
    bool getToolbarItemSizes(int toolbarThickness, bool isToolbarVertical,
                             int& preferredSize, int& minSize, int& maxSize) override;
    void paintButtonArea(juce::Graphics& g, int width, int height,
                         bool isMouseOver, bool isMouseDown) override;
    void contentAreaChanged(const juce::Rectangle<int>& newBounds) override;

    // Timer: polls the engine time signature + follow state
    void timerCallback() override;

    // TextRefreshable: re-applies the label texts and the combo items (the
    // selection is restored; the 30 Hz sync re-asserts the engine-driven ones).
    void refreshTexts() override;

private:
    // Current total module width: fixed control widths + the labels' natural
    // widths (which follow the translated texts), so the module adapts to the
    // active language while staying left-aligned.
    int currentModuleWidth() const;
    // The snap-mode dropdown's width: follows its summary text (translated
    // mode names) + the arrow zone — same natural-width rule as the labels.
    int snapModeComboWidth() const;

    Engine& engine;
    ProjectManager& projectManager;
    std::function<void(int)> onSnapChanged;
    std::function<void(bool, bool)> onSnapModesChanged;
    std::function<void(bool)> onFollowChanged;
    std::function<bool()> queryFollowPlayhead;
    std::function<void(ArrangementView::Timebase)> onTimebaseChanged;
    std::function<ArrangementView::Timebase()> queryTimebase;

    // ---- timeline settings content ----
    juce::Label timebaseLabel{"Timebase"};
    juce::ComboBox timebaseCombo;
    juce::Label sigNumLabel{"Num"};
    juce::Label sigDenLabel{"Den"};
    juce::ComboBox sigNumCombo;
    juce::ComboBox sigDenCombo;
    juce::Label snapPrecisionLabel{"Snap Precision"};
    juce::ComboBox snapCombo;
    juce::Label snapModeLabel{"Snap Mode"};
    SnapModeCombo snapModeCombo;
    FollowButton followBtn;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimeAxisModule)
};
