#pragma once
#include <JuceHeader.h>
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"
#include "../RenameOverlay.h"
#include <functional>

class AutomationDeleteWindow;
class ArrangementView;

// The track list on the left of the arrangement view: one row per track with
// a colour bar (click to pick), a three-line header (track name, M/S buttons,
// automation curve combo + add button), Right-clicking the list background
// pops the add-track menu (Audio / Group); right-clicking a row pops the
// track menu (delete track / delete automation curves). Clicking a row
// selects the track (synced with the arrangement view via onTrackSelected).
// The M/S buttons are projections of the engine state (synced at 30 Hz), the
// same track mute/solo the mixer strips operate on.
//
// The rows are laid out as a frozen column ("floating header"): each row is
// exactly as tall as the corresponding lane in the arrangement view and
// scrolls vertically in sync with it, while horizontal timeline scrolling
// never moves this panel.
class TrackPanel : public juce::Component,
                   public juce::Timer
{
public:
    TrackPanel(Engine& engine, ProjectManager& projectManager);
    ~TrackPanel() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void timerCallback() override;

    // Pops the multi-select "delete automation curves" window for a track.
    // Replaces any window already open for the same track.
    void showAutomationDeleteWindow(int trackId);

    // The arrangement view supplies the lane height / vertical scroll the
    // rows align to. Called once by MainContent after construction.
    void setArrangementView(ArrangementView* view) { arrangementView = view; }

    // Highlights the row for this track (selection synced from outside).
    void setSelectedTrack(int trackId) { selectedTrackId = trackId; repaint(); repaintRows(); }
    int getSelectedTrackId() const { return selectedTrackId; }

    // Re-renders the rows. They live in a buffered container (rowsHost),
    // whose off-screen image is not invalidated by this component's
    // repaint(), so row content changes (colour, selection) need this.
    void repaintRows() { rowsHost.repaint(); }

    // Fired when the user clicks a row (wired to the arrangement view).
    std::function<void(int)> onTrackSelected;

private:
    Engine& engine;
    ProjectManager& projectManager;
    int selectedTrackId = -1;

    ArrangementView* arrangementView = nullptr;
    double cachedLaneHeight = -1.0;     // last layout values; -1 forces the
    double cachedVerticalScroll = -1.0; //   first layout
    void layoutRows();

    // Holds the track rows below the header; buffered so rows that scroll
    // out of it (above into the header or below the panel) are clipped.
    juce::Component rowsHost;

    class TrackRow : public juce::Component
    {
    public:
        TrackRow(int trackId, TrackPanel& owner);
        ~TrackRow() override;
        void paint(juce::Graphics& g) override;
        void resized() override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDoubleClick(const juce::MouseEvent& e) override;

        int trackId;

        // Refreshes the automation combo / M-S buttons from the track
        // (enabled/selected params, mute/solo); called by the panel's 30 Hz
        // timer so the buttons are projections of the engine state, not
        // independent copies.
        void syncFromTrack();

    private:
        TrackPanel& owner;
        Track* getTrack() const;
        // Deletes the underlying track (undoable); used by the row's
        // right-click menu.
        void deleteTrack();
        juce::Label nameLabel;
        juce::ToggleButton muteBtn{"M"};
        juce::ToggleButton soloBtn{"S"};
        juce::ComboBox automationCombo;
        juce::TextButton addAutomationBtn{"+"};
        RenameOverlay renameOverlay;

        // Width of the "+" add-automation button in the bottom strip: a 15px
        // "+" glyph + padding fits in 24px (the former "Add Automation"
        // button, 140px, was replaced by the compact "+" per UI_DESIGN.md
        // §6.4).
        static constexpr int addBtnWidth = 24;

        // M/S toggle width (height fills the 24px row): matches the mixer
        // strip buttons (UI_DESIGN.md §5.2, 32×24).
        static constexpr int msBtnWidth = 32;

        // Last combo item set (enabled params) and last selection synced to
        // the track. Rebuild / re-sync only on change (see syncFromTrack).
        std::vector<juce::String> cachedParams;
        juce::String lastSyncedSelection;

        void comboChanged();
        void showParamPicker();
        void startRename();

        // Row layout / hit-test geometry (must stay in step): the visible
        // colour bar is 8px wide (UI_DESIGN.md §6.4; doubled from 4px per
        // user request), but the clickable "colour zone" (and the space
        // resized() reserves for it) is 20px.
        static constexpr int colourBarWidth = 8;
        static constexpr int colourBarHitZone = 20;
    };

    std::vector<std::unique_ptr<TrackRow>> rows;
    // The multi-select automation-curve deletion dialog (owned here so it
    // outlives any single row).
    std::unique_ptr<AutomationDeleteWindow> automationDeleteWindow;

    void rebuildRows();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackPanel)
};
