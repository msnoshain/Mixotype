#pragma once
#include <JuceHeader.h>
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"
#include "../MixotypeLookAndFeel.h"
#include "../UiHelpers.h"

class ArrangementView;

// The arrangement view's bottom strip, spanning the full window width (under
// the track panel, the arrangement view and the plugin browser — UiDesign.md
// §6.5): the global M/S buttons over the track-header area, the track-height
// preset dropdown, the timeline zoom slider and the horizontal scrollbar.
//
// The strip used to live inside the arrangement view (starting at its left
// edge); it is a top-level component of MainContent so the strip reaches the
// window's left edge, like the bottom timeline bar of mainstream DAWs.
//
// Ownership split with ArrangementView:
//   - This bar owns the controls + their 30 Hz projection (zoom slider /
//     preset dropdown follow wheel/menu zooming; the M/S buttons are a
//     projection of every track's mute/solo).
//   - The arrangement view owns the scroll/zoom STATE: it listens to this
//     bar's scrollbar (user drags), writes its ranges/positions
//     (updateScrollbars / setHScroll) and applies the zoom/preset actions
//     (setSamplesPerPixel / applyHeightPreset). The bar's constructor
//     attaches itself to the view (setBottomBar).
class ArrangementBottomBar : public juce::Component,
                             public juce::Timer,
                             public TextRefreshable
{
public:
    ArrangementBottomBar(Engine& engine, ProjectManager& projectManager,
                         ArrangementView& arrangementView);
    ~ArrangementBottomBar() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void timerCallback() override;

    // TextRefreshable: re-applies the height-preset combo items and the M/S
    // tooltips (the combo selection is restored).
    void refreshTexts() override;

    // The timeline scrollbar, driven by the arrangement view (ranges and
    // positions are computed there; the view listens to it for user drags).
    juce::ScrollBar& getHScrollBar() { return hScrollBar; }

private:
    Engine& engine;
    ProjectManager& projectManager;
    ArrangementView& arrangementView;

    juce::ScrollBar hScrollBar{false};
    juce::Slider zoomSlider;
    juce::ComboBox heightPresetCombo;
    // Global M/S — master switches (UiDesign.md §6.5): neither button pushes
    // every track into a state. While tracks are muted/soloed, the first
    // click remembers the affected set and clears them (state suspended);
    // the next click restores the remembered set. Lit while any track is
    // muted / effectively soloed.
    juce::ToggleButton muteAllBtn{"M"};
    juce::ToggleButton soloAllBtn{"S"};
    bool zoomSliderDragging = false;
    // The muted/soloed track sets captured when the master switches
    // suspended the state; restored by the next click (pruned of deleted
    // tracks).
    std::vector<int> muteMemory;
    std::vector<int> soloMemory;

    // 30 Hz projection of the engine / view state into the controls (the
    // strip is a projection, not an independent copy — Agents.md §2.4).
    void syncFromEngine();

    // Strip layout (UiDesign.md §6.5): M/S buttons over the track-header
    // area, then the preset dropdown, the zoom slider, the scrollbar.
    static constexpr int msBtnWidth = 32;    // M/S toggle 32×24 (§5.2)
    static constexpr int msBtnHeight = 24;
    static constexpr int heightPresetComboWidth = 88;  // preset dropdown (§6.5)
    static constexpr int heightPresetComboHeight = 22; // ComboBox height (§5.3)
    static constexpr int zoomSliderWidth = 180;        // timeline zoom slider (§6.5)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ArrangementBottomBar)
};
