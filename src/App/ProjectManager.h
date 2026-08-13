#pragma once
#include <JuceHeader.h>
#include <functional>
#include <map>
#include <set>
#include "../Audio/Engine.h"
#include "../PluginHost/PluginFactory.h"

// Project management: save / load the project as XML (ValueTree), bounce the
// current state to a WAV file, and import audio clips. File format: see
// docs/ProjectFileFormat.md.
//
// Project directory layout (saved projects): the .mxp lives at the root of a
// project directory together with an Audio/ folder holding copies of imported
// source files (the original bytes, never the resampled ones), a Cache/
// folder holding resampled SRC caches and a Peak/ folder holding waveform
// min/max caches. Clips inside the project directory are stored with paths
// relative to it; external sources keep absolute paths.
//
// Sample rate model: clips play at the device sample rate (the engine indexes
// sample buffers 1:1), so imported/resampled audio is always converted to the
// current device rate. The project sample rate is metadata that newProject()
// stores and that load() tries to enforce by re-initialising the audio device
// (falling back to the current device rate with a warning when unsupported).
//
// All methods must be called from control threads (message thread or RPC
// thread) with the transport stopped for load()/newProject(). Save reads the
// live engine state (tracks, clips, plugin instances + state + params,
// automation curves) and writes a <MixotypeProject> ValueTree; load rebuilds
// everything (tracks keep their original ids, plugins are re-instantiated by
// scanner id and restored via parameters + Base64 state + bypass).
class ProjectManager
{
public:
    ProjectManager(Engine& engine, PluginFactory& pluginFactory,
                   juce::AudioDeviceManager& deviceManager);
    ~ProjectManager();

    // Clears all tracks/automation and resets transport, then configures the
    // project metadata and tries to switch the audio device to `sampleRate`
    // (<= 0 keeps the current device rate; switch failure fails the call).
    // Requires stopped transport.
    juce::Result newProject(double sampleRate, int bitDepth);
    // Serialises the current engine state to the given .mxp file.
    juce::Result save(const juce::File& file);
    // Parses and applies a .mxp file. Requires stopped transport; missing
    // plugins/clips are skipped with a warning rather than failing the load.
    // Clips are placed as skeletons and their audio loads on the background
    // import thread (SRC cache + waveform peak cache), so opening never
    // blocks the message thread on the clip data. The audio device is
    // switched to the project sample rate when possible (failure only logs a
    // warning).
    juce::Result load(const juce::File& file);

    // Project metadata (persisted in the .mxp root; defaults to the current
    // device rate / 32-bit when the project has no setting).
    double getProjectSampleRate() const
    {
        return projectSampleRate > 0 ? projectSampleRate : engine.getEffectiveSampleRate();
    }
    int getBitDepth() const { return bitDepth; }
    // Whether imports copy the ORIGINAL source file into the project's Audio/
    // folder (project setting, default on; set in the New-Project dialog).
    bool getCopyAudioOnImport() const { return copyAudioOnImport; }
    void setCopyAudioOnImport(bool copy) { copyAudioOnImport = copy; }

    // Project duration (samples): the timeline's maximum display range
    // (Preferences > Projects edits the current project's value; persisted in
    // the .mxp root, see ProjectFileFormat.md). 0 = not set (derive from the
    // clip extents). Clips dragged beyond the duration grow it — the
    // persisted value is always max(duration, clip extents) (see
    // buildProjectTree). Setters mark the project dirty.
    juce::int64 getProjectDuration() const { return projectDuration; }
    void setProjectDuration(juce::int64 samples);

    // Sets the project bit depth (16/24/32; anything else clamps to 32) and
    // marks the project dirty (export default, persisted in the .mxp).
    void setBitDepth(int bits);
    // Sets the project sample rate and switches the audio device to it (the
    // same path newProject/load take); failure leaves the metadata unchanged
    // and returns the error.
    juce::Result setProjectSampleRate(double rate);

    // Bounce options. Defaults: whole project (durationSamples < 0 = project
    // length + 2 s tail) rendered from position 0, project bit depth and
    // sample rate.
    struct ExportOptions
    {
        juce::int64 durationSamples = -1; // -1 = project length + 2 s tail
        bool useLoopRange = false;        // render loopStart..loopEnd instead
        int bitDepth = 0;                 // 16/24/32; 0 = project bit depth
        double sampleRate = 0.0;          // 0 = project sample rate
        bool realTime = false;            // play through the device while recording
        bool muteOutput = false;          // real-time only: keep the device silent
    };
    // Offline bounce with the given options (bit depth 16/24/32; the target
    // sample rate is resampled from the rendered playback-rate audio). No
    // default argument here: ExportOptions is a nested aggregate with default
    // member initialisers, which GCC (unlike MSVC) refuses to value-initialise
    // inside the enclosing class ("default member initializer required before
    // the end of its enclosing class"). Callers pass explicit options.
    // `progress` (if given) reports 0..1 from the calling thread — the render
    // phase covers 0..95%, the re-encode finishes at 100%. Returning false
    // cancels the export: the render stops and the temporary render file (and
    // any partially written target) is deleted. The UI path runs the export on
    // a worker thread and forwards this to the progress window via callAsync;
    // it must be cheap (no UI work).
    juce::Result exportAudio(const juce::File& file, const ExportOptions& options,
                             const std::function<bool(double)>& progress = {});

    // Imports an audio file as a clip on a track (shared by the UI and the
    // clip.import RPC): when the project has a directory and the source lies
    // outside it, the original file is copied into Audio/ first; the audio is
    // then loaded resampled to the playback sample rate (SRC cache under
    // Cache/). Returns the new clip index, or -1 on failure.
    int importClip(int trackId, const juce::File& source,
                   juce::int64 startTime, float level);

    // The final stored path a dropped file will take, decided BEFORE the
    // background import runs so a save during the load already writes the
    // final path (no stale-absolute-path window): when the import policy
    // copies, this is the reserved Audio/ destination as a project-relative
    // path (e.g. "Audio/Clean (2).wav"); otherwise the source's own path
    // (absolute when external, relative when already inside the project).
    juce::String reserveImportPath(const juce::File& source) const;

    // ---- Async import (drag & drop / project open) ----
    // The UI adds a skeleton clip (Clip::loading = true, no samples) right
    // away; the heavy work — copying the original into Audio/, resampling to
    // the playback rate and filling the waveform peak cache — runs on
    // background worker threads (numImportWorkers of them, one file at a time
    // per worker), so dropping many files or opening a big project never
    // freezes the message thread. Each finished clip is swapped in on the
    // message thread. Call this from a periodic UI timer (the arrangement
    // view): it queues every skeleton clip that is not queued yet, which also
    // re-queues skeletons restored by undo/redo and created by project open
    // (those never pass through the drop handler again). Stored clip paths
    // are resolved against the project directory (see resolveProjectFile).
    void scanAndEnqueueLoadingClips();

    // Resolves a stored clip path: relative paths are relative to the project
    // directory (currentFile's parent), absolute paths are used as-is.
    juce::File resolveProjectFile(const juce::String& storedPath) const;
    // The project's Audio/ folder (created on demand), or an invalid File when
    // the project has no directory yet (unsaved).
    juce::File getAudioFolder() const;
    // The project's SRC cache folder (created on demand), or an invalid File
    // when the project has no directory yet (unsaved).
    juce::File getCacheFolder() const;
    // The project's waveform peak cache folder (created on demand), or an
    // invalid File when the project has no directory yet (unsaved).
    juce::File getPeakFolder() const;

    // Locked copy: currentFile is written by load()/save()/newProject()/
    // closeProject(), which may run on an RPC thread while the message
    // thread's 30 Hz clip scan reads it (resolveProjectFile and the folder
    // getters use it too).
    juce::File getCurrentFile() const
    {
        const juce::ScopedLock lock(currentFileLock);
        return currentFile;
    }

    // Project display name (persisted in the .mxp root element; default
    // "Mixotype Project"). Control threads only.
    const juce::String& getProjectName() const { return projectName; }
    void setProjectName(const juce::String& newName) { projectName = newName; }

    // max(clip.start + clip.length) + 2 s of tail, in samples (exposed for the
    // project.getInfo RPC method and the transport info).
    juce::int64 getProjectLength() const { return calculateProjectLength(); }

    // True while a project is open (created via newProject / loaded via load).
    // Without a project the app shows the welcome page; closeProject() returns
    // to that state.
    bool isProjectOpen() const { return projectOpen; }
    // Number of skeleton clips whose audio has not finished loading yet
    // (project open / undo-restored skeletons plus queued drag-drop imports).
    // Zero when no project is open. Backs project.getLoadStatus: the AI waits
    // for fullyLoaded before starting to mix. Control threads only.
    int getPendingClipCount() const;
    // Number of not-yet-instantiated plugin skeletons across all tracks
    // including the master bus (project open / undo restore; the message
    // thread instantiates them one per UI tick). Zero when no project is open.
    int getPendingPluginCount() const;
    // Closes the current project: clears the engine (tracks/automation/
    // transport) and all project metadata, entering the no-project state.
    // Unlike newProject() it creates nothing and never switches the audio
    // device. Requires a stopped transport.
    void closeProject();

    // ---- Clean unused files (Project menu "Clean Cache...") ----
    // What a cache-clean pass removed (or would remove): per-folder file
    // counts and the total freed bytes.
    struct CleanSummary
    {
        int audioFiles = 0;
        int cacheFiles = 0;
        int peakFiles = 0;
        juce::int64 freedBytes = 0;
        int totalFiles() const { return audioFiles + cacheFiles + peakFiles; }
    };

    // Scans Audio/, Cache/ and Peak/ for files not referenced by the current
    // project state or by any undo/redo snapshot and reports them without
    // deleting (the menu's confirmation preview). Requires a saved project (a
    // project directory). Control threads only.
    juce::Result previewUnusedFiles(CleanSummary& summary) const;
    // Deletes exactly those files (re-scanned, so a snapshot created between
    // the preview and the delete protects its files too). Returns the removal
    // summary. Control threads only.
    juce::Result cleanUnusedFiles(CleanSummary& summary);

    // True once any undoable mutation happened after the last save/load/new;
    // never dirty while no project is open.
    bool isDirty() const { return dirty && projectOpen; }

    // ---- Undo / redo (snapshot based) ----
    // beginUndoAction() must be called before a mutation (e.g. at the start of
    // a drag); endUndoAction() after it. Calling begin again without an end
    // finalises the previous action with the current state. Prefer the RAII
    // UndoScope wrapper below so the pairing cannot be forgotten.
    void beginUndoAction();
    void endUndoAction();
    void undo();
    void redo();
    bool canUndo() const { return !undoStack.empty(); }
    bool canRedo() const { return !redoStack.empty(); }

    // RAII undo pairing: begin on construction, end on destruction. Use a
    // local for one-shot edits, or a std::unique_ptr member for drags whose
    // begin/end live in different callbacks (onDragStart/onDragEnd).
    class UndoScope
    {
    public:
        explicit UndoScope(ProjectManager& pm) : manager(pm) { manager.beginUndoAction(); }
        ~UndoScope() { manager.endUndoAction(); }
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UndoScope)
    private:
        ProjectManager& manager;
    };

    // Wires a slider drag to an UndoScope: onDragStart opens the action,
    // onDragEnd closes it, so the whole gesture is one undo step. `scope`
    // must be a member std::unique_ptr (it must outlive the slider).
    static void attachUndoGesture(juce::Slider& slider, ProjectManager& pm,
                                  std::unique_ptr<UndoScope>& scope);

    // Snapshot of the whole project as XML (used for undo and dirty checks).
    juce::String captureStateXml() const;
    // Applies a snapshot. Requires stopped transport (same constraint as load).
    juce::Result restoreStateXml(const juce::String& xml);

    // ---- View state (.mxp only, deliberately NOT in undo snapshots) ----
    // The timeline zoom scale and the per-track lane heights are UI state
    // persisted in the .mxp so a saved project reopens with the same view
    // (ProjectFileFormat.md §2/§4). The host UI (MainContent) registers these
    // callbacks; without them (headless) the view state is omitted from save
    // and ignored on load.
    //   viewStateBuilder — annotates the project tree built by save() with
    //     the view state. May run on any thread (RPC project.save); the
    //     arrangement view serves it from a locked snapshot.
    //   viewStateApplier — called after a successful load() with the loaded
    //     tree and file, so the UI can apply the view state on the message
    //     thread (and skip it when a newer project took over meanwhile).
    std::function<void(juce::ValueTree& root)> viewStateBuilder;
    std::function<void(const juce::ValueTree& root, const juce::File& loadedFile)>
        viewStateApplier;

private:
    // One queued background import: the skeleton clip's position plus the
    // policy/folders/rate captured at enqueue time (the project may change
    // while the file loads; the entry then works against its own snapshot).
    struct PendingImport
    {
        int trackId = -1;
        int clipIndex = -1;
        juce::File source;      // original file (copied into Audio/ on load)
        juce::File projectDir;  // the .mxp's parent (empty when unsaved)
        juce::File audioFolder; // projectDir/Audio (created on demand)
        juce::File cacheFolder; // projectDir/Cache (created on demand)
        juce::File peakFolder;  // projectDir/Peak (created on demand)
        // Reserved Audio/ destination for drag-drop imports (the skeleton's
        // filePath, resolved against projectDir); the copy goes here instead
        // of re-running getNonexistentSibling on the worker, so the file on
        // disk always matches the path already written into the project file.
        // Invalid when there is nothing to copy.
        juce::File destFile;
        bool copyAudio = true;
        // Drag-drop imports copy the original into Audio/; project-open and
        // undo/redo skeletons reference existing files and must not (see
        // Clip::copyOnImport).
        bool copyOnImport = false;
        double targetRate = 0.0;
        // Authoritative clip length from the project file (open/undo
        // skeletons: clips may be trimmed or extend past the source end);
        // -1 = fill from the loaded buffer (drag-drop skeletons).
        juce::int64 savedLength = -1;
    };

    // Worker thread: processes the shared queue (file I/O + SRC never on the
    // message thread). numImportWorkers instances run in parallel - loading
    // is CPU/disk bound, so several workers cut the full-load wait for a big
    // project. Started in the constructor, stopped in the destructor.
    class ImportLoader : public juce::Thread
    {
    public:
        explicit ImportLoader(ProjectManager& managerRef)
            : juce::Thread("Audio Import"), manager(managerRef) {}
        void run() override { manager.runImportLoader(*this); }
    private:
        ProjectManager& manager;
    };

    // Parallel import workers (see ImportLoader above).
    static constexpr int numImportWorkers = 4;
    void runImportLoader(ImportLoader& self);
    void processImport(const PendingImport& job);
    PendingImport makePendingImport(int trackId, int clipIndex, const juce::File& source);

    std::deque<PendingImport> importQueue;
    // (trackId, clipIndex) pairs that are queued or currently being loaded.
    // The queue alone cannot deduplicate: a worker pops a job before the
    // clip is filled (setClipDataOnTrack runs later on the message thread),
    // so a scan in between would enqueue the same skeleton again - each
    // duplicate processing re-ran the import (copy + SRC + peaks). Guarded
    // by importQueueLock; cleared on applyProjectTree so stale entries from
    // a previous project never block the new one's skeletons.
    std::set<std::pair<int, int>> importingClips;
    juce::CriticalSection importQueueLock;
    std::vector<std::unique_ptr<ImportLoader>> importLoaders;

    // ---- Deferred plugin instantiation (project open) ----
    // One entry per restored plugin skeleton, consumed by the 30 Hz scan
    // timer one at a time: VST3 creation must run on the message thread, and
    // doing it inside project open would freeze the UI for the creation time
    // of the slowest plugin. The saved params/state live in the Track's
    // skeleton entry (so undo snapshots and saves stay complete); this queue
    // only tracks what to instantiate next. Pushed by applyProjectTree (which
    // runs on the message thread for UI loads and on an RPC thread for
    // project.load) and popped by the message-thread scan, so it carries its
    // own lock like importQueue.
    struct PendingPlugin
    {
        int trackId = -1;
        bool postFader = false;
        // Locates the skeleton by id, not by chain index: the chain may be
        // reordered (movePlugin) while the plugin is still loading.
        juce::String pluginId;
    };
    std::deque<PendingPlugin> pendingPlugins;
    juce::CriticalSection pendingPluginsLock;
    // Instantiates the next pending plugin skeleton (createPlugin + fill +
    // graph rebuild) on the message thread; called from the 30 Hz scan.
    void processNextPendingPlugin();

    // Undo/redo fast restore: engine state still in memory, pooled by
    // restoreStateXml before applyProjectTree clears the tracks. A restored
    // snapshot reuses it instead of re-loading every clip from disk and
    // re-creating every plugin - the old path made undo look exactly like
    // reopening the project (skeletons flashed in one by one and the
    // "Loading Plugins" dialog popped). Project load() passes no pool: the
    // incoming project lives in a different directory, so clip-path identity
    // does not hold, and its plugins must be instantiated fresh.
    struct RestorePool
    {
        // Resolved clip path -> loaded audio (shared, never copied).
        struct PooledClip
        {
            std::shared_ptr<juce::AudioBuffer<float>> samples;
            std::shared_ptr<ClipPeaks> peaks;
        };
        std::map<juce::String, PooledClip> clips;
        // Live plugin instances moved out of their entries (see
        // Engine::takeAllLivePluginInstances); entries no restored skeleton
        // claims are retired via Engine::retirePluginInstances.
        std::vector<Track::PooledPluginInstance> plugins;
    };

    // Builds the ValueTree from the live engine state (message thread).
    juce::ValueTree buildProjectTree() const;
    // Recreates engine state from a parsed ValueTree (message thread). Clips
    // are placed as skeletons (loading = true); the background import thread
    // fills in their audio via scanAndEnqueueLoadingClips. `pool` (undo/redo
    // restore only) carries the clip audio and plugin instances still in
    // memory, so the restore reuses them instead of re-reading every clip
    // from disk and re-creating every plugin (see restoreStateXml).
    juce::Result applyProjectTree(const juce::ValueTree& tree, RestorePool* pool = nullptr);
    // Pushes the pending action (before+after) onto the undo stack.
    void pushUndoEntry(const juce::String& before, const juce::String& after);
    // Shared scan behind previewUnusedFiles / cleanUnusedFiles: collects every
    // clip path referenced by the current state and by all undo/redo
    // snapshots, then removes the Audio//Cache//Peak/ files that match none
    // of them (deleting them when `remove` is set, counting them otherwise).
    juce::Result collectUnusedFiles(CleanSummary& summary, bool remove) const;
    // max(clip.start + clip.length) + 2 s of tail, in samples.
    juce::int64 calculateProjectLength() const;
    // max(clip.start + clip.length) across all tracks, in samples.
    juce::int64 maxClipEnd() const;
    // Re-initialises the audio device at targetRate; ok when already there or
    // unsupported rates fall back gracefully.
    juce::Result switchDeviceToSampleRate(double targetRate);

    Engine& engine;
    PluginFactory& pluginFactory;
    juce::AudioDeviceManager& deviceManager;
    // currentFile is shared between the message thread (30 Hz clip scan,
    // UI imports) and RPC threads (project.load/save/new/close write it).
    // All reads/writes go through currentFileLock.
    mutable juce::CriticalSection currentFileLock;
    juce::File currentFile;
    juce::String projectName = "Mixotype Project";
    double projectSampleRate = 0.0; // 0 = not set; getProjectSampleRate falls back
    juce::int64 projectDuration = 0; // 0 = not set; timeline derives from clips
    int bitDepth = 32;
    bool copyAudioOnImport = true;
    bool dirty = false;
    bool projectOpen = false; // false = no-project state (welcome page)

    // Undo state: pairs of project snapshots (before / after). A "pending"
    // action is one whose after-state has not been captured yet. The redo
    // stack only needs the after-states (redo re-captures the current state).
    std::vector<std::pair<juce::String, juce::String>> undoStack;
    std::vector<juce::String> redoStack;
    struct PendingAction
    {
        juce::String before;
        bool active = false;
    };
    PendingAction pending;
    static constexpr int maxUndoEntries = 60;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ProjectManager)
};
