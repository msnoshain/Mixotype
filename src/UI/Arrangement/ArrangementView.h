#pragma once
#include <JuceHeader.h>
#include "../../Audio/Engine.h"
#include "../../Audio/AutomationSystem.h"
#include "../../App/ProjectManager.h"
#include "../MixotypeLookAndFeel.h"
#include "../RenameOverlay.h"
#include "../UiHelpers.h"
#include "../../Utils/GainConversions.h"
#include "../../Utils/ClipPeaks.h"
#include <functional>
#include <limits>
#include <optional>
#include <unordered_map>

class ArrangementBottomBar;

// The arrangement view: one lane per track showing clip rectangles with
// waveform thumbnails, the automation envelope for the selected parameter,
// a time ruler (bar/beat or seconds) and a moving playhead.
//
// Editing features:
//   - Zoom: Ctrl+wheel = horizontal zoom around the mouse; Ctrl+Shift+wheel =
//     track height zoom; plain wheel = vertical scroll; Shift+wheel = pan.
//   - Ruler: click = seek, drag = select loop region, drag an existing
//     region's boundary line = resize that edge (snapped), right-click = clear loop.
//   - Clips: click to select, drag to move, drag edges to trim, right-click
//     for a context menu (delete / duplicate / gain / fades), Delete to remove.
//   - Automation: double-click near the curve to add a point, drag to move
//     (a floating readout follows the point while dragging; dragging cannot
//     reorder points — the time stays between the neighbours), right-click a
//     point to type its value (overlay text box, Enter/focus loss commits),
//     Delete/Backspace removes the hovered point.
//   - OS file drag & drop drops skeleton clips into the lane under the
//     cursor immediately (loading icon; audio loads in the background, one
//     file at a time); a new track (named after the file) is created when
//     dropping on an area without a lane, and multiple files continue down
//     the track order (creating tracks as needed).
class ArrangementView : public juce::Component,
                        public juce::Timer,
                        public juce::FileDragAndDropTarget,
                        public juce::ScrollBar::Listener,
                        public TextRefreshable
{
public:
    ArrangementView(Engine& engine, ProjectManager& projectManager);
    ~ArrangementView() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void timerCallback() override;

    // TextRefreshable: the "Height" lane strip label is drawn in paint().
    void refreshTexts() override;

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;

    // ScrollBar::Listener
    void scrollBarMoved(juce::ScrollBar* bar, double newRangeStart) override;

    // FileDragAndDropTarget
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    int getSelectedTrackId() const { return selectedTrackId; }
    // The ordered multi-track selection (last element = the primary track,
    // getSelectedTrackId); empty when nothing is selected. The view owns the
    // selection (UiDesign.md §8.2) — the track panel and mixer mirror it at
    // 30 Hz via MainContent.
    const std::vector<int>& getSelectedTracks() const { return selectedTracks; }
    // Replaces the selection with a single track and scrolls its lane into
    // view when it is out of the vertical viewport (UiDesign.md §6.5).
    void selectTrack(int trackId);
    // The one entry point for track selection changes, from the lanes, the
    // track list rows and the mixer strips: plain click replaces the
    // selection with `trackId`, Ctrl+click (`add`) toggles it in/out of the
    // multi-selection. Scrolling the clicked lane into view only happens
    // when the track ends up selected.
    void clickTrack(int trackId, bool add);

    // Snap grid: note divisor. 16 = 1/16 note, 8 = 1/8, 4 = 1/4, 2 = 1/2,
    // 1 = whole bar. 0 = off is kept only as a defensive value — the toolbar
    // no longer offers it (snapping off is now "no snap mode enabled").
    void setSnap(int noteDivisor) { snapDivisor = juce::jlimit(0, 16, noteDivisor); repaint(); }

    // Snap modes (toolbar's multi-select dropdown, UiDesign.md §6.8): Grid =
    // snap to bar/beat lines at the current precision, Clips = snap to audio
    // clip start/end edges within the pixel tolerance. Both on by default
    // (the toolbar defaults match); both off = snapping disabled.
    void setSnapModes(bool grid, bool clips)
    {
        snapModeGrid = grid;
        snapModeClips = clips;
        repaint();
    }

    // Mouse tool (UiDesign.md §6.8): Normal = the default interactions
    // (select / drag / marquee / context menus); Roam = drag the view in 2D,
    // clips are NOT interactive; Split = a left-click on a clip splits it at
    // the click (snapped). View-local state, not persisted.
    enum class Tool { Normal, Roam, Split };
    void setTool(Tool t)
    {
        tool = t;
        // Leaving the Split tool hides its preview line (stale positions
        // would otherwise linger until the next mouseMove).
        if (t != Tool::Split)
            splitPreviewSample = -1;
        repaint();
    }
    Tool getTool() const { return tool; }

    // Ruler timebase: bars (bar numbers + beat ticks) or time (mm:ss ticks).
    // Fixed by the toolbar's Timebase dropdown (TimeAxisModule) — the ruler
    // never auto-switches with the zoom level.
    enum class Timebase { Bars, Time };
    void setTimebase(Timebase tb) { timebase = tb; repaint(); }
    Timebase getTimebase() const { return timebase; }

    void zoomToFit();
    void zoomHorizontal(double factor);

    // Bottom-strip controls live in ArrangementBottomBar (a full-width
    // component owned by MainContent); the view keeps the scroll/zoom state
    // and drives the bar's scrollbar (updateScrollbars / setHScroll), while
    // the bar listens to the scrollbar and applies zoom/preset actions.
    // Attached by the bar's constructor.
    void setBottomBar(ArrangementBottomBar& bar) { bottomBar = &bar; }
    double getSamplesPerPixel() const { return samplesPerPixel; }
    // The zoom ceiling in samples per pixel — the strip slider's 100%
    // position: the project-fit value once computed, the fixed fallback
    // before the first layout (the pre-layout value written into zoomFitSpp
    // equals the minimum, so it is never mistaken for a real fit — see
    // maxZoomSpp below).
    double getMaxZoomSpp() const { return maxZoomSpp(); }
    // Zoom limits (samples per pixel); the strip slider uses the same range.
    // Minimum = sample-level zoom (1 sample per pixel, slider at 0); the
    // maximum is dynamic — the value that fits the whole project duration in
    // the viewport (slider at 100%, see updateScrollbars). maxSamplesPerPixel
    // is only the pre-layout fallback until zoomFitSpp is computed.
    static constexpr double minSamplesPerPixel = 1.0;
    static constexpr double maxSamplesPerPixel = 200000.0;
    double getLaneHeight() const { return laneHeight; }
    // Timeline zoom via the strip slider (playhead/centre-anchored, clamped).
    void setSamplesPerPixel(double spp);
    // Preset dropdown: index 0..4 -> minLaneHeight / msLaneHeight /
    // automationLaneHeight / largeLaneHeight / maxLaneHeight (absolute,
    // clearing per-track border adjustments).
    void applyHeightPreset(int index);
    // Combo item id (1..5) of the preset nearest to a base height, so the
    // dropdown tracks wheel/slider zooming on the timer.
    static int nearestHeightPresetId(double height);

    // Lane geometry (track panel rows align to it): lane i corresponds to
    // track i in engine order. Heights may differ per track (border drag in
    // the track header, UiDesign.md §6.4): the effective height of a lane is
    // the uniform base (Ctrl+Shift+wheel / zoom-to-fit) times the track's
    // factor.
    double getLaneHeightAt(int lane) const { return laneHeightAt(lane); }
    // Content-space top of a lane (below the ruler, unscrolled).
    double getLaneTopAt(int lane) const { return laneTopAt(lane); }
    // Sets the effective height of one track (border drag between two rows
    // in the track panel); stored as a factor of the uniform base, clamped
    // to the lane-height range.
    void setLaneHeightOverride(int trackId, double height);
    // Batch variant for the multi-selection border drag: resizes every track
    // in `heights` (trackId -> absolute height) in one lane-height rebuild,
    // instead of one rebuild per track.
    void setLaneHeightOverrides(const std::vector<std::pair<int, double>>& heights);

    // Scroll/zoom state consumed by the track panel so its rows stay glued
    // to the lanes (frozen-column look).
    double getVerticalScroll() const { return verticalScroll; }
    // Notified whenever the vertical scroll changes (wheel, scrollbar thumb
    // drag, scroll-into-view): the track panel re-lays out its rows right
    // away, so the frozen column never lags a 30 Hz tick behind the lanes.
    // Wired once by TrackPanel::setArrangementView.
    std::function<void()> onVerticalScrollChanged;

    // Wheel-event handling shared by the arrangement itself and the track
    // panel (which forwards its wheel events here, so the track header
    // behaves like the lane area): plain wheel = vertical scroll, Shift =
    // pan, Ctrl = horizontal zoom, Ctrl+Shift = track height zoom.
    // `anchorLane` anchors the track-height zoom (the lane under the cursor
    // — the panel computes it from its own y, which maps 1:1 onto this
    // view's); the horizontal zoom anchors at the view's own playhead / view
    // centre (a wheel over the track panel has no x coordinate in this view).
    void handleWheel(const juce::MouseWheelDetails& wheel, bool ctrl, bool shift, int anchorLane);
    static constexpr int getRulerHeight() { return rulerHeight; }

    // View state persisted in the .mxp (ProjectFileFormat.md §2/§4): the
    // timeline zoom scale (samples per pixel) and the lane heights (uniform
    // base + per-track effective heights). NOT part of undo snapshots — undo
    // restores engine state only. writeViewState may be called from any
    // thread (RPC project.save), so it reads a locked snapshot that the 30 Hz
    // timer mirrors from the live members; applyViewState runs on the message
    // thread after a project load (deferred via callAsync by MainContent when
    // the load ran on an RPC thread).
    void writeViewState(juce::ValueTree& root) const;
    void applyViewState(const juce::ValueTree& root);

    // Auto-follow: while enabled and playing, the view pans so the playhead
    // stays in view. Manual horizontal scrolling turns it off.
    void setFollowPlayhead(bool follow) { followPlayhead = follow; }
    bool isFollowingPlayhead() const { return followPlayhead; }

    // Snaps a sample position to the enabled snap targets (grid lines and/or
    // audio-clip edges; identity when no snap mode is enabled).
    juce::int64 snapTime(juce::int64 sample) const;

    // End of the project: max(project duration, clip start + length), used
    // for the horizontal scroll range, zoom-to-fit and the End key.
    juce::int64 projectEnd() const;
    // The horizontal range ceiling: the project end plus a one-minute tail
    // (Engine::timelineTailSeconds) — the same bound the transport stops at
    // (the h-scrollbar and zoom-to-fit use it).
    juce::int64 timelineEnd() const;

    // Loads a file and places a clip on the given track at the given time
    // (snapped). Returns the new clip index, or -1 on failure. The caller is
    // responsible for undo bookkeeping (ProjectManager::UndoScope).
    int importFileAt(const juce::File& file, int trackId, juce::int64 time);

    // ---- Clip toolbar actions (UiDesign.md §6.8) ----
    // Driven by the clip edit / process toolbar modules: the queries feed
    // their 30 Hz enable/state projection, the actions operate on the whole
    // multi-selection (one undo step per invocation) and reuse the value
    // editor for parameter input.
    int getSelectedClipCount() const { return (int) selectedClips.size(); }
    // The primary selection's reversed state (the Reverse button's toggle
    // highlight).
    bool isPrimaryClipReversed() const;
    // Whether the primary selection overlaps another clip on its track (the
    // Crossfade button's enable state).
    bool hasCrossfadeCandidate() const;
    void toolbarToggleReversed();
    void toolbarNormalize();
    void toolbarStretch();
    void toolbarPitchShift();
    void toolbarCrossfade();

private:
    // Size constants all come from LookAndFeel (UiDesign.md §6.5):
    // ruler 30px, scrollbar 14px, right height strip 28px. The bottom zoom
    // strip lives in ArrangementBottomBar (full window width).
    static constexpr int rulerHeight = MixotypeLookAndFeel::rulerHeight;
    static constexpr int scrollbarThickness = MixotypeLookAndFeel::scrollbarThickness;
    static constexpr int heightStripWidth = MixotypeLookAndFeel::heightStripWidth; // right strip: height slider + v-scrollbar
    static constexpr int heightSliderHeight = 100; // fixed height of the waveform-height slider (§6.5)
    // Min = the track name row (36px: 12px top margin + 24px text box,
    // UiDesign.md §6.4): the name is the last control that hides when a
    // track shrinks.
    static constexpr double minLaneHeight = 36.0;
    static constexpr double maxLaneHeight = 320.0;
    // Track-height preset dropdown targets (§6.5): the M/S row appears at
    // >= 68px and the automation row at >= 100px (§6.4), so those are the
    // "Small" / "Medium" presets — each rounded up by space3 (12px, matching
    // the name row's top margin) so the last control row keeps a bottom
    // margin instead of hugging the row's bottom edge; "Large" sits roughly
    // between Medium and Max.
    static constexpr double msLaneHeight = 80.0;
    static constexpr double automationLaneHeight = 112.0;
    static constexpr double largeLaneHeight = 208.0;
    // Waveform vertical zoom range (right height strip slider, §6.5): the
    // slider zooms the waveform inside clips on the vertical axis; the
    // minimum corresponds to the original size.
    static constexpr double minWaveformZoom = 1.0;
    static constexpr double maxWaveformZoom = 4.0;
    static constexpr double wheelZoomFactor = 1.1;    // Ctrl+wheel / Ctrl+Shift+wheel
    static constexpr double wheelScrollPixels = 120.0; // plain wheel: vertical scroll per notch
    static constexpr double minClipLength = 64;       // clips never trim below this
    static constexpr float pointHitTolerance = 7.0f; // automation point / clip-edge grab radius
    static constexpr float clipEdgeHitTolerance = 3.0f; // clip body hit zone beyond the edges
    static constexpr float fadeHandleHitSize = 14.0f;  // corner fade-handle grab zone (hit only)
    static constexpr float fadeHandleDrawSize = 10.0f; // corner fade-handle triangle size (draw)
    static constexpr double edgeSnapPixels = 8.0;     // snap-to-edge pixel tolerance (playhead / clip edges)
    static constexpr float automationMargin = 8.0f;  // envelope inset inside a lane
    static constexpr float clipInset = 4.0f;         // clip top/bottom inset inside a lane (UiDesign.md §8.1)
    static constexpr float followMargin = 0.8f;      // auto-follow: playhead must stay left of this
    static constexpr int heightStripLabelHeight = 34; // "Height" label area (prototype .height-label 34px)

    Engine& engine;
    ProjectManager& projectManager;

    // Gesture undo scope (clip drag / automation drag / value editor window);
    // released when the gesture commits.
    std::unique_ptr<ProjectManager::UndoScope> undoScope;

    // View state
    double samplesPerPixel = 1000.0;
    juce::int64 viewStart = 0;
    // Slider 100% = the whole project duration fits the viewport (samples per
    // pixel). Recomputed by updateScrollbars from the timeline end and the
    // viewport width; 0 until the first layout.
    double zoomFitSpp = 0.0;
    // Lane-height model: a uniform base (Ctrl+Shift+wheel / zoom-to-fit)
    // plus per-track factors (border drag in the track panel,
    // setLaneHeightOverride). The effective per-lane heights and cumulative
    // content-space tops below are rebuilt into laneHeights/laneTops from the
    // base + factors + current track order, so geometry lookups stay O(1).
    double laneHeight = 100.0;
    // Waveform vertical zoom inside clips (right height strip slider):
    // 1.0 = original size, scaling the waveform amplitude around the clip
    // centre; clamped to the clip bounds when drawn.
    double waveformZoom = minWaveformZoom;
    std::unordered_map<int, double> laneHeightFactors;

    // Thread-safe snapshot of the view state for project save (see
    // writeViewState): the message thread mirrors the live members here, and
    // saves from any thread (UI menu or RPC project.save) copy it under the
    // lock instead of racing the timer. laneHeightsByTrack holds the
    // effective per-lane heights (base × factor) keyed by track id — the
    // same data rebuildLaneHeights produces, in current track order.
    struct ViewStateSnapshot
    {
        double samplesPerPixel = 1000.0;
        double laneHeight = 100.0;
        std::vector<std::pair<int, double>> laneHeightsByTrack;
    };
    mutable juce::CriticalSection viewStateLock;
    ViewStateSnapshot viewState;
    std::vector<double> laneHeights;
    std::vector<double> laneTops;
    std::vector<int> cachedTrackIds;   // last-synced track order (rebuild-on-change)
    double verticalScroll = 0.0;
    int snapDivisor = 4; // note divisor (0 = off); default 1/4, matching the toolbar
    // Snap modes (see setSnapModes): whether the grid lines (bar/beat at
    // snapDivisor) and/or the audio-clip edges participate in snapping.
    bool snapModeGrid = true;
    bool snapModeClips = true;
    bool followPlayhead = false;
    Timebase timebase = Timebase::Bars; // ruler timebase (toolbar dropdown)

    int selectedTrackId = -1;
    // Ordered multi-track selection (last element = primary); -1/empty when
    // nothing is selected. Maintained by clickTrack, pruned of deleted
    // tracks on the timer, mirrored to the track panel / mixer at 30 Hz.
    std::vector<int> selectedTracks;

    // Clip selection / drag state
    struct ClipSelection
    {
        int trackId = -1;
        int clipIndex = -1;
        bool operator==(const ClipSelection& o) const
        {
            return trackId == o.trackId && clipIndex == o.clipIndex;
        }
    };
    ClipSelection selectedClip;
    // Ordered multi-clip selection (last element = primary); Shift+click
    // toggles membership, the Delete key / clip menu act on the whole set.
    std::vector<ClipSelection> selectedClips;
    bool isClipSelected(int trackId, int clipIndex) const;

    enum class DragMode { None, Roam, MoveClip, TrimLeft, TrimRight, FadeIn, FadeOut, EnvelopePoint, AutomationPoint, LoopSelect, LoopResize, MarqueeSelect };
    DragMode dragMode = DragMode::None;

    // One clip in a multi-clip drag: original geometry, so every clip moves
    // by the same offset from where it started.
    struct DraggedClip
    {
        int trackId = -1;
        int clipIndex = -1;
        juce::int64 start = 0;
        juce::int64 length = 0;
    };

    struct ClipDragState
    {
        int trackId = -1;
        int clipIndex = -1;
        juce::int64 grabOffsetSamples = 0; // click position - clip start
        juce::int64 currentStart = 0;      // live clip edge, kept in sync
        juce::int64 currentLength = 0;     //   by each drag update
        // Multi-clip move: when the dragged clip belongs to a multi-selection
        // (Shift+click / an existing selection), the whole selection moves by
        // one offset. anchorOriginalStart is the anchor clip's start at drag
        // start — the offset is derived from it, and every clip clamps so
        // none goes below zero.
        bool movingSelection = false;
        juce::int64 anchorOriginalStart = 0;
        std::vector<DraggedClip> batch;
        // Trim bounds (trim modes only), captured at drag start from the
        // clip's content window: the left edge can never go left of the
        // source's first sample (trimStartLimit), the right edge never right
        // of the source's end (trimEndLimit) — trimming reveals / hides
        // content, it cannot stretch a clip past its source. A skeleton clip
        // (samples still loading) falls back to its known duration.
        juce::int64 trimStartLimit = 0;
        juce::int64 trimEndLimit = 0;
        // Fade drag: the other fade's value to keep (setClipFadesOnTrack
        // needs both; the dragged side is implied by dragMode).
        int keepFadeSamples = 0;
    };
    std::unique_ptr<ClipDragState> clipDrag;
    // The clip clipboard (copy/cut/paste): full clip copies sharing their
    // samples/peaks with the source clips (shared_ptr). View-local state —
    // not persisted, not part of undo snapshots.
    std::vector<Clip> clipClipboard;

    // Fade-handle hover state (mouseMove): the clip whose corner handle is
    // hovered (fadeInHovered selects which corner), for the highlight and
    // the resize cursor. -1 = no handle hovered.
    int fadeHoverTrack = -1;
    int fadeHoverClip = -1;
    bool fadeHoverIn = false;

    // Mouse tool (see the public enum): Roam drags the view in 2D below the
    // ruler (the ruler keeps its own interactions).
    Tool tool = Tool::Normal;
    // Split-tool preview line (UiDesign.md §8.1): the snapped sample a click
    // would split at, -1 = hidden (tool inactive, mouse over the ruler or
    // outside the view). Updated by mouseMove, painted like the playhead in
    // warning yellow so the hint matches the actual cut position.
    juce::int64 splitPreviewSample = -1;
    struct RoamState
    {
        float lastX = 0.0f;
        float lastY = 0.0f;
    };
    std::unique_ptr<RoamState> roamDrag;

    struct LoopDragState
    {
        // LoopSelect (new region): the drag origin and current x.
        // LoopResize (edge grab): edge = which boundary line is being dragged,
        // fixedSample = the other edge, held still while the grabbed one moves.
        int startX = 0;
        int currentX = 0;
        bool moved = false;
        enum class Edge { None, Start, End };
        Edge edge = Edge::None;
        juce::int64 fixedSample = 0;
    };
    std::unique_ptr<LoopDragState> loopDrag;
    // Which loop edge a ruler x is within grab distance of (None without a
    // valid region): the hit test shared by mouseDown (start an edge drag)
    // and mouseMove (resize cursor affordance).
    LoopDragState::Edge loopEdgeAt(float x) const;

    // Marquee (rubber-band) selection: dragging on empty lane space selects
    // every clip intersecting the box. Content coordinates (samples / lanes),
    // converted to screen space by drawMarquee.
    struct MarqueeState
    {
        juce::int64 startSample = 0;
        int startLane = -1;
        juce::int64 currentSample = 0;
        int currentLane = -1;
        bool moved = false;
    };
    std::unique_ptr<MarqueeState> marquee;

    // Clip gain-envelope point drag: the point is moved by delete-at-old-
    // time + upsert-at-new-time on every update (the envelope is keyed by
    // time). The time clamps between the neighbours captured at drag start,
    // so the drag can never reorder the points. time/gain hold the current
    // drag position for the readout tip (painted next to the dragged point).
    struct EnvelopeDragState
    {
        int trackId = -1;
        int clipIndex = -1;
        juce::int64 originalTime = 0;
        juce::int64 minTime = 0;
        juce::int64 maxTime = std::numeric_limits<juce::int64>::max();
        juce::int64 time = 0;
        float gain = 1.0f;
    };
    std::unique_ptr<EnvelopeDragState> envelopeDrag;

    // Hovered clip gain-envelope point (mouseMove): the highlight + the
    // Delete/Backspace delete target, mirroring the automation points'
    // hover. Only set while gain adjustment is enabled (hidden points of a
    // disabled envelope are never hoverable).
    struct EnvelopeHover
    {
        int trackId = -1;
        int clipIndex = -1;
        int pointIndex = -1;
        juce::int64 time = 0; // the point's clip-relative time (delete key)
    };
    std::unique_ptr<EnvelopeHover> envelopeHover;

    struct HoverPoint
    {
        int trackId = -1;
        int lane = -1; // lane index the point was hovered in (screen geometry)
        juce::String paramId;
        int pointIndex = -1;
        double time = 0.0;
        float value = 0.0f;
    };
    std::unique_ptr<HoverPoint> hover;

    struct AutomationDragState
    {
        int trackId = -1;
        juce::String paramId;
        int pointIndex = -1;
        double time = 0.0;
        float value = 0.0f;
        // The drag cannot reorder points: the time is clamped to the gap
        // between the neighbours captured at drag start (inclusive of the
        // point's own start time, so the clamp never jumps the point).
        double minTime = 0.0;
        double maxTime = std::numeric_limits<double>::max();
    };
    std::unique_ptr<AutomationDragState> automationDrag;

    // OS drag & drop preview: the dragged files and their estimated lengths
    // (read from the file headers when the drag enters), so the preview can
    // draw skeleton clips without touching the disk during paint.
    bool dragOver = false;
    juce::Point<int> dragOverPos;
    juce::StringArray dragFiles;
    std::vector<juce::int64> dragLengths;

    // Scrollbars (ScrollBar(bool) is "shouldBeVertical": the horizontal
    // timeline bar lives in ArrangementBottomBar, the vertical lane bar
    // here).
    juce::ScrollBar vScrollBar{true};

    // The waveform-height slider at the top of the right strip; the rest of
    // the strip is filled by the vertical scrollbar. Kept in step with
    // wheel/menu zooming via the timer (skipped while dragging).
    juce::Slider heightSlider;
    bool heightSliderDragging = false;
    // The full-width bottom strip (owns the h-scrollbar, the zoom slider and
    // the height-preset dropdown); set by its constructor.
    ArrangementBottomBar* bottomBar = nullptr;

    // A small modal window editing one numeric value (clip gain, fade length).
    class ValueEditorWindow : public juce::DocumentWindow
    {
    public:
        ValueEditorWindow(const juce::String& title, double minV, double maxV, double initial,
                          std::function<void(double)> onValue, std::function<void()> onDone);
        void closeButtonPressed() override;
        // Ends the edit (delivers onDone once); the owner calls this before
        // replacing the window so the undo scopes nest predictably.
        void dismiss();

    private:
        std::function<void()> onDoneCb;
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ValueEditorWindow)
    };
    std::unique_ptr<ValueEditorWindow> valueEditor;

    // Overlay text box for typing an automation point's value (right-click
    // on a point; Enter / focus loss commits, same as the rename overlays).
    RenameOverlay automationValueEditor;
    // Same overlay for a clip gain-envelope point (right-click on the point,
    // dB input like the fader readout; UiDesign.md §8.1).
    RenameOverlay envelopeValueEditor;

    // Geometry helpers
    juce::Rectangle<int> contentRect() const;
    int laneForY(float y) const; // lane index for a y coordinate (scroll-aware)
    // Per-file drop targets for a drag at `y` (shared by the drag preview
    // and filesDropped, so the preview shows exactly where the files will
    // land): the first file goes to the track under the cursor, the rest
    // continue down the track order (group tracks skipped). A lane index
    // >= tracks.size() means a new track will be created there (appended at
    // the end of the order). Returns an empty vector when the whole drop is
    // rejected (the pointer is over a group track).
    std::vector<int> dropTargetLanes(const std::vector<Track*>& tracks,
                                     const juce::StringArray& files, int y) const;
    Track* trackForLane(int lane) const;
    juce::Rectangle<int> laneRectFor(int lane, juce::Rectangle<int> content) const;
    juce::int64 xToSample(float x) const { return viewStart + (juce::int64) (x * samplesPerPixel); }
    float sampleToX(juce::int64 sample) const
    {
        return (float) ((sample - viewStart) / samplesPerPixel);
    }
    double samplesPerBeat() const;
    bool findClipAt(juce::Point<float> pos, int& clipIndexOut, bool& onLeftEdge,
                    bool& onRightEdge, bool& onFadeIn, bool& onFadeOut) const;
    // Y position of a lane's top edge (scroll-aware).
    float laneTopY(int lane) const
    {
        return (float) (rulerHeight + laneTopAt(lane) - verticalScroll);
    }
    // Automation value (0..1) for a y coordinate inside a lane; the single
    // source of truth for double-click adds and drags. Volume params use the
    // dB-tapered fader scale (exact inverse of yForValue): the curve value is
    // a linear gain scaled to [0..1] (0.5 = unity/0dB) and the lane's y-axis
    // is the dB position of that gain, giving finer control near 0 dB. Every
    // other param maps its normalized value linearly onto the lane.
    float valueForY(int lane, float y, const juce::String& paramId) const
    {
        const float usableH = (float) laneHeightAt(lane) - automationMargin * 2.0f;
        const float norm = juce::jlimit(0.0f, 1.0f,
            1.0f - (y - laneTopY(lane) - automationMargin) / usableH);
        return isVolumeAutomationParam(paramId) ? normalizedToGain(norm) / 2.0f : norm;
    }
    // Envelope y coordinate for a value (mirrors drawAutomation's mapping).
    // dB-tapered for volume params: v=0.5 (0dB) sits 15% down the usable
    // lane, v=1.0 (+6dB) at the top, v=0.0 (silence) at the bottom; linear
    // for every other param.
    float yForValue(int lane, float v, const juce::String& paramId) const
    {
        const float usableH = (float) laneHeightAt(lane) - automationMargin * 2.0f;
        const float mapped = isVolumeAutomationParam(paramId) ? gainToNormalized(v * 2.0f) : v;
        return laneTopY(lane) + automationMargin + (1.0f - mapped) * usableH;
    }
    // Effective height / content-space top of a lane; out-of-range lanes
    // (stale track panel rows just after a track add/remove) fall back to
    // the uniform base / 0 instead of reading past the arrays.
    double laneHeightAt(int lane) const
    {
        return (lane >= 0 && lane < (int) laneHeights.size())
            ? laneHeights[(size_t) lane] : laneHeight;
    }
    double laneTopAt(int lane) const
    {
        if (lane >= 0 && lane < (int) laneTops.size())
            return laneTops[(size_t) lane];
        // Lanes at/after the track count mean "a new track will be created
        // there" (the drag-drop preview): extrapolate below the last lane at
        // the uniform base height, or every new-track skeleton would snap to
        // the top of the lane area and stack on the first track. Also covers
        // the empty project (no lanes yet): the phantom lanes start at the
        // top, one base height apart.
        if (lane > 0)
        {
            const double lastTop = laneTops.empty() ? 0.0 : laneTops.back();
            const double offset = laneTops.empty()
                                      ? (double) lane
                                      : (double) (lane - (int) laneTops.size() + 1);
            return lastTop + offset * laneHeight;
        }
        return 0.0;
    }
    // Copies the clip at (trackId, clipIndex); false when it does not exist.
    bool getClip(int trackId, int clipIndex, Clip& out) const;
    // [sampleToX(start), sampleToX(start + length)]
    juce::Range<float> clipXRange(const Clip& clip) const
    {
        return { sampleToX(clip.startTime), sampleToX(clip.startTime + clip.length) };
    }
    // The loop region's pixel range, or nullopt when disabled.
    std::optional<juce::Range<float>> loopRegionXRange() const;
    // The loop region's colour: accent while the loop is active, the disabled
    // gray while it is not — the region stays visible as a reference but
    // reads as inert (UiDesign.md §8.1).
    juce::Colour loopRegionColour() const;
    // The selected parameter's curve points for a track (empty when none).
    std::vector<AutomationPoint> selectedCurvePoints(Track& track) const;

    // Recomputes laneHeights/laneTops from the base + factors + current
    // track order; prunes factors of deleted tracks (see rebuild-on-change
    // in updateScrollbars).
    void rebuildLaneHeights();
    // Zooms around an arbitrary anchor x (wheel / menu); clamped + repaints.
    void setSamplesPerPixelAround(double spp, float anchorX);
    // Track-height zoom keeping the lane under `anchorLane` fixed on screen.
    void zoomTrackHeightAround(double factor, int anchorLane);
    // The horizontal anchor for non-pointer timeline zoom (strip slider /
    // menu Zoom In-Out): the playhead when it is visible on screen, the view
    // centre otherwise (UiDesign.md §6.5).
    float zoomAnchorX() const;
    // Mirrors the live zoom/lane-height members into the locked snapshot
    // writeViewState reads (message thread: the 30 Hz timer, and right after
    // applyViewState so a save right after opening sees the restored view).
    void mirrorViewState();

    void updateScrollbars();
    // The zoom ceiling in samples per pixel — the slider's 100% position:
    // the project-fit value once computed, the fixed fallback before the
    // first layout. The pre-layout fallback stored in zoomFitSpp is
    // minSamplesPerPixel itself (see updateScrollbars / zoomToFit), so it can
    // only be told apart from a real fit by exceeding the minimum: comparing
    // against 0 would hand the slider a degenerate [min, min] range (and a
    // midpoint below its start), which trips NormalisableRange's invariants.
    double maxZoomSpp() const
    {
        return zoomFitSpp > minSamplesPerPixel ? zoomFitSpp : maxSamplesPerPixel;
    }
    // Writes a scrollbar position through the bar (which clamps to its range)
    // and reads the clamped value back into the member.
    void setHScroll(double start);
    void setVScroll(double start);

    // Visible ruler tick positions at the current zoom, computed once per
    // paint and shared by the ruler and the lane grid, so the grid lines sit
    // exactly on the ruler ticks (UiDesign.md §8.1). The three levels mirror
    // the ruler's tick hierarchy: labelled = bars with numbers / time labels,
    // unlabelled = bars without numbers (only while bars are wide enough),
    // beats = beat ticks (only while beats are wide enough).
    struct RulerTickPositions
    {
        // Pixel x plus the tick's sample position (the ruler derives the
        // bar number / mm:ss label from the sample).
        struct Tick { float x; juce::int64 sample; };
        std::vector<Tick> labelled;
        std::vector<Tick> unlabelled;
        std::vector<Tick> beats;
    };
    RulerTickPositions computeRulerTickPositions(int contentWidth) const;
    // Vertical grid lines at the ruler tick positions, painted into an area
    // rect (a lane, or the trailing space below the last lane).
    void drawGridInto(juce::Graphics& g, const RulerTickPositions& ticks,
                      juce::Rectangle<int> areaRect);
    void drawRuler(juce::Graphics& g, juce::Rectangle<int> content, const RulerTickPositions& ticks);
    void drawLane(juce::Graphics& g, int lane, Track& track, juce::Rectangle<int> content,
                  const RulerTickPositions& ticks);
    void drawClip(juce::Graphics& g, Track& track, const Clip& clip, int clipIndex, int lane,
                  juce::Rectangle<int> content);
    // `channel` selects the waveform source: >= 0 = that clip channel (the
    // stereo split halves draw L / R separately), -1 = aggregate across
    // channels (the mono view). ClipPeaks stores per-channel min/max
    // (channel-major interleaving, ClipPeaks::channelOffset).
    void drawWaveformInto(juce::Graphics& g, const Clip& clip, juce::Rectangle<float> clipRect,
                          juce::Colour colour, int channel = -1);
    // The peak-pyramid path (Peak/ cache: 1-16 block reads per pixel column)
    // and the raw-sample scan it falls back to at high zoom / without peaks.
    bool drawWaveformFromPeaks(juce::Graphics& g, const ClipPeaks& peaks, const Clip& clip,
                               juce::Rectangle<float> clipRect, juce::Colour colour,
                               int channel = -1);
    void drawWaveformFromSamples(juce::Graphics& g, const Clip& clip,
                                 juce::Rectangle<float> clipRect, juce::Colour colour,
                                 int channel = -1);
    void drawAutomation(juce::Graphics& g, Track& track, int lane, juce::Rectangle<int> content);
    void drawLoopRegion(juce::Graphics& g, juce::Rectangle<int> content);
    void drawMarquee(juce::Graphics& g, juce::Rectangle<int> content);

    void enqueueAutomationSetPoint(int trackId, const juce::String& paramId, double time, float value);
    void enqueueAutomationRemovePoint(int trackId, const juce::String& paramId, int pointIndex);

    void findHoverPoint(juce::Point<float> pos);
    void startAutomationDrag(const HoverPoint& point);
    void updateAutomationDrag(const juce::MouseEvent& e);
    void commitAutomationDrag();
    // Opens the overlay value box over the point (right-click on a point).
    void startAutomationValueEdit(const HoverPoint& point);
    // The on-screen envelope polyline for a curve, shared by the drawing
    // code and the double-click "near the curve" hit test so the insertable
    // zone is exactly the painted line (flat lead-in / tail-out outside the
    // first and last point, segments clipped to the viewport).
    std::vector<juce::Point<float>> envelopeVertices(int lane,
                                                     const std::vector<AutomationPoint>& points,
                                                     const juce::String& paramId,
                                                     float viewWidth) const;

    // Scrolls the lane of `trackId` into the vertical viewport (the smallest
    // scroll that makes it fully visible; no-op when it already is). Shared
    // by selectTrack / clickTrack — a selection can arrive from the track
    // list or the mixer where the lane is scrolled out of view (UiDesign.md
    // §6.5).
    void scrollLaneIntoView(int trackId);

    void startClipDrag(int trackId, int clipIndex, bool onLeft, bool onRight, float mouseX);
    void updateClipDrag(const juce::MouseEvent& e);
    void commitClipDrag();
    // Gain-envelope editing: hit test / drag / double-click insert / the
    // right-click value editor (mirrors the automation points' interaction,
    // UiDesign.md §8.1). Envelope point y maps gain linearly: 0 = clip
    // bottom, 2 = top.
    int envelopePointIndexAt(juce::Point<float> pos, const Clip& clip, int lane,
                             const juce::Rectangle<int>& laneRect) const;
    void startEnvelopeDrag(int trackId, int clipIndex, int pointIndex, int lane,
                           const Clip& clip);
    void updateEnvelopeDrag(const juce::MouseEvent& e);
    void commitEnvelopeDrag();
    void addEnvelopePoint(int trackId, int clipIndex, juce::Point<float> pos, int lane);
    // Hover state for the envelope points (mouseMove): highlight + delete
    // key target. Mirrors findHoverPoint; only active outside automation
    // edit mode while the clip's gain adjustment is enabled.
    void findEnvelopeHover(juce::Point<float> pos);
    // Overlay text box over an envelope point (right-click; RenameOverlay,
    // Enter / focus loss commits): dB readout, mixer fader input rules.
    void startEnvelopeValueEdit(int trackId, int clipIndex, int pointIndex, int lane,
                                const Clip& clip);
    // Toggles the clip's gain adjustment switch (menu item, checked while
    // enabled): on = the in-clip envelope curve is active, off = hidden and
    // inert (points kept, flat clip.level).
    void toggleClipGainAdjustment(int trackId, int clipIndex);
    // Starts a fade-handle drag (top-left = fade-in, top-right = fade-out);
    // the handle can create a fade from zero as well as adjust an existing
    // one. One undo step for the whole gesture (commitClipDrag).
    void startFadeDrag(int trackId, int clipIndex, bool fadeIn);
    void deleteClip(int trackId, int clipIndex);
    void duplicateClip(int trackId, int clipIndex);
    void showClipMenu(const juce::MouseEvent& e, int trackId, int clipIndex);
    // Split operations act on the whole multi-selection when the clicked clip
    // is part of one, else on the single clip: at the playhead (Ctrl+E), at
    // both loop edges (requires an active loop region).
    void splitSelectedAtPlayhead(int trackId, int clipIndex, bool multi);
    void splitSelectedAtLoop(int trackId, int clipIndex, bool multi);
    void splitClipSet(const std::vector<ClipSelection>& targets, juce::int64 splitTime);
    // Toggles clip mute / reverse for the whole selection (multi) or the
    // single clicked clip. The menu label reflects the clicked clip's state.
    void toggleMutedForSelection(int trackId, int clipIndex, bool multi);
    void toggleReversedForSelection(int trackId, int clipIndex, bool multi);
    void copyClipSelection();
    void cutClipSelection();
    void pasteClipboard();
    // Adds a "Fade In..."/"Fade Out..." menu item editing one fade while
    // keeping the other (editIn selects which one is edited).
    void addFadeMenuItem(juce::PopupMenu& menu, const juce::String& title, int trackId,
                         int clipIndex, const Clip& clip, bool editIn);
    void openClipValueEditor(const juce::String& title, double minV, double maxV, double initial,
                             const std::function<void(double)>& apply);
    void deleteSelectedClip();
    // Deletes the whole multi-clip selection in one undo step (the Delete
    // key / the clip context menu on a selected clip).
    void deleteSelectedClips();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ArrangementView)
};
