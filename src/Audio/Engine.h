#pragma once
#include <JuceHeader.h>
#include "Track.h"
#include "AutomationSystem.h"
#include "../Utils/AudioCommandQueue.h"
#include "../Utils/LevelDetector.h"
#include "../Utils/RingBuffer.h"
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

class AudioMonitor;

// The central audio engine: owns the AudioProcessorGraph, routes tracks (with
// their clip playback and plugin chains) to the master bus, and drives
// processing from the audio device callback.
//
// Thread model:
//   - Graph topology changes (track/plugin add-remove) happen on control
//     threads; the graph's render-sequence exchange makes them audio-safe.
//   - Automation commands from control threads travel through the lock-free
//     AudioCommandQueue and are applied by the audio thread at block start.
//   - Removed tracks / clips / plugin instances are destroyed lazily after
//     the audio thread has switched to the rebuilt graph (graveyards + timer).
class Engine : public juce::AudioIODeviceCallback,
               private juce::Timer
{
public:
    Engine();
    ~Engine();

    void initialise(juce::AudioDeviceManager& deviceManager);
    void shutdown();

    // Track management (control threads)
    // The master bus is a Track with this fixed id (a group-type summing bus
    // whose signal goes straight to the output device). It is created at
    // initialise(), survives clearAllTracks(), and never appears in
    // getAllTracks() / RPC track lists - the UI renders it via the master
    // strip, and project serialisation iterates getAllTracksIncludingMaster.
    static constexpr int masterTrackId = -1;

    // Creates a track with the next free id. `insertAfterId` optionally
    // places the new track directly below the given existing track in the
    // track order (the track list rows, lanes and mixer strips all follow
    // the vector order); -1 (the default) appends at the end. The anchor
    // must be a user track - the master bus (id masterTrackId) is not a
    // valid anchor and falls back to appending.
    Track* addTrack(Track::Type type = Track::Type::Audio, int insertAfterId = -1);
    // Same, with an explicit id instead of the next free one (no default on
    // insertAfterId: it would shadow the two-argument overload above).
    Track* addTrack(Track::Type type, int explicitId, int insertAfterId);
    // Bulk creation for drag & drop: creates `count` tracks with ONE
    // topology update at the end (per-track rebuilds would stall the UI when
    // dropping many files onto an empty arrangement). Tracks get consecutive
    // ids and are appended at the end of the order.
    std::vector<Track*> addTracks(int count, Track::Type type = Track::Type::Audio);
    // Bulk creation with explicit (id, type) specs (project load / undo
    // restore, which must keep the saved ids): ONE topology update instead of
    // one full graph rebuild per track, which would make the load O(tracks^2).
    // Ids already in use (e.g. the master bus) are skipped.
    std::vector<Track*> addTracksWithIds(const std::vector<std::pair<int, Track::Type>>& specs);
    void removeTrack(int trackId);
    // Moves a track in the user track order (the order getAllTracks reports
    // — the track list rows, lanes and mixer strips all follow it) so its
    // position becomes `newIndex` (0-based). The master bus keeps its fixed
    // position. Returns false when the track is missing or already at that
    // index (no graph rebuild in that case).
    bool moveTrack(int trackId, int newIndex);
    void clearAllTracks();
    Track* getTrack(int trackId);
    Track* getMasterTrack();
    int getNumTracks() const;
    std::vector<Track*> getAllTracks();
    // All tracks including the master bus (project save/undo snapshots).
    std::vector<Track*> getAllTracksIncludingMaster();

    // Output routing (control threads). The target must be -2 (<None>, no
    // output), -1 (master bus) or a group/FX track's id; invalid targets
    // (missing track, audio/MIDI target, self or a routing cycle) are
    // silently rejected.
    void setTrackOutput(int trackId, int outputTargetId);
    int getTrackOutput(int trackId) const;

    // Sends (control threads). A send copies the track's post-plugins /
    // pre-fader signal into a destination (-1 = master, or a group/FX
    // track's id). The destination must differ from the track's output
    // target and must not create a routing cycle. addSend returns the new
    // send index, or -1 when rejected.
    int addSendToTrack(int trackId, int targetId);
    bool removeSendFromTrack(int trackId, int index);
    bool setSendTargetOnTrack(int trackId, int index, int targetId);
    std::vector<int> getSendTargetsOfTrack(int trackId);

    // Force a graph rebuild on the message thread; used after batch-restoring
    // routing state (project load) when per-call rebuilds would be premature.
    void requestGraphRebuild();

    // Plugin chains (control threads). The pre-fader chain processes before
    // the track's fader (TrackBaseNode), the post-fader chain after it.
    int addPluginInstanceToTrack(int trackId, std::unique_ptr<juce::AudioProcessor> instance,
                                 const juce::String& pluginId);
    void removePluginFromTrack(int trackId, int index);
    void setPluginBypass(int trackId, int index, bool bypass);
    bool movePluginOnTrack(int trackId, int index, int delta);
    // Absolute reorder (drag-to-reorder, RPC `plugin.setIndex`): moves the
    // plugin from fromIndex to toIndex in one topology update, bubbling across
    // the chain so the automation param ids / curve data follow the instance
    // (same result as repeated Move Up/Down menu actions, but a single graph
    // rebuild). Strictly validated: out-of-range returns false.
    bool reorderPluginOnTrack(int trackId, int fromIndex, int toIndex);

    int addPostFaderPluginToTrack(int trackId, std::unique_ptr<juce::AudioProcessor> instance,
                                  const juce::String& pluginId);
    void removePostFaderPluginFromTrack(int trackId, int index);
    void setPostFaderPluginBypass(int trackId, int index, bool bypass);
    bool movePostFaderPluginOnTrack(int trackId, int index, int delta);
    bool reorderPostFaderPluginOnTrack(int trackId, int fromIndex, int toIndex);

    // ---- Deferred plugin instantiation (project open) ----
    // Project open must not block the message thread on slow VST3 creation,
    // so the project tree is restored as plugin skeletons (no instance, saved
    // params/state attached) and the message thread instantiates them one at
    // a time afterwards. Placing a skeleton does NOT trigger a graph rebuild
    // (the graph skips instance-less entries and nothing references it yet);
    // fillPluginSkeletonOnTrack rebuilds once the instance is in place. The
    // message thread only - VST3 creation must run there.
    int addPluginSkeletonToTrack(int trackId, const juce::String& pluginId,
                                 const std::vector<std::pair<int, float>>& savedParams,
                                 const juce::MemoryBlock& savedState);
    int addPostFaderPluginSkeletonToTrack(int trackId, const juce::String& pluginId,
                                          const std::vector<std::pair<int, float>>& savedParams,
                                          const juce::MemoryBlock& savedState);
    // Fills the skeleton for pluginId (restoring its saved params/state) and
    // rebuilds the graph so the plugin node appears. Located by pluginId, not
    // index - the chain may be reordered while the plugin is loading. Returns
    // false (and the instance is destroyed) when the skeleton is gone - e.g.
    // an undo/redo or a removal replaced it.
    bool fillPluginSkeletonOnTrack(int trackId, bool postFader, const juce::String& pluginId,
                                   std::unique_ptr<juce::AudioProcessor> plugin);
    // Removes the first unfilled skeleton for pluginId after a failed
    // instantiation; no graph rebuild (the skeleton was never in the graph).
    void removePluginSkeletonFromTrack(int trackId, bool postFader, const juce::String& pluginId);

    // ---- Undo/redo plugin reuse (fast restore) ----
    // Restoring an undo/redo snapshot must not re-instantiate every plugin
    // (VST3 creation is slow and pops the "Loading Plugins" dialog on every
    // undo): takeAllLivePluginInstances() moves every live instance out of
    // its entry so restoreStateXml can re-fill the restored skeletons with
    // them instead (matched by track / chain / pluginId). Requires a stopped
    // transport. The entries keep their bypass flags, which die with the
    // track. Instances no restored skeleton claimed must go back through
    // retirePluginInstances() - the old graph sequence may still reference
    // them until it is retired, so they must not be destroyed immediately.
    std::vector<Track::PooledPluginInstance> takeAllLivePluginInstances();
    // Retires pooled instances that ended up unmatched (see above), lazily,
    // after the audio thread has switched to the rebuilt graph.
    void retirePluginInstances(std::vector<std::unique_ptr<juce::AudioProcessor>> instances);

    // Clips (control threads; the caller loads the audio data)
    bool addClipToTrack(int trackId, const Clip& clip);
    bool removeClipFromTrack(int trackId, int index);
    // Move/trim: replaces the clip's start and length in one atomic update.
    bool resizeClipOnTrack(int trackId, int index, juce::int64 newStart, juce::int64 newLength);
    bool setClipLevelOnTrack(int trackId, int index, float level);
    bool setClipFadesOnTrack(int trackId, int index, int fadeInSamples, int fadeOutSamples);
    bool setClipMutedOnTrack(int trackId, int index, bool muted);
    bool setClipReversedOnTrack(int trackId, int index, bool reversed);
    bool setClipFadeCurveOnTrack(int trackId, int index, int curve);
    bool normalizeClipOnTrack(int trackId, int index, float targetDb);
    bool createCrossfadeOnTrack(int trackId, int indexA, int indexB);
    // Gain envelope editing (upsert/remove by clip-relative time; clear).
    bool setClipEnvelopePointOnTrack(int trackId, int index, juce::int64 time, float gain);
    bool removeClipEnvelopePointOnTrack(int trackId, int index, juce::int64 time);
    bool clearClipEnvelopeOnTrack(int trackId, int index);
    // Gain adjustment switch: enabling seeds a flat unity envelope when the
    // clip has no points yet; disabling keeps the points but makes the
    // envelope inert (no gain change, no drawn polyline).
    bool setClipEnvelopeEnabledOnTrack(int trackId, int index, bool enabled);
    // Offline content processing (bakes a new buffer; see Track::stretchClip).
    bool stretchClipOnTrack(int trackId, int index, double factor);
    bool pitchShiftClipOnTrack(int trackId, int index, double semitones);
    // Splits the clip at splitTime (timeline sample position); returns the
    // new (second-half) clip's index, or -1 when the split is invalid.
    int splitClipOnTrack(int trackId, int index, juce::int64 splitTime);
    // Fills in the audio of a skeleton clip after its background import
    // finished (message thread; no-ops when the clip is no longer pending).
    bool setClipDataOnTrack(int trackId, int index,
                            std::shared_ptr<juce::AudioBuffer<float>> samples,
                            std::shared_ptr<ClipPeaks> peaks,
                            const juce::String& filePath, juce::int64 length);

    // Master bus. Volume/pan/mute/solo live on the master Track (id
    // masterTrackId); the fader/pan are applied by its TrackBaseNode. The
    // master peak is measured after the whole chain (incl. post-fader
    // plugins) by the audio callback, not by the gain node.
    void setMasterVolume(float volume);
    float getMasterVolume() const;
    void setMasterMute(bool muted);
    bool isMasterMuted() const;
    void setMasterSolo(bool soloed);
    bool isMasterSoloed() const;
    void setMasterPan(float pan);
    float getMasterPan() const;
    // Windowed level (RMS over a ~300 ms detection window) of the master bus,
    // measured by the audio callback after the whole chain (UI meter / RPC).
    // Master bus output levels (windowed per-channel RMS, the same
    // measurement as the per-track fader nodes). getMasterPeak() is the max
    // across channels (what the RPC reports); getMasterPeakL/R feed the
    // master strip's split stereo meter bars.
    float getMasterPeak() const
    {
        return juce::jmax(masterPeakL.load(std::memory_order_relaxed),
                          masterPeakR.load(std::memory_order_relaxed));
    }
    float getMasterPeakL() const { return masterPeakL.load(std::memory_order_relaxed); }
    float getMasterPeakR() const { return masterPeakR.load(std::memory_order_relaxed); }

    // Transport
    void play();
    void stop();
    void pause();
    bool isPlaying() const { return playing.load(); }
    void setPosition(juce::int64 samplePosition);
    juce::int64 getPosition() const { return position.load(); }
    void setBPM(double bpm);
    double getBPM() const { return bpm.load(); }

    // Loop region: live playback wraps back to loopStart once the position
    // reaches loopEnd. Setting loopEnd <= loopStart disables the wrap.
    void setLoopEnabled(bool enabled);
    bool isLoopEnabled() const { return loopEnabled.load(); }
    void setLoopRegion(juce::int64 startSample, juce::int64 endSample);
    juce::int64 getLoopStart() const { return loopStart.load(); }
    juce::int64 getLoopEnd() const { return loopEnd.load(); }

    // Project duration (samples): the transport stops when the playhead
    // reaches the end of the timeline (max(duration, last clip) +
    // timelineTailSeconds of empty timeline), so playback never runs past
    // the visible range. Pushed by ProjectManager whenever the project's
    // duration changes (new/load/undo/settings); the audio thread derives
    // the clip end from its immutable snapshot.
    void setProjectDuration(juce::int64 samples)
    {
        projectDuration.store(juce::jmax<juce::int64>(0, samples), std::memory_order_relaxed);
    }
    juce::int64 getProjectDuration() const { return projectDuration.load(); }
    // Empty-timeline tail after the project end: the display range and the
    // transport stop bound (both use the same constant).
    static constexpr int timelineTailSeconds = 60;

    // Time signature (used by the ruler / snap grid)
    void setTimeSignature(int numerator, int denominator);
    int getTimeSignatureNum() const { return timeSigNum.load(); }
    int getTimeSignatureDen() const { return timeSigDen.load(); }

    // Latency (device latency + graph latency compensation)
    int getLatencySamples() const;

    double getSampleRate() const { return sampleRate.load(); }
    // Sample rate with the 44100 Hz pre-device fallback (UI time conversion).
    double getEffectiveSampleRate() const
    {
        const double rate = sampleRate.load();
        return rate > 0 ? rate : 44100.0;
    }
    int getBlockSize() const { return blockSize; }

    // Audio output monitoring. The monitor is written from the audio thread
    // with the master-bus output whenever it is set and monitoring is enabled.
    void setAudioMonitor(AudioMonitor* monitor) { audioMonitor.store(monitor, std::memory_order_relaxed); }

    // Automation
    AutomationSystem& getAutomation() { return automation; }

    // Control-thread command delivery (spec S6 lock-free queue); the command
    // is moved in so the paramId String is not copied.
    bool enqueueCommand(AudioCommand&& cmd);

    // Offline render of the current project state to a WAV file.
    // numSamples is the total length to render; the transport position is
    // advanced during rendering and automation is applied. `progress` (if
    // given) is called from the rendering thread once per block with the
    // fraction 0..1; it must be cheap (no UI work — callAsync to the message
    // thread when driving a progress window).
    // Offline render of numSamples to a float32 WAV at the playback sample
    // rate; requires a stopped transport (the rendering flag isolates the
    // device callback). `progress` (if given) is called once per block from
    // this thread with 0..1 — returning false aborts the render (the caller
    // cleans up the partial file, e.g. a user-cancelled export).
    juce::Result renderToFile(const juce::File& file, juce::int64 numSamples,
                              const std::function<bool(double)>& progress = {});

    // Real-time render (mainstream-DAW "real-time export"): the project plays
    // through the audio device at normal speed — plugins, automation and
    // metering behave exactly like live playback — while the master output is
    // recorded to a float32 WAV at the playback sample rate. The position must
    // be pre-set to the render start (setPosition) and the transport stopped;
    // playback starts audibly, the loop region does not wrap for the render
    // range, and the transport stops exactly at the export end. `muteOutput`
    // keeps the device silent while recording (the master meter and the
    // audio monitor still see the signal). The audio callback pushes each
    // block into a pre-allocated ring (zero I/O on the audio thread); this
    // thread drains the ring to disk, so a stall (stopped transport/device)
    // aborts instead of hanging. `progress` behaves like renderToFile's.
    juce::Result renderToFileRealTime(const juce::File& file, juce::int64 numSamples,
                                      bool muteOutput,
                                      const std::function<bool(double)>& progress = {});

    // AudioIODeviceCallback
    void audioDeviceIOCallbackWithContext(const float* const* inputChannelData,
                                          int numInputChannels,
                                          float* const* outputChannelData,
                                          int numOutputChannels,
                                          int numSamples,
                                          const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    // Access for Control API
    juce::AudioProcessorGraph& getGraph() { return graph; }

private:
    // Creates one track and inserts it into the track vector: directly below
    // the track with id `insertAfterId` when that anchor exists, otherwise
    // appended at the end. engineLock must be held (shared by addTrack and
    // addTracks); returns the new track.
    Track* createTrackLocked(Track::Type type, int explicitId, int insertAfterId);

    // ---- Automation targets ----
    // The audio thread cannot take controlLock to read Track::plugins /
    // Track::sends, so the graph build publishes a lock-free snapshot of the
    // plugin parameters and send levels alongside the track pointers. All
    // pointers are stable for the snapshot's lifetime: plugin instances and
    // send atomics are retired (graveyard) only after the audio thread has
    // switched to a newer snapshot (see rebuildTrackSnapshot / flushRetired).
    struct PluginAutomationTarget
    {
        juce::AudioProcessorParameter* param = nullptr; // plugin-owned, stable
        juce::String paramId;  // "plugin:<i>:<p>" prebuilt (audio-thread zero-alloc)
    };

    struct SendAutomationTarget
    {
        int targetId = -1;                     // SendEntry::targetId (-1 = master)
        std::atomic<float>* volume = nullptr;  // SendEntry::volume.get()
        std::atomic<float>* pan = nullptr;     // SendEntry::pan.get()
        std::atomic<bool>* muted = nullptr;    // SendEntry::muted.get()
        juce::String volumeParamId;            // "send:<i>:volume" prebuilt
        juce::String panParamId;               // "send:<i>:pan" prebuilt
        juce::String muteParamId;              // "send:<i>:mute" prebuilt
    };

    // One snapshot per track, parallel to TrackArray::tracks. Built on the
    // message thread during the graph rebuild; read lock-free by the audio
    // thread in updateAutomation().
    struct TrackAutomationSnapshot
    {
        std::vector<PluginAutomationTarget> pluginTargets;           // pre-fader chain
        std::vector<PluginAutomationTarget> postFaderPluginTargets;  // post-fader chain
        std::vector<SendAutomationTarget> sendTargets;
    };

    // An immutable snapshot of the track pointers, published for the audio
    // thread via an atomic swap (same pattern as Track's clip lists).
    struct TrackArray
    {
        std::vector<Track*> tracks;
        std::vector<std::unique_ptr<TrackAutomationSnapshot>> automationSnapshots;
    };

    // Real-time export capture (see renderToFileRealTime): the audio callback
    // writes the interleaved master output into the ring (same SPSC protocol
    // as the audio monitor); the export thread drains it to the WAV file. The
    // ring and the interleave scratch are pre-allocated here — the audio
    // thread never allocates. Allocated on the export thread and retired
    // through the block-count graveyard once the callback stopped referencing
    // it (the same pattern as every object the audio thread touches).
    struct RealTimeExportCapture
    {
        RealTimeExportCapture(int channels, double rate, int maxBlockSize)
            : ring((size_t) channels * (size_t) (rate * captureSeconds)),
              interleaved((size_t) channels * (size_t) maxBlockSize),
              numChannels(channels)
        {
        }
        RingBuffer<float> ring;           // interleaved float32, 2 s capacity
        std::vector<float> interleaved;   // audio-thread interleave scratch
        int numChannels = 0;
        std::atomic<bool> overflow{false}; // ring overflow / oversized block
        static constexpr double captureSeconds = 2.0;
    };

    void rebuildGraph();
    // The AudioProcessorGraph requires topology updates on the message thread
    // (its async update mechanism runs there). Runs op on the message thread
    // and waits for completion when called from RPC threads.
    void runTopologyUpdate(const std::function<void()>& op);
    // Creates (or replaces) a float32 WAV writer over `file`; the existing
    // file is removed first — JUCE 9's createOutputStream opens in append
    // mode (Agents.md §6.5). Returns nullptr when the file cannot be created.
    // Shared by the offline and the real-time render.
    std::unique_ptr<juce::AudioFormatWriter> createFloat32WavWriter(
        const juce::File& file, double rate, int numChannels);
    // Audio thread only: interleaves the first n samples of each channel of
    // `buffer` into the capture's pre-allocated scratch and pushes them into
    // the export ring (zero allocation). A ring that cannot take the whole
    // block marks the capture overflowed — dropping audio would corrupt the
    // export silently, so the export thread aborts on the flag.
    void writeRealTimeCaptureBlock(RealTimeExportCapture& capture,
                                   const juce::AudioBuffer<float>& buffer, int n);
    // Message-thread sweep (called from timerCallback with engineLock held):
    // plugins may report or change their latency after the graph was built
    // (VST3 kLatencyChanged, or a latency that only appears after the first
    // process call). The graph's render sequence - and with it the per-path
    // delay compensation - is rebuilt only on topology changes, so a latency
    // that never triggers a rebuild leaves the plugin's track audibly late.
    // Compares each instance's current latency against the values recorded at
    // the last build and rebuilds when they differ (the rebuild re-reads the
    // latencies in prepareToPlay, so the new sequence compensates).
    void checkPluginLatencyChanges();
    void connectNodes(const juce::AudioProcessorGraph::Node::Ptr& source,
                      const juce::AudioProcessorGraph::Node::Ptr& dest);
    // Cycle detection for output routing. Must be called with engineLock held;
    // returns true if making `sourceId` route to `targetId` would create a
    // cycle (i.e. sourceId is already reachable downstream of targetId).
    bool wouldCreateRoutingCycle(int sourceId, int targetId) const;
    void rebuildTrackSnapshot();
    void timerCallback() override;
    void updateAutomation();
    // Audio-thread only: before an automationClear erases a curve, settle the
    // parameter at the curve's first point (the value the curve starts at is
    // the value it leaves behind). Lock-free, like updateAutomation.
    void settleAutomationParam(int trackId, const juce::String& paramId);
    void drainCommandQueue();
    bool applyCommand(const AudioCommand& cmd);

    juce::AudioProcessorGraph graph;
    juce::AudioProcessorGraph::Node::Ptr outputNode;

    // Serialises control-thread mutations (UI + RPC clients). The audio
    // thread never takes this lock.
    juce::CriticalSection engineLock;

    std::vector<std::unique_ptr<Track>> tracks;      // control thread only
    std::vector<std::unique_ptr<Track>> graveyard;
    std::atomic<juce::int64> graveyardClearAfterBlock{0};
    std::atomic<juce::int64> audioBlockCount{0};

    // Instances pooled for an undo/redo restore that no restored skeleton
    // claimed: destroyed lazily like the track graveyard (the old graph
    // sequence may still reference them until it is retired).
    std::vector<std::unique_ptr<juce::AudioProcessor>> pluginGraveyard;
    std::atomic<juce::int64> pluginGraveyardClearAfterBlock{0};

    TrackArray* controlTrackArray = new TrackArray(); // control-thread copy
    std::atomic<TrackArray*> audioTrackArray{nullptr}; // audio-thread snapshot
    std::vector<TrackArray*> retiredTrackArrays;
    juce::int64 trackArrayRetireAfterBlock = 0;

    // Plugin instance -> latency samples at the last graph build (message
    // thread only). checkPluginLatencyChanges compares against this to catch
    // latencies reported/changed after the build, and triggers a rebuild so
    // the graph's delay compensation catches up.
    std::unordered_map<const juce::AudioProcessor*, int> pluginLatenciesAtLastBuild;

    AutomationSystem automation;

    juce::AudioDeviceManager* deviceManager = nullptr;
    juce::AudioIODevice* audioDevice = nullptr;

    int nextTrackId = 0;

    std::atomic<float> masterPeakL{0.0f};
    std::atomic<float> masterPeakR{0.0f};
    LevelDetector masterLevelDetectorL, masterLevelDetectorR;
    std::atomic<bool> playing{false};
    std::atomic<bool> rendering{false};
    std::atomic<juce::int64> position{0};

    // Real-time export state (renderToFileRealTime): the capture is created
    // on the export thread, published to the callback before playback starts
    // and retired through the block-count graveyard at the end. The callback
    // reads end/mute/cancel per block; the export thread writes them.
    std::unique_ptr<RealTimeExportCapture> realTimeExportCapture;  // export thread owner
    std::unique_ptr<RealTimeExportCapture> retiredRealTimeCapture; // graveyard slot
    std::atomic<RealTimeExportCapture*> audioRealTimeCapture{nullptr}; // audio thread view
    std::atomic<juce::int64> realTimeCaptureRetireAfterBlock{0};
    std::atomic<juce::int64> realTimeExportEnd{0};   // stop bound (position-based)
    std::atomic<bool> realTimeExportMute{false};     // keep the device silent
    std::atomic<bool> realTimeExportCancel{false};   // export thread -> stop transport
    std::atomic<double> bpm{120.0};

    // "Any track soloed" flag, computed by the audio thread once per block and
    // published to every Track via Track::setSoloReference (solo-only mixes).
    std::atomic<bool> anySoloActive{false};

    // Loop region + wrap
    std::atomic<bool> loopEnabled{false};
    std::atomic<juce::int64> loopStart{0};
    std::atomic<juce::int64> loopEnd{0};

    // Project duration (samples): the transport stop bound (see
    // setProjectDuration). 0 = not set (no stop bound).
    std::atomic<juce::int64> projectDuration{0};

    // Time signature (numerator / denominator, e.g. 4/4)
    std::atomic<int> timeSigNum{4};
    std::atomic<int> timeSigDen{4};

    // Atomic: written on the message thread at device (re)start, read by the
    // audio thread per block (the timeline-tail conversion).
    std::atomic<double> sampleRate{44100.0};
    int blockSize = 512;

    // Pre-allocated on the message thread; only viewed from the audio thread.
    juce::AudioBuffer<float> tempBuffer;

    std::atomic<AudioMonitor*> audioMonitor{nullptr};

    // Lock-free command queue (spec S6) + a one-slot retry for contended spins
    AudioCommandQueue commandQueue;
    AudioCommand pendingCommand;
    bool hasPendingCommand = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Engine)
};

// Human-readable display name for an automation parameter id (used by the UI's
// automation param picker and the automation.getParams RPC method):
//   "volume" | "pan" | "mute"            -> Volume / Pan / Mute
//   "plugin:<i>:<p>"                     -> "<plugin name> - <param name>"
//   "send:<i>:volume" | "send:<i>:mute"  -> "Send <n> (<target>) Volume/Mute"
// Resolves plugin / send names live (reads the track on each call), so the
// names stay correct after plugin-chain or rename changes.
juce::String automationParamDisplayName(Engine& engine, Track& track, const juce::String& paramId);

// Current value of an automation parameter in curve space (0..1), read live
// from the track's fader (volume/pan/mute), plugin parameters and send levels
// (the send/plugin conversions match Engine::updateAutomation's mappings).
// Used by the arrangement view as the initial value of a fresh curve: the
// dashed baseline and the first double-click point sit at the parameter's
// current setting instead of a default 0.5. Falls back to 0.5 when the target
// is unavailable (plugin still loading, send out of range).
float automationParamCurrentValue(Track& track, const juce::String& paramId);
