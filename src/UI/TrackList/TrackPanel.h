#pragma once
#include <JuceHeader.h>
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"
#include "../MixotypeLookAndFeel.h"
#include "../RenameOverlay.h"
#include "../UiHelpers.h"
#include <functional>

class AutomationDeleteWindow;
class ArrangementView;

// The track list on the left of the arrangement view: one row per track with
// a colour bar (click to pick) and a progressive-disclosure header (the
// track name with its type icon always; the M/S buttons below 64px rows; the
// automation curve combo + add button below 96px rows — never overlapping,
// UiDesign.md §6.4).
// Right-clicking the list background pops the add-track menu (Audio / Group);
// right-clicking a row pops the track menu (delete track / delete automation
// curves). Clicking a row selects the track (synced with the arrangement
// view via onTrackClicked; Ctrl+click toggles it in the multi-track
// selection); dragging a row body vertically reorders the
// tracks (insertion line drawn over the rows, committed through
// Engine::moveTrack). Wheel events are forwarded to the arrangement view so
// the header scrolls/zooms like the lane area. The M/S buttons are
// projections of the engine state (synced at 30 Hz), the same track
// mute/solo the mixer strips operate on.
//
// The rows are laid out as a frozen column ("floating header"): each row is
// exactly as tall as the corresponding lane in the arrangement view (heights
// may differ per track — the border between two rows drags to resize the
// track above) and scrolls vertically in sync with it, while horizontal
// timeline scrolling never moves this panel.
class TrackPanel : public juce::Component,
                   public juce::Timer,
                   public TextRefreshable
{
public:
    TrackPanel(Engine& engine, ProjectManager& projectManager);
    ~TrackPanel() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void timerCallback() override;

    // TextRefreshable: the "TRACKS" header is drawn in paint().
    void refreshTexts() override;

    // The arrangement view supplies the lane height / vertical scroll the
    // rows align to. Called once by MainContent after construction.
    void setArrangementView(ArrangementView* view);

    // Highlights the rows of the selected tracks (selection synced from
    // outside; the arrangement view owns the selection, MainContent pushes it
    // here at 30 Hz). `selectedTrackId` stays the primary track (the last
    // clicked one).
    void setSelectedTrack(int trackId) { setSelectedTracks({ trackId }); }
    void setSelectedTracks(const std::vector<int>& ids);
    int getSelectedTrackId() const { return selectedTrackId; }
    const std::vector<int>& getSelectedTracks() const { return selectedTracks; }
    bool isTrackSelected(int trackId) const;

    // Re-renders the rows. They live in a buffered container (rowsHost),
    // whose off-screen image is not invalidated by this component's
    // repaint(), so row content changes (colour, selection) need this.
    void repaintRows() { rowsHost.repaint(); }

    // Fired when the user clicks a row (wired to the arrangement view):
    // `addToSelection` = Ctrl held (toggle the track in the multi-selection)
    // — the arrangement view computes the new selection.
    std::function<void(int trackId, bool addToSelection)> onTrackClicked;

private:
    Engine& engine;
    ProjectManager& projectManager;
    int selectedTrackId = -1;
    // Multi-track selection mirror (the arrangement view owns the
    // selection; MainContent pushes it here at 30 Hz). The rows read it in
    // paint; the row click handler computes toggles against it.
    std::vector<int> selectedTracks;

    ArrangementView* arrangementView = nullptr;
    // Last layout values: per-row effective lane heights (rows align to the
    // lanes, which may differ per track) and the vertical scroll; the timer
    // re-lays out when either changed. Empty cache forces the first layout.
    std::vector<double> cachedHeights;
    double cachedVerticalScroll = -1.0;
    void layoutRows();

    // Drag-to-reorder (a row's body drag past a small threshold, UiDesign.md
    // §6.4): the panel owns the state so paintOverChildren can draw the
    // insertion line over the rows; the dragged row reads it to dim itself.
    struct ReorderDrag
    {
        int trackId = -1;
        int startScreenY = 0; // drag origin (screen space): move threshold
        bool moved = false;
        int targetIndex = -1; // position in the user track order to move to
        int insertY = -1;     // insertion line y in panel-local space
    };
    std::unique_ptr<ReorderDrag> reorderDrag;

    // Recomputes the drag's target index / insertion line from a panel-local
    // y (the drag cursor). `draggedLane` is the dragged row's lane index —
    // it is excluded from the boundary math, so dropping on the row's own
    // slot reads as a no-op.
    void updateReorderTarget(int panelY, int draggedLane);
    // The lane under a panel-local y (the wheel-forwarding anchor; y maps
    // 1:1 onto the arrangement view's y, so this mirrors laneForY — the
    // header reads as lane 0, below the last lane as the last lane).
    int laneForPanelY(float y) const;

    // Holds the track rows below the header; buffered so rows that scroll
    // out of it (above into the header or below the panel) are clipped.
    juce::Component rowsHost;

    class TrackRow : public juce::Component, public TextRefreshable
    {
    public:
        TrackRow(int trackId, TrackPanel& owner);
        ~TrackRow() override;
        void paint(juce::Graphics& g) override;
        void resized() override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent& e) override;
        void mouseMove(const juce::MouseEvent& e) override;
        void mouseExit(const juce::MouseEvent& e) override;
        void mouseDoubleClick(const juce::MouseEvent& e) override;

        // TextRefreshable: re-applies the name placeholder and the automation
        // tooltips (the mode button refreshes itself).
        void refreshTexts() override;

        int trackId;
        // This row's index in the panel's rows (== the lane index in the
        // arrangement view, both in engine order); the row above owns the
        // track the top-edge border drag resizes.
        int rowIndex = -1;

        // Refreshes the automation combo / M-S buttons from the track
        // (enabled/selected params, mute/solo); called by the panel's 30 Hz
        // timer so the buttons are projections of the engine state, not
        // independent copies.
        void syncFromTrack();

    private:
        TrackPanel& owner;
        Track* getTrack() const;
        juce::Label nameLabel;
        // Track-type icon recessed-square rect inside the name row (set in
        // resized(), drawn in paint — UiDesign.md §7.5): the 24×24 background
        // square, with the 20px icon carved out of its centre.
        juce::Rectangle<int> typeIconArea;
        juce::ToggleButton muteBtn{"M"};
        juce::ToggleButton soloBtn{"S"};
        // Working-mode toggle (mono/stereo) next to M/S, same size; only
        // audio tracks carry one (UiHelpers::TrackModeButton, UiDesign.md
        // §6.4).
        UiHelpers::TrackModeButton modeBtn;
        juce::ComboBox automationCombo;
        juce::TextButton addAutomationBtn{"+"};
        RenameOverlay renameOverlay;

        // Width of the "+" add-automation button in the bottom strip: a 15px
        // "+" glyph + padding fits in 24px (compact "+" design, UiDesign.md
        // §6.4).
        static constexpr int addBtnWidth = 24;

        // M/S toggle width (height fills the 24px row): matches the mixer
        // strip buttons (UiDesign.md §5.2, 32×24). The mode toggle shares it.
        static constexpr int msBtnWidth = 32;

        // Progressive-disclosure layout (UiDesign.md §6.4): the controls
        // stack at the top of the row — name row, 24px M/S row, 24px
        // automation combo row with 8px gaps. The track name never hides; the
        // automation combo row disappears below 100px and the M/S row below
        // 68px, so the widgets can never overlap. The minimum row height is
        // the name row itself.
        static constexpr int nameTextHeight = 24;   // the track name text box
        static constexpr int nameRowHeight = nameTextHeight + 3 * MixotypeLookAndFeel::space1; // 36: 12px top margin + text box (UiDesign.md §6.4)
        static constexpr int msRowHeight = 24;
        static constexpr int comboRowHeight = 24;
        static constexpr int minMSHeight = nameRowHeight + MixotypeLookAndFeel::space2
                                           + msRowHeight;
        static constexpr int minFullHeight = minMSHeight + MixotypeLookAndFeel::space2
                                             + comboRowHeight;

        // Track-type icon in the name row (UiDesign.md §7.5): a 20px glyph on
        // a 24×24 rounded recessed square (the height of the name text box,
        // so the icon and the name share the same vertical centre line); the
        // stroke scales with the size (2/24 of the source SVG canvas).
        static constexpr int typeIconSize = 20;
        static constexpr int typeIconBackgroundSize = nameTextHeight;

        // Border-drag grab zone at the row's top/bottom edge (4px, the same
        // transparent cursor-only affordance as the panel-width handles):
        // dragging the bottom edge resizes THIS track, the top edge the
        // track above (UiDesign.md §6.4).
        static constexpr int resizeZone = 4;

        // Active border drag (track height resize). The height follows the
        // mouse in SCREEN space: the rows below shift while the border is
        // dragged, so the row's local y moves under the cursor. When the
        // resized track is part of a multi-selection, every selected track
        // stores its start height and follows the same delta (UiDesign.md
        // §6.4 multi-track border drag).
        struct ResizeDrag
        {
            std::vector<std::pair<int, double>> startHeights;
            int startScreenY = 0;
        };
        std::unique_ptr<ResizeDrag> resizeDrag;

        // Last combo item set (enabled params) and last selection synced to
        // the track. Rebuild / re-sync only on change (see syncFromTrack).
        std::vector<juce::String> cachedParams;
        juce::String lastSyncedSelection;

        void comboChanged();
        void showParamPicker();
        void startRename();

        // Row layout / hit-test geometry (must stay in step): the visible
        // colour bar is 8px wide (UiDesign.md §6.4; doubled from 4px per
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
