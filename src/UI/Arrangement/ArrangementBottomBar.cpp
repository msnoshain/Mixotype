#include "ArrangementBottomBar.h"
#include "ArrangementView.h"
#include "../Windows/ChromeWindow.h"
#include <algorithm>

ArrangementBottomBar::ArrangementBottomBar(Engine& e, ProjectManager& pm,
                                           ArrangementView& av)
    : engine(e), projectManager(pm), arrangementView(av)
{
    startTimerHz(30);
    // The arrangement view drives this bar: it keeps the scroll/zoom state
    // and listens to the scrollbar for user drags.
    arrangementView.setBottomBar(*this);

    addAndMakeVisible(hScrollBar);
    hScrollBar.addListener(&arrangementView);
    // Visibility is managed explicitly by the arrangement view
    // (updateScrollbars); otherwise the built-in auto-hide hides the bar
    // whenever the content fits the view.
    hScrollBar.setAutoHide(false);

    // Timeline zoom strip (bottom): samples per pixel, log-skewed so low
    // values get resolution; synced back on the timer from wheel zooming.
    zoomSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    zoomSlider.setRange(ArrangementView::minSamplesPerPixel,
                        juce::jmax(ArrangementView::minSamplesPerPixel,
                                   arrangementView.getMaxZoomSpp()),
                        1.0);
    zoomSlider.setSkewFactorFromMidPoint(3200.0);
    zoomSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    zoomSlider.setValue(arrangementView.getSamplesPerPixel(), juce::dontSendNotification);
    zoomSlider.onDragStart = [this] { zoomSliderDragging = true; };
    zoomSlider.onValueChange = [this] { arrangementView.setSamplesPerPixel(zoomSlider.getValue()); };
    zoomSlider.onDragEnd = [this] { zoomSliderDragging = false; };
    addAndMakeVisible(zoomSlider);

    // Track-height preset dropdown (next to the M/S buttons, where the strip
    // used to start): absolute preset heights, clearing per-track border
    // adjustments (UiDesign.md §6.5).
    heightPresetCombo.addItem(juce::translate("Min"), 1);
    heightPresetCombo.addItem(juce::translate("Small"), 2);
    heightPresetCombo.addItem(juce::translate("Medium"), 3);
    heightPresetCombo.addItem(juce::translate("Large"), 4);
    heightPresetCombo.addItem(juce::translate("Max"), 5);
    heightPresetCombo.setSelectedId(
        ArrangementView::nearestHeightPresetId(arrangementView.getLaneHeight()),
        juce::dontSendNotification);
    heightPresetCombo.onChange = [this]
    {
        const int id = heightPresetCombo.getSelectedId();
        if (id >= 1 && id <= 5)
            arrangementView.applyHeightPreset(id - 1);
    };
    heightPresetCombo.setTooltip(juce::translate("Track height preset"));
    addAndMakeVisible(heightPresetCombo);

    // Global M — mute master switch (mainstream DAW convention): it does not
    // mute every track. While tracks are muted, the first click remembers
    // the muted set and clears them (mute suspended — everything becomes
    // audible); the next click restores the remembered set. One click = one
    // undo action.
    muteAllBtn.setClickingTogglesState(true);
    muteAllBtn.onClick = [this]
    {
        const auto tracks = engine.getAllTracks();
        // Capture the tracks currently muted; a manual mute added while the
        // mute is suspended replaces the memory.
        std::vector<int> active;
        for (auto* t : tracks)
            if (t->isMuted())
                active.push_back(t->getId());
        ProjectManager::UndoScope scope(projectManager);
        if (!active.empty())
        {
            muteMemory = std::move(active);
            for (int id : muteMemory)
                if (auto* t = engine.getTrack(id))
                    t->setMute(false);
        }
        else if (!muteMemory.empty())
        {
            // Restore the suspended set (deleted tracks are pruned and drop
            // out of the memory).
            for (auto it = muteMemory.begin(); it != muteMemory.end();)
            {
                auto* t = engine.getTrack(*it);
                if (t == nullptr)
                    it = muteMemory.erase(it);
                else
                {
                    t->setMute(true);
                    ++it;
                }
            }
        }
    };
    muteAllBtn.setTooltip(juce::translate("Mute master switch"));
    addAndMakeVisible(muteAllBtn);

    // Global S — solo master switch (mainstream DAW convention): it does not
    // solo every track. While tracks are soloed, the first click remembers
    // the soloed set and clears them (solo suspended — the whole mix becomes
    // audible); the next click restores the remembered set. One click = one
    // undo action.
    soloAllBtn.setClickingTogglesState(true);
    soloAllBtn.onClick = [this]
    {
        const auto tracks = engine.getAllTracks();
        // Capture the tracks currently in solo (effective solo, the same
        // state the per-track S buttons display); a manual solo added while
        // the solo is suspended replaces the memory.
        std::vector<int> active;
        for (auto* t : tracks)
            if (t->isEffectivelySoloed())
                active.push_back(t->getId());
        ProjectManager::UndoScope scope(projectManager);
        if (!active.empty())
        {
            soloMemory = std::move(active);
            for (int id : soloMemory)
                if (auto* t = engine.getTrack(id))
                    t->setSolo(false);
        }
        else if (!soloMemory.empty())
        {
            // Restore the suspended set (deleted tracks are pruned and drop
            // out of the memory).
            for (auto it = soloMemory.begin(); it != soloMemory.end();)
            {
                auto* t = engine.getTrack(*it);
                if (t == nullptr)
                    it = soloMemory.erase(it);
                else
                {
                    t->setSolo(true);
                    ++it;
                }
            }
        }
    };
    soloAllBtn.setTooltip(juce::translate("Solo master switch"));
    addAndMakeVisible(soloAllBtn);
}

ArrangementBottomBar::~ArrangementBottomBar() { stopTimer(); }

void ArrangementBottomBar::refreshTexts()
{
    muteAllBtn.setTooltip(juce::translate("Mute master switch"));
    soloAllBtn.setTooltip(juce::translate("Solo master switch"));

    // The height-preset combo's items are added once in the constructor, so
    // a language switch must rebuild them (clear() drops the selection; the
    // 30 Hz timer re-asserts it from the arrangement view).
    const int presetId = heightPresetCombo.getSelectedId();
    heightPresetCombo.clear(juce::dontSendNotification);
    heightPresetCombo.addItem(juce::translate("Min"), 1);
    heightPresetCombo.addItem(juce::translate("Small"), 2);
    heightPresetCombo.addItem(juce::translate("Medium"), 3);
    heightPresetCombo.addItem(juce::translate("Large"), 4);
    heightPresetCombo.addItem(juce::translate("Max"), 5);
    heightPresetCombo.setSelectedId(presetId, juce::dontSendNotification);
}

//==============================================================================

void ArrangementBottomBar::paint(juce::Graphics& g)
{
    // Bottom zoom strip (UiDesign.md §8.1): panel background + 1px divider
    // at the top, spanning the full window width.
    g.setColour(MixotypeLookAndFeel::panelColour);
    g.fillRect(getLocalBounds());
    g.setColour(MixotypeLookAndFeel::dividerColour);
    g.fillRect(0, 0, getWidth(), 1);
}

void ArrangementBottomBar::resized()
{
    // Global M/S buttons at the far left (over the track-header area), then
    // the track-height preset dropdown, the fixed-width timeline-zoom slider
    // and the horizontal scrollbar filling the remaining width
    // (UiDesign.md §6.5).
    const int y = (getHeight() - msBtnHeight) / 2;
    muteAllBtn.setBounds(MixotypeLookAndFeel::space2, y, msBtnWidth, msBtnHeight);
    soloAllBtn.setBounds(MixotypeLookAndFeel::space2 + msBtnWidth + MixotypeLookAndFeel::space2,
                         y, msBtnWidth, msBtnHeight);
    const int msGroupWidth = MixotypeLookAndFeel::space2 + msBtnWidth
                             + MixotypeLookAndFeel::space2 + msBtnWidth
                             + MixotypeLookAndFeel::space2;
    heightPresetCombo.setBounds(msGroupWidth,
                                (getHeight() - heightPresetComboHeight) / 2,
                                heightPresetComboWidth, heightPresetComboHeight);
    zoomSlider.setBounds(msGroupWidth + heightPresetComboWidth, 0,
                         zoomSliderWidth, getHeight());
    hScrollBar.setBounds(msGroupWidth + heightPresetComboWidth + zoomSliderWidth,
                         (getHeight() - MixotypeLookAndFeel::scrollbarThickness) / 2,
                         juce::jmax(0, getWidth() - msGroupWidth - heightPresetComboWidth
                                          - zoomSliderWidth),
                         MixotypeLookAndFeel::scrollbarThickness);
}

void ArrangementBottomBar::timerCallback()
{
    // Skip the per-tick sync while a window drag runs in the message loop
    // (same guard as the arrangement view's timer: this tick work is what
    // made OS-driven window drags stutter).
    if (ChromeWindow::isAnyWindowBeingDragged())
        return;

    syncFromEngine();
}

void ArrangementBottomBar::syncFromEngine()
{
    // Zoom slider: mirrors wheel/menu zooming (skip while the user drags).
    // The slider's range is dynamic: 0 = sample level, 100% = the project
    // duration fills the viewport (the arrangement view recomputes the
    // ceiling on its own 30 Hz tick). The skew midpoint stays inside the
    // range (a fixed 3200 would sit outside a short project's range and trip
    // NormalisableRange's debug assertions).
    if (!zoomSliderDragging)
    {
        zoomSlider.setRange(ArrangementView::minSamplesPerPixel,
                            juce::jmax(ArrangementView::minSamplesPerPixel,
                                       arrangementView.getMaxZoomSpp()),
                            1.0);
        zoomSlider.setSkewFactorFromMidPoint(
            juce::jmin(3200.0, arrangementView.getMaxZoomSpp() * 0.5));
        zoomSlider.setValue(arrangementView.getSamplesPerPixel(), juce::dontSendNotification);
    }
    // The preset dropdown follows the base height (nearest preset) so it
    // never shows a stale selection after wheel/slider zooming.
    const int presetId = ArrangementView::nearestHeightPresetId(arrangementView.getLaneHeight());
    if (heightPresetCombo.getSelectedId() != presetId)
        heightPresetCombo.setSelectedId(presetId, juce::dontSendNotification);

    // Global M/S lit state — a projection of the engine (like the per-track
    // buttons; RPC/automation changes land here on the next tick): lit while
    // any track is muted / effectively soloed — the master switch is "on"
    // while the state is in effect, off while it is suspended.
    const auto tracks = engine.getAllTracks();
    const bool anyMuted = std::any_of(tracks.begin(), tracks.end(),
                                      [](const Track* t) { return t->isMuted(); });
    muteAllBtn.setToggleState(anyMuted, juce::dontSendNotification);
    const bool anySoloed = std::any_of(tracks.begin(), tracks.end(),
                                       [](const Track* t) { return t->isEffectivelySoloed(); });
    soloAllBtn.setToggleState(anySoloed, juce::dontSendNotification);
}
