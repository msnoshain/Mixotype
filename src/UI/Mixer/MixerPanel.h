#pragma once
#include <JuceHeader.h>
#include "../../Audio/Engine.h"
#include "../../PluginHost/PluginFactory.h"
#include "../../App/ProjectManager.h"
#include "../MixotypeLookAndFeel.h"
#include "../RenameOverlay.h"
#include "../UiHelpers.h"
#include <functional>

class PluginWindow;
class AutomationDeleteWindow;

class MixerPanel : public juce::Component,
                   public juce::Timer,
                   public juce::DragAndDropTarget,
                   public TextRefreshable
{
public:
    MixerPanel(Engine& engine, PluginFactory& pluginFactory, ProjectManager& projectManager);
    ~MixerPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void timerCallback() override;
    void mouseDown(const juce::MouseEvent& event) override;

    // TextRefreshable: the "MIXER" header is drawn in paint(); the tooltips
    // are re-applied here (the strips refresh themselves).
    void refreshTexts() override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;

    // DragAndDropTarget: accepts plugin drags from the side panel's plugin
    // browser ("PLUGIN:<id>") and adds the dropped plugin to the strip the
    // drop landed on.
    bool isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails&
                                      dragSourceDetails) override;
    void itemDropped(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;
    void itemDragEnter(const juce::DragAndDropTarget::SourceDetails&) override;
    void itemDragExit(const juce::DragAndDropTarget::SourceDetails&) override;

    void showPluginWindow(juce::AudioProcessor* plugin);
    // Pops the plugin browser (searchable) so the user can add a plugin to the
    // given track's chain. `postFader` selects the post-fader chain; the
    // regular (pre-fader) chain otherwise. Shared by the track strips' "+"
    // button and the master strip's PRE/POST "+" buttons.
    void showPluginBrowserFor(int trackId, const juce::Rectangle<int>& anchorBounds, bool postFader);
    // Pops the send destination list for a track. sendIndex -1 adds a new
    // send; otherwise it retargets (or removes) the given slot.
    void showSendMenu(int trackId, int sendIndex);
    // Pops the send control dialog (gain + pan) anchored at a send slot
    // (UiDesign.md §5.9). The popup edits the send's own atomics, so it is
    // engine-state projected at 30 Hz like every other control.
    void showSendControlPopup(int trackId, int sendIndex,
                              const juce::Rectangle<int>& anchorBounds);
    void rebuildStrips();
    // Relayouts all strips without rebuilding them (used while dragging a
    // splitter, whose component must survive the relayout).
    void refreshStripLayouts();

    // Track-selection highlight (UiDesign.md §8.2): the strip(s) of the
    // selected track(s) get a brighter background. The selection is pushed
    // here from MainContent (the arrangement view is the source of truth;
    // MainContent syncs this panel at 30 Hz like the track panel). Setting
    // it also scrolls the primary strip into view when it is out of the
    // horizontal viewport (the selection may have come from the track list
    // or the arrangement view, where the strip is not visible). -1 = no
    // selection.
    void setSelectedTrack(int trackId);
    void setSelectedTracks(const std::vector<int>& ids);
    int getSelectedTrackId() const { return selectedTrackId; }
    const std::vector<int>& getSelectedTracks() const { return selectedTracks; }
    bool isTrackSelected(int trackId) const;

    // Fired when the user clicks a strip's blank area (wired to the
    // arrangement view and the track panel, so the selection syncs
    // bidirectionally; UiDesign.md §8.2): `addToSelection` = Ctrl held
    // (toggle the track in the multi-selection).
    std::function<void(int trackId, bool addToSelection)> onTrackClicked;

    void setMixerHeight(int newHeight);
    int getMixerHeight() const;

    // UiDesign.md §6.2: the mixer is vertically draggable, 300-800px;
    // 360px default (prototype).
    int mixerHeight = 360;
    static constexpr int minMixerHeight = 300;
    static constexpr int maxMixerHeight = 800;

    // Shows/hides the header's undock and close buttons. While the mixer is
    // floating in its own window (MainContent) both would be dead
    // affordances — the window's title bar carries the dock / hide buttons —
    // so the host hides them and restores them on re-dock (UiDesign.md
    // §5.13c).
    void setHeaderButtonsVisible(bool visible);
    // Called when the header's undock button is clicked; MainContent pops the
    // mixer out of the bottom bar into a floating MixerWindow.
    std::function<void()> onUndockRequested;
    // Called when the header's close button is clicked; MainContent hides the
    // mixer (same path as the transport-bar mixer toggle, UiDesign.md §6.6).
    std::function<void()> onCloseRequested;

private:
    Engine& engine;
    PluginFactory& pluginFactory;
    ProjectManager& projectManager;

    std::map<juce::AudioProcessor*, std::unique_ptr<PluginWindow>> pluginWindows;

    // Plugin-parameter clipboard for the insert slots' Copy Parameters /
    // Paste Parameters context-menu actions: copies one plugin instance's
    // parameter values so they can be pasted onto any other instance of the
    // same effect (same plugin id; pre/post chain agnostic, any track).
    // Host-side state only — not persisted; copy changes no project state,
    // paste is one undo gesture via the menu's UndoScope.
    struct PluginParamClipboard
    {
        juce::String pluginId;
        std::vector<float> values; // normalized 0..1, one per plugin parameter
    };
    std::unique_ptr<PluginParamClipboard> pluginParamClipboard;

    // Copies the plugin's parameter values into the clipboard (Copy
    // Parameters menu action). No-ops while the plugin is still loading
    // (deferred instantiation: no instance to read from).
    void copyPluginParameters(int trackId, int pluginIndex, bool postFader);
    // Pastes the clipboard onto the plugin (Paste Parameters menu action).
    // No-ops when the target is a different effect than the clipboard source.
    void pastePluginParameters(int trackId, int pluginIndex, bool postFader);
    // Whether Paste Parameters is offered for this plugin: a clipboard whose
    // plugin id matches the target's, and a live target instance to apply to.
    bool canPastePluginParameters(int trackId, int pluginIndex, bool postFader);

    bool isDraggingTopEdge = false;
    int dragStartY = 0;
    int dragStartHeight = 0;

    // User-adjusted insert/send viewport heights, shared by every strip so
    // the channels stay aligned. -1 = automatic layout. Panel-level so strip
    // rebuilds (add/remove plugin, send) keep the layout. The master strip's
    // pre-fader / post-fader lists use the same two values (its post-fader
    // list plays the role of the track strips' send list).
    int userInsertH = -1;
    int userFaderH = -1;

    // Selected track (ArrangementView-backed, pushed from MainContent);
    // -1 = none. The strips read it in paint to draw the highlight.
    int selectedTrackId = -1;
    // Multi-track selection mirror (the arrangement view owns the
    // selection; MainContent pushes it here at 30 Hz). Every selected
    // strip draws the highlight.
    std::vector<int> selectedTracks;

    // Shared constants for both strip types.
    static constexpr int scrollBarThickness = 8;
    static constexpr int splitterThickness = 4;
    // Height of the pan / fader value readout rows (UiDesign.md §6.6): a
    // monospace label row below each control. 20px is the smallest box that
    // fits the 13px MiSans line height (≈17px) plus breathing room — the old
    // 15px clipped the text (UiDesign.md §3.3). The height budget accounts
    // for both rows so the fader keeps its minimum at any panel height.
    static constexpr int readoutHeight = 20;
    // Height of the bottom name area on both strip types (UiDesign.md §6.6):
    // 24px matches the track list's name text box so the 14px Bold name has
    // the same comfortable fit everywhere.
    static constexpr int nameAreaHeight = 24;
    // Track-type icon row directly above the name bar (UiDesign.md §6.6/§7.5):
    // a 16px-tall row holding the 16px icon, between the name bar and the
    // fader area (2px gaps on both sides).
    static constexpr int trackTypeIconRowHeight = MixotypeLookAndFeel::trackTypeIconSize;
    // Section layout constants (UiDesign.md §6.6), shared by both strip
    // types' resized() and the height budget: label row 20px, M/S row 28px,
    // pan row 22px, and the 26px-tall slot rows on a 28px pitch.
    static constexpr int labelHeight = 20;
    static constexpr int panHeight = 22;
    static constexpr int mutesHeight = 28;
    static constexpr int slotHeight = 26; // §5.10: slots 26px tall
    static constexpr int rowPitch = 28;   // slotHeight + 2px gap

    // Vertical height budget of a strip's two lists + fader (UiDesign.md
    // §6.6): the fader keeps its minimum at any panel height, the send/post
    // list defaults to at most 2 rows, the insert list takes the rest;
    // user-dragged splitter values override the automatic distribution.
    struct StripHeightBudget
    {
        int faderHeight = 0;
        int listTotalH = 0;
        int insertViewH = 0;
        int postViewH = 0; // send list on track strips, post-fader list on master
    };
    static StripHeightBudget computeStripHeightBudget(int availableH, int userInsertH,
                                                      int userFaderH);

    // Splitter drag state. The user-adjusted heights live above
    // (userInsertH/userFaderH); these fields are transient drag state only,
    // shared by every strip's splitter bars (one bar is dragged at a time).
    bool draggingSplitter = false;
    bool dragIsInsertSplitter = false;
    int splitterDragStartY = 0;
    int splitterDragStartInsertH = 0;
    int splitterDragStartFaderH = 0;
    void startSplitterDrag(int insertViewH, int faderViewH, bool isInsertSplitter,
                           const juce::MouseEvent& e);
    void dragSplitter(bool isInsertSplitter, const juce::MouseEvent& e);
    void endSplitterDrag();

    // Slot bypass indicator: a small LED dot (UiDesign.md §5.9). The toggle state
    // keeps meaning "bypassed" (ON = bypassed, matching the engine state
    // sync); the dot is lit green when the plugin is ENABLED and dimmed when
    // bypassed. The button keeps a full-slot-height hit area — only the
    // visual is tiny.
    class BypassDot : public juce::Button
    {
    public:
        BypassDot();
        void paintButton(juce::Graphics& g, bool isOver, bool isDown) override;
    };

    // The scrollable column holding one list of InsertSlots (a track strip's
    // INSERT column, or the master strip's PRE/POST column). Owns the
    // drag-to-reorder state for its list and paints the accent insertion line
    // over the slots, so the indicator stays scoped to the list being dragged
    // (and survives slot rebuilds: the container is a strip member, recreated
    // only with the strip itself). Also the drop zone for plugin-browser
    // drags ("PLUGIN:<id>", same payload as the mixer panel and the send
    // section's SendSlotList): a dropped effect is added to the owning
    // track's chain — pre-fader on the track strips' INSERT column and the
    // master's PRE list, post-fader on the master's POST list. Handling the
    // drop in the container itself keeps the drop position container-local
    // (no panel-level coordinate mapping) and gives the master's PRE/POST
    // sections the same drag behaviour as the track strips (UiDesign.md
    // §5.9).
    class InsertSlotList : public juce::Component, public juce::DragAndDropTarget
    {
    public:
        InsertSlotList(int parentTrackId, bool isPostFader, MixerPanel& panelOwner);

        // DragAndDropTarget: plugins dragged from the side panel's browser
        // are added to the owning track's chain.
        bool isInterestedInDragSource(
            const juce::DragAndDropTarget::SourceDetails& details) override;
        void itemDropped(const juce::DragAndDropTarget::SourceDetails& details) override;

        // Drag-to-reorder state (same pattern as TrackPanel::ReorderDrag,
        // UiDesign.md §6.4): armed by a slot's plain left-click, promoted to
        // a real drag past the 6px move threshold, committed on release.
        struct ReorderDrag
        {
            int pluginIndex = -1; // the dragged slot's chain index
            int startScreenY = 0; // drag origin (screen): move threshold
            bool moved = false;
            int targetIndex = -1; // chain index to move to
            int insertY = -1;     // insertion line y, container-local
        };
        std::unique_ptr<ReorderDrag> reorderDrag;

        // The track the list belongs to (Engine::masterTrackId on the master
        // strip) and which chain a dropped plugin goes to (post-fader only
        // on the master's POST list).
        int trackId;
        bool postFader;
        MixerPanel& owner;

        void paintOverChildren(juce::Graphics& g) override;
        // Recomputes the drag's target slot / insertion line from a
        // container-local y (the cursor). The dragged slot is excluded from
        // the boundary math, so dropping on its own position reads as a
        // no-op.
        void updateReorderTarget(int containerY, int draggedIndex);
    };

    // One plugin slot in a chain, rendered by both strip types (pre-fader
    // inserts on track strips, pre/post-fader inserts on the master strip).
    // `postFader` routes the slot's actions (bypass / copy-paste params /
    // move / remove / editor) to the engine's post-fader chain API. Dragging
    // a slot body vertically
    // reorders the plugin in the chain (UiDesign.md §5.9): the slot arms the
    // drag in mouseDown, the list's InsertSlotList owns the state and draws
    // the insertion line, mouseUp commits the reorder (one undo gesture).
    class InsertSlot : public juce::Component
    {
    public:
        InsertSlot(int pluginIndex, int parentTrackId, MixerPanel& panelOwner,
                   InsertSlotList* list, bool isPostFader = false);
        ~InsertSlot() override;
        void paint(juce::Graphics& g) override;
        void resized() override;
        void mouseDown(const juce::MouseEvent& event) override;
        void mouseDrag(const juce::MouseEvent& event) override;
        void mouseUp(const juce::MouseEvent& event) override;

        int trackId;
        int pluginIndex;
        bool postFader;
        MixerPanel& owner;
        // The list (scrollable column) this slot lives in; owns the
        // drag-to-reorder state and paints the insertion line.
        InsertSlotList* slotList = nullptr;
        // The plugin instance this slot renders. Used by updateFromTrack /
        // refreshFromEngine to detect a chain reorder (move up/down swaps
        // instances without changing the count, which alone would not trigger
        // a rebuild).
        juce::AudioProcessor* pluginInstance = nullptr;
        BypassDot bypassBtn;
        juce::Label pluginNameLabel;
    };

    // Transparent right-aligned "+" button that sits inside a section label
    // row (same height as the label text).
    class AddButton : public juce::Button
    {
    public:
        AddButton();
        void paintButton(juce::Graphics& g, bool isOver, bool isDown) override;
    };

    // Header pop-out button (right side of the 24px mixer header, UiDesign.md
    // §5.13c): a small background-less up-right-arrow button that floats the
    // mixer into its own always-on-top window.
    class UndockButton : public juce::Button
    {
    public:
        UndockButton();
        void paintButton(juce::Graphics& g, bool isOver, bool isDown) override;
    };

    // Header close button (24px mixer header, left of the undock button,
    // UiDesign.md §6.6): a small background-less X button that hides the
    // mixer — the same path as the transport-bar mixer toggle.
    class CloseButton : public juce::Button
    {
    public:
        CloseButton();
        void paintButton(juce::Graphics& g, bool isOver, bool isDown) override;
    };

    // Horizontal scroller for the track strips (UiDesign.md §6.6): when the
    // channels overflow the panel they scroll left-right; the master strip
    // stays fixed at the right edge, outside this container. The container
    // paints the 1px dividers between adjacent strips (the master boundary is
    // drawn by MixerPanel::paint, which knows the scroll state).
    class StripsContainer : public juce::Component
    {
    public:
        void paint(juce::Graphics& g) override;
    };

    // Draggable divider between sections (used by both strip types). The
    // callbacks are the strip's drag-state handlers; the redistributed
    // heights are panel-level (userInsertH/userFaderH), so dragging any bar
    // moves every strip's lists in sync.
    class SplitterBar : public juce::Component
    {
    public:
        SplitterBar(std::function<void(const juce::MouseEvent&)> onDown,
                    std::function<void(const juce::MouseEvent&)> onDrag,
                    std::function<void(const juce::MouseEvent&)> onUp);
        void paint(juce::Graphics& g) override;
        void mouseEnter(const juce::MouseEvent&) override;
        void mouseExit(const juce::MouseEvent&) override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent&) override;
    private:
        std::function<void(const juce::MouseEvent&)> onMouseDown, onMouseDrag, onMouseUp;
    };

    // Monospace value readout below the pan / fader (UiDesign.md §8.2): a
    // label showing the current value; double-click opens an overlay editor
    // whose committed text is parsed back into an engine value. The text is
    // refreshed from the 30 Hz sync loop (updateText), so the readout is a
    // projection of the engine state like every other control; the overlay
    // editor is a separate child and is not disturbed by those updates.
    class ValueReadout : public juce::Label
    {
    public:
        ValueReadout();
        // Editing behaviour: initialText is shown when the edit starts;
        // commit parses the typed (trimmed) text and returns true when it
        // applied a value (false leaves the engine value unchanged).
        void setEditHandlers(std::function<juce::String()> initialText,
                             std::function<bool(const juce::String&)> commit);
        void updateText(const juce::String& newText);
        void mouseDoubleClick(const juce::MouseEvent& e) override;

    private:
        void startEditing();
        RenameOverlay overlay;
        std::function<juce::String()> getInitialText;
        std::function<bool(const juce::String&)> onCommit;
    };

    // Send control dialog (UiDesign.md §5.9): the CallOutBox content shown
    // when a send slot is clicked. A gain slider (same dB taper as the mixer
    // fader) and a pan slider, each with a double-click-editable readout, all
    // bound to the send's own atomics through the engine with one undo gesture
    // per drag / edit. A 30 Hz timer re-projects the engine state, so RPC /
    // automation changes while the popup is open are reflected.
    class SendControlPopup : public juce::Component, public juce::Timer
    {
    public:
        SendControlPopup(int trackId, int sendIndex, MixerPanel& panelOwner);
        void resized() override;
        void timerCallback() override;

        // Fixed content size the CallOutBox uses for its popup.
        static constexpr int preferredWidth = 220;
        static constexpr int preferredHeight = 100;

    private:
        int trackId;
        int sendIndex;
        MixerPanel& owner;

        juce::Label titleLabel;
        juce::Label gainLabel;
        juce::Slider gainSlider;
        ValueReadout gainValue;
        juce::Label panLabel;
        juce::Slider panSlider;
        ValueReadout panValue;
        // Declared before the slider it styles (destruction order).
        std::unique_ptr<juce::LookAndFeel> panLookAndFeel;
        std::unique_ptr<ProjectManager::UndoScope> undoScope;
    };

    // Shared fader + pan wiring for both strip types (track strips / master):
    // dB-tapered volume fader (normalizedToGain, GainConversions), centred
    // pan slider and the two value readouts, all bound to the engine through
    // `getTrack` with one undo gesture per drag / edit.
    static void setupFaderAndPan(juce::Component& owner, ProjectManager& projectManager,
                                 juce::Slider& volumeFader, juce::Slider& panSlider,
                                 ValueReadout& panValueLabel, ValueReadout& faderValueLabel,
                                 std::unique_ptr<juce::LookAndFeel>& faderLookAndFeel,
                                 std::unique_ptr<juce::LookAndFeel>& panLookAndFeel,
                                 std::unique_ptr<ProjectManager::UndoScope>& undoScope,
                                 const std::function<Track*()>& getTrack);

    // Mixer fader / pan slider variant (both strip types): JUCE sliders
    // respond to ANY mouse button, so a right-click jumps the value to the
    // cursor - a misfire risk right next to the strip's right-click menu.
    // Right-clicks are ignored entirely (UiDesign.md §6.6).
    class RightClickSafeSlider : public juce::Slider
    {
    public:
        using juce::Slider::Slider;
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (!e.mods.isRightButtonDown())
                juce::Slider::mouseDown(e);
        }
    };

    class TrackStrip : public juce::Component, public TextRefreshable
    {
    public:
        TrackStrip(int trackId, MixerPanel& panelOwner);
        ~TrackStrip() override;
        void paint(juce::Graphics& g) override;
        void resized() override;
        void updateFromTrack();
        void updateMeter();
        void showFxMenu();

        // TextRefreshable: re-applies the name placeholder and the routing
        // combo's "Master" item (the send slots refresh themselves).
        void refreshTexts() override;
        // Right-click on the strip's blank areas (the background between the
        // widgets: section label rows, level-meter column, margins) pops the
        // same track context menu as the track list rows (UiDesign.md §6.6);
        // the strip's widgets handle their own clicks and are not forwarded.
        void mouseDown(const juce::MouseEvent& event) override;
        // Set by updateFromTrack when the plugin/send slot counts changed;
        // the panel rebuilds this strip AFTER its timer loop has finished
        // (rebuilding mid-iteration would destroy the executing strip).
        bool needsRebuild = false;

        // Component is itself a MouseListener: the name label registers this
        // strip as its listener, so double-clicks on the name area arrive
        // here (single clicks on the name are not used).
        void mouseDoubleClick(const juce::MouseEvent& e) override;

        int trackId;

    private:
        MixerPanel& owner;
        Track* getTrack() const;
        void drawMeter(juce::Graphics& g);

        // Double-click-to-rename on the name area (same pattern as the track
        // list rows): an overlay TextEditor, Enter / focus loss commits.
        void startRename();
        RenameOverlay renameOverlay;

        // Output routing combo. The item list is rebuilt only when the set of
        // destinations (<None> + master + group tracks) changes, so the popup
        // never flickers or resets while the user interacts with it; item
        // texts are refreshed in place when a group track is renamed, so the
        // combo never shows a stale name either.
        void rebuildRoutingItems();
        int routingItemIdForTarget(int target) const;
        int routingTargetForItemId(int itemId) const;
        // routingTargets[itemId - 1] = destination (-2 = none, -1 = master,
        // else group id)
        std::vector<int> routingTargets;
        // Last engine outputTarget the combo was synchronised to. The 30 Hz
        // sync loop only touches the combo when this differs, so a selection
        // the user just made in the popup is not overwritten before the
        // combo's (asynchronous) onChange callback has run. -2 = never synced.
        int lastSyncedTarget = -2;

        // Sends: the "+" button pops the destination list (via the panel's
        // showSendMenu); each slot's LED toggles its mute, left-click opens
        // the send control popup (showSendControlPopup, gain + pan) and the
        // right-click menu retargets or removes it.
        juce::String targetNameFor(int target) const;
        void rebuildSendSlots();

        juce::Label nameLabel;
        // Track-type icon row above the name bar (set in resized(), drawn in
        // paint — UiDesign.md §7.5).
        juce::Rectangle<int> typeIconArea;
        juce::ComboBox outputRouting;

        juce::OwnedArray<InsertSlot> insertSlots;
        juce::Viewport insertViewport;
        InsertSlotList insertContainer;
        AddButton addInsertBtn;
        std::unique_ptr<SplitterBar> insertSplitter;

        class SendSlot : public juce::Component
        {
        public:
            SendSlot(int sendIndex, int parentTrackId, MixerPanel& panelOwner);
            ~SendSlot() override;
            void paint(juce::Graphics& g) override;
            void resized() override;
            void mouseDown(const juce::MouseEvent& event) override;
            void setTargetName(const juce::String& name);

            int trackId;
            int sendIndex;
            MixerPanel& owner;
            // Send on/off LED (UiDesign.md §5.9, same dot as the insert
            // bypass): green when the send is ACTIVE, dimmed when muted. The
            // toggle state keeps meaning "muted" (ON = muted), matching the
            // engine sync and the BypassDot drawing (lit when OFF).
            BypassDot sendLed;
            juce::Label sendLabel;
        };

        juce::OwnedArray<SendSlot> sendSlots;
        juce::Viewport sendViewport;
        // The send list's content, and the drop zone for the send section:
        // dropping an effect from the plugin browser onto the list's blank
        // space creates an FX track carrying that effect and sends this
        // strip's track into it (UiDesign.md §5.9). The container fills the
        // visible viewport height so the blank space is always hit-testable.
        class SendSlotList : public juce::Component, public juce::DragAndDropTarget
        {
        public:
            explicit SendSlotList(TrackStrip& stripOwner) : strip(stripOwner) {}
            bool isInterestedInDragSource(
                const juce::DragAndDropTarget::SourceDetails& details) override;
            void itemDropped(const juce::DragAndDropTarget::SourceDetails& details) override;

        private:
            TrackStrip& strip;
        };
        SendSlotList sendContainer;
        AddButton addSendBtn;
        std::unique_ptr<SplitterBar> sendSplitter;

        juce::ToggleButton muteBtn;
        juce::ToggleButton soloBtn;
        // Working-mode toggle (mono/stereo) in the M/S row, third button;
        // only audio tracks carry one (UiHelpers::TrackModeButton, UiDesign.md
        // §6.6).
        UiHelpers::TrackModeButton modeBtn;
        // Declared before the slider it styles so the look-and-feel dies after
        // the slider's own destruction (JUCE components do not touch their L&F
        // in the destructor, but the ordering costs nothing).
        std::unique_ptr<juce::LookAndFeel> panSliderLookAndFeel;
        std::unique_ptr<juce::LookAndFeel> faderMeterLookAndFeel;
        RightClickSafeSlider panSlider;
        RightClickSafeSlider volumeFader;
        // Value readouts below the pan / fader (UiDesign.md §8.2), updated
        // from the 30 Hz sync loop; double-click edits the value.
        ValueReadout panValueLabel;
        ValueReadout faderValueLabel;
        // Per-channel meter levels (decaying windowed RMS): a stereo track
        // draws two L/R bars, a mono track one bar at max(L, R).
        float meterLevelL = 0.0f;
        float meterLevelR = 0.0f;
        std::unique_ptr<ProjectManager::UndoScope> undoScope;
        juce::Rectangle<int> insertLabelArea;
        juce::Rectangle<int> sendsLabelArea;
        // Level-meter column carved out of the fader area's left edge in
        // resized(); painted in drawMeter (UiDesign.md §6.6).
        juce::Rectangle<int> meterArea;
    };

    // The master bus strip. TrackStrip-shaped (pre-fader inserts, M/S, pan,
    // fader-meter), plus a POST-FADER section in the same position as the
    // track strips' send section (below the inserts, above M/S, with the same
    // draggable splitter bars) - UiDesign.md §6.6. Backed by the master
    // Track (Engine::masterTrackId). No routing combo and no sends: the
    // master is the terminal output of the mix.
    class MasterStrip : public juce::Component, public TextRefreshable
    {
    public:
        explicit MasterStrip(MixerPanel& panelOwner);
        void paint(juce::Graphics& g) override;
        void resized() override;
        void refreshFromEngine();
        void updateMeter();
        // Set by refreshFromEngine when the master's plugin chains changed;
        // the panel rebuilds this strip after its timer loop has finished
        // (rebuilding mid-iteration would destroy the executing strip).
        bool needsRebuild = false;

        // TextRefreshable: re-applies the "Master" name (the "INSERT" /
        // "POST-FADER" section headers are drawn in paint()).
        void refreshTexts() override;
        // The POST-FADER list's area in the strip's own coordinates: the
        // panel's drop handler (MixerPanel::itemDropped) uses it to route a
        // drop on the master strip's POST-FADER section to the post-fader
        // chain (the section's slots and blank space are handled by the
        // postContainer's own drop target; this covers the label row /
        // splitter / scrollbar around it).
        juce::Rectangle<int> getPostFaderArea() const { return postViewport.getBounds(); }

    private:
        void drawMeter(juce::Graphics& g);
        void rebuildPreSlots();
        void rebuildPostSlots();
        // Shared rebuild body of the two slot lists above (PRE = pre-fader
        // chain, POST = post-fader chain); the per-list methods only differ
        // in which chain they mirror.
        void rebuildPluginList(juce::OwnedArray<InsertSlot>& slots,
                               InsertSlotList& container, bool postFader);
        void showFxMenu(bool postFader);

        MixerPanel& owner;
        juce::Label nameLabel;
        // Track-type icon row above the accent name bar (set in resized(),
        // drawn in paint — UiDesign.md §7.5).
        juce::Rectangle<int> typeIconArea;

        AddButton addPreBtn;
        AddButton addPostBtn;
        juce::Viewport preViewport;
        InsertSlotList preContainer;
        juce::Viewport postViewport;
        InsertSlotList postContainer;
        juce::OwnedArray<InsertSlot> preSlots;
        juce::OwnedArray<InsertSlot> postSlots;
        std::unique_ptr<SplitterBar> insertSplitter;
        std::unique_ptr<SplitterBar> postSplitter;

        juce::ToggleButton muteBtn;
        juce::ToggleButton soloBtn;
        // Declared before the sliders they style (destruction order).
        std::unique_ptr<juce::LookAndFeel> panSliderLookAndFeel;
        std::unique_ptr<juce::LookAndFeel> faderMeterLookAndFeel;
        RightClickSafeSlider panSlider;
        RightClickSafeSlider volumeFader;
        // Value readouts below the pan / fader (UiDesign.md §8.2), updated
        // from the 30 Hz sync loop; double-click edits the value.
        ValueReadout panValueLabel;
        ValueReadout faderValueLabel;
        // Per-channel master meter levels: the master bus is always stereo,
        // so the strip always draws two L/R bars.
        float meterLevelL = 0.0f;
        float meterLevelR = 0.0f;
        std::unique_ptr<ProjectManager::UndoScope> undoScope;
        juce::Rectangle<int> preLabelArea;
        juce::Rectangle<int> postLabelArea;
        // Level-meter column carved out of the fader area's left edge.
        juce::Rectangle<int> meterArea;
    };

    // Header close / undock buttons (§5.13c/§6.6): 20×20, right-aligned in
    // the 24px header row — close at the right edge, undock to its left
    // (declared after the class definitions above).
    UndockButton undockButton;
    CloseButton closeButton;
    static constexpr int undockButtonSize = 20;

    // Track strips scroll horizontally (stripsViewport → stripsContainer →
    // TrackStrip); the master strip is a panel child, fixed at the right edge.
    // The container is declared before the viewport: the viewport's
    // destructor removes its (non-owned) content component, so it must die
    // first.
    StripsContainer stripsContainer;
    juce::Viewport stripsViewport;

    // Sizes the strips container (visible width, or the strips' total width
    // when they overflow) and lays the strips out inside it.
    void layoutStrips();
    // Brings the selected strip into the horizontal viewport: scrolls the
    // stripsViewport the smallest amount that makes the strip fully visible
    // (no-op when it already is). Used by setSelectedTrack — the selection
    // may arrive from the track list or the arrangement view while the strip
    // is scrolled out of view (UiDesign.md §6.6).
    void scrollStripIntoView(int trackId);

    std::vector<std::unique_ptr<TrackStrip>> strips;
    std::unique_ptr<MasterStrip> masterStrip;

    // The multi-select automation-curve deletion dialog opened by the strip
    // context menu (owned here so it outlives any single strip).
    std::unique_ptr<AutomationDeleteWindow> automationDeleteWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerPanel)
};
