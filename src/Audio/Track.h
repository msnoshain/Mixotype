#pragma once
#include <JuceHeader.h>
#include "../Utils/TrackColor.h"
#include "../Utils/ClipPeaks.h"
#include <functional>
#include <memory>
#include <vector>

// An audio clip placed on a track. Samples are loaded on the control thread
// (or, for dropped files, on the background import thread) and then only
// read (immutably) by the audio thread.
struct Clip
{
    juce::String filePath;
    juce::int64 startTime = 0;      // position on the timeline, in samples
    juce::int64 length = 0;         // in samples
    // First source sample the clip's content window starts at. Clips play
    // source [sourceOffset, sourceOffset + length) from their timeline
    // start (past the source end is silence). Zero for whole-file clips;
    // split halves and left-trimmed clips advance it so their audio stays
    // glued to the timeline.
    juce::int64 sourceOffset = 0;
    float level = 1.0f;
    int fadeInSamples = 0;          // linear fade-in at the clip head
    int fadeOutSamples = 0;         // linear fade-out at the clip tail
    bool muted = false;             // clip-level mute (independent of the track mute)
    bool reversed = false;          // plays the source backwards
    // Fade curve shape applied to BOTH fades: 0 = linear, 1 = logarithmic
    // (fast start), 2 = exponential (slow start), 3 = cosine (equal-power).
    int fadeCurve = 0;
    // Clip gain envelope: points relative to the clip start (samples),
    // gain 0..2, sorted by time. Rendered as a piecewise-linear gain ramp
    // on top of clip.level. Empty = no envelope (flat clip.level).
    struct EnvelopePoint
    {
        juce::int64 time = 0; // relative to clip.startTime, samples
        float gain = 1.0f;
    };
    std::vector<EnvelopePoint> gainEnvelope;
    // Gain adjustment switch: the envelope is INERT (flat clip.level, no
    // drawn polyline, original waveform) while disabled. Disabling keeps
    // the points — the curve is hidden, not destroyed; re-enabling restores
    // it. Enabling a clip without points seeds a flat unity curve.
    bool gainEnvelopeEnabled = false;
    std::shared_ptr<juce::AudioBuffer<float>> samples; // channel-major PCM
    // Precomputed waveform min/max pyramid for the arrangement view (Peak/
    // cache, loaded alongside the samples; UI-only, the audio thread never
    // reads it). Nullptr = draw from the raw samples.
    std::shared_ptr<ClipPeaks> peaks;
    // Skeleton state: the clip is visible (drawn without a waveform) while
    // its audio loads in the background. Transient - never persisted.
    bool loading = false;
    // Drag-drop skeleton: the source file was just dropped into the app, so
    // the loader copies it into the project's Audio/ folder (import policy).
    // Project-open / undo-redo skeletons leave this false: their filePath is
    // an existing reference (an Audio/ copy or an external file) and must not
    // be copied again on every load - that multiplied files in Audio/ and
    // regenerated Cache//Peak/ entries on every open. Transient, never
    // persisted.
    bool copyOnImport = false;
    // Drag-drop skeleton: the ORIGINAL dropped file. filePath already holds
    // the reserved Audio/ destination (reserveImportPath) so a save during
    // the load writes the final relative path; this field lets the loader
    // know where the copy comes from. Empty when there is nothing to copy
    // (external reference / source already inside the project). Transient,
    // never persisted.
    juce::String importSourceFile;
    // The clip's length came from the project file (authoritative - clips
    // may be trimmed or extend past the source end); the background load
    // keeps it instead of replacing it with the buffer's length. Transient,
    // never persisted. Drag-drop skeletons (header estimates) get the exact
    // buffer length instead.
    bool lengthFromProject = false;
};

// The clip gain envelope's value at a clip-relative position: linear
// interpolation between points, flat outside the first/last point. Shared
// by the audio-thread renderer (Track::renderClips), the split boundary
// point and the arrangement view's waveform amplitude scaling. Pure read,
// no allocation.
inline float clipEnvelopeGainAt(const std::vector<Clip::EnvelopePoint>& env, juce::int64 t)
{
    if (env.empty())
        return 1.0f;
    if (t <= env.front().time)
        return env.front().gain;
    if (t >= env.back().time)
        return env.back().gain;
    for (size_t i = 0; i + 1 < env.size(); ++i)
    {
        if (t >= env[i].time && t < env[i + 1].time)
        {
            const juce::int64 span = env[i + 1].time - env[i].time;
            const float f = span > 0 ? (float) (t - env[i].time) / (float) span : 0.0f;
            return env[i].gain + (env[i + 1].gain - env[i].gain) * f;
        }
    }
    return env.back().gain;
}

// An immutable snapshot of a track's clip list. Instances are built on the
// control thread, published via an atomic pointer swap, and destroyed on the
// control thread after the audio thread has moved on (deferred retirement).
class ClipList
{
public:
    std::vector<Clip> clips;
};

// A single mixing track: audio parameters, colour, clips and a plugin chain.
//
// Thread model:
//   - Audio parameters are atomics (any thread).
//   - Clips are published via atomic pointer swap (see ClipList). The control
//     side (UI + RPC threads) accesses them under controlLock.
//   - The plugin chain is owned by the CONTROL threads, guarded by
//     controlLock (and the engine lock for structural changes). The audio
//     thread never touches the vector: plugin instances are wrapped into
//     graph nodes by the Engine. Removed instances and their bypass flags are
//     destroyed lazily (graveyard) after the audio thread has switched to the
//     rebuilt graph.
class Track
{
public:
    enum class Type { Audio, MIDI, Group, FX };

    // Project-file / RPC wire names ("audio" / "midi" / "group" / "fx"); the
    // single source of truth for the type <-> string mapping used by the RPC
    // layer and the project serialiser. Unknown strings map to Audio.
    static juce::String typeToString(Type type);
    static Type typeFromString(const juce::String& name);

    // Working mode: how the track's signal is treated in the mix. A stereo
    // track keeps its clips' channel pair (a mono clip is duplicated to both
    // channels); a mono track downmixes its clips' stereo pairs (L+R)/2 before
    // the effects chain and sends (the source audio is never modified). The
    // mode is a per-track property (atomic - the audio thread reads it every
    // block): menu-created tracks default to stereo, drag-drop tracks follow
    // the dropped file's channel count, and the track header button toggles
    // it. Group / FX / MIDI tracks are always stereo - they are buses fed by
    // other tracks' stereo output (setWorkingMode enforces it).
    enum class WorkingMode { Mono, Stereo };

    // Project-file / RPC wire names ("mono" / "stereo"); the single source of
    // truth for the mode <-> string mapping. Unknown strings map to Stereo
    // (backward compatibility: files saved before the mode existed are
    // stereo).
    static juce::String modeToString(WorkingMode mode);
    static WorkingMode modeFromString(const juce::String& name);

    explicit Track(int trackId, Type type = Type::Audio);
    ~Track();

    int getId() const { return id; }
    Type getType() const { return type; }

    // ---- Working mode (safe from any thread, like the audio params) ----
    void setWorkingMode(WorkingMode mode);
    WorkingMode getWorkingMode() const { return workingMode.load(std::memory_order_relaxed); }

    // Audio parameters (safe to call from any thread)
    void setVolume(float newVolume);
    float getVolume() const { return volume.load(); }

    void setPan(float newPan);
    float getPan() const { return pan.load(); }

    void setMute(bool shouldMute);
    bool isMuted() const { return muted.load(); }

    void setSolo(bool shouldSolo);
    bool isSoloed() const { return soloed.load(); }
    // FX tracks are never soloed: their signal comes entirely from other
    // tracks' sends, and soloing one would mute its sources (silencing the
    // FX track itself). Returns whether the change was applied.
    bool canBeSoloed() const { return type != Type::FX; }

    // Effective solo: the track's own manual solo, or solo propagated along
    // the routing graph. The engine computes it once per block (audio thread,
    // no locks) and publishes it here: a soloed track keeps every group/FX
    // track it routes into (and their outputs, transitively) effective-soloed,
    // keeps the FX tracks it sends into effective-soloed too (group send
    // destinations do not join the solo mix), and a manually soloed group
    // keeps its whole sub-tree effective-soloed. The audio path uses it to
    // decide audibility; the UI reads it to show the solo state. Set only by
    // the engine's per-block publish.
    bool isEffectivelySoloed() const { return effectiveSolo.load(std::memory_order_relaxed); }
    void setEffectiveSolo(bool value) { effectiveSolo.store(value, std::memory_order_relaxed); }

    // Output routing: where this track's audio goes after its plugin chain
    // and fader. -2 = no destination (<None>), -1 = master bus, any other
    // value must be a group or FX track's id (validated by the engine). Read
    // by the engine when rebuilding the graph.
    void setOutputTarget(int trackId);
    int getOutputTarget() const { return outputTargetId.load(); }

    // ---- Sends (control threads) ----
    // A send copies the track's signal (post plugin chain, pre fader) into
    // another destination: -1 = master, or a group/FX track's id. The engine
    // validates destinations and rejects cycles. Each send carries its own
    // volume, pan and mute, all as heap-allocated atomics so the graph's
    // SendBaseNode can reference them (graveyard pattern, like PluginEntry).
    struct SendEntry
    {
        SendEntry() = default;
        SendEntry(const SendEntry&) = delete;
        SendEntry& operator= (const SendEntry&) = delete;
        SendEntry(SendEntry&& other) noexcept
            : targetId(other.targetId),
              volume(std::move(other.volume)),
              pan(std::move(other.pan)),
              muted(std::move(other.muted))
        {}
        SendEntry& operator= (SendEntry&& other) noexcept
        {
            targetId = other.targetId;
            volume = std::move(other.volume);
            pan = std::move(other.pan);
            muted = std::move(other.muted);
            return *this;
        }

        int targetId = -1;
        std::unique_ptr<std::atomic<float>> volume;  // 0..2, heap so nodes can hold it
        std::unique_ptr<std::atomic<float>> pan;     // -1..1 (left..right), same as Track::pan
        std::unique_ptr<std::atomic<bool>> muted;
    };

    int addSend(int targetId);
    bool removeSend(int index, juce::int64 currentBlockCount);
    bool removeSendsTo(int targetId, juce::int64 currentBlockCount);
    bool setSendTarget(int index, int targetId);
    // Per-send level / pan / mute (control threads; the graph's SendBaseNode
    // and the automation snapshot read the same heap atomics). Returns false
    // when the index is out of range.
    bool setSendVolume(int index, float volume);
    float getSendVolume(int index) const;
    bool setSendPan(int index, float pan);
    float getSendPan(int index) const;
    bool setSendMute(int index, bool muted);
    bool isSendMuted(int index) const;
    std::vector<int> getSendTargets() const;
    // Read-only view of the send entries (control threads, controlLock held).
    // The pointers reference the owning entries' heap atomics; they stay valid
    // until the entry is removed (then the atomics are retired via the send
    // graveyard). Used by the engine's graph and automation-snapshot paths.
    struct SendEntryView
    {
        int targetId = -1;
        const std::atomic<float>* volume = nullptr;
        const std::atomic<float>* pan = nullptr;
        const std::atomic<bool>* muted = nullptr;
    };
    std::vector<SendEntryView> getSendEntryViews() const;
    int getNumSends() const;

    // The engine computes "any track soloed" once per block and publishes it
    // here; the audio path uses it to silence non-soloed tracks. Set once at
    // construction (before the graph starts). nullptr disables solo logic.
    void setSoloReference(const std::atomic<bool>* engineAnySolo) { soloFlagRef = engineAnySolo; }

    // Per-block output levels, written by the audio thread (the track's fader
    // node, see TrackBaseNode) as windowed per-channel RMS, read by the UI
    // meter. getOutputPeak() is the max across channels (the level a mono
    // meter bar shows / what the RPC reports); getOutputPeakL/R feed the
    // split stereo meter bars.
    float getOutputPeakL() const { return outputPeakL.load(std::memory_order_relaxed); }
    float getOutputPeakR() const { return outputPeakR.load(std::memory_order_relaxed); }
    float getOutputPeak() const
    {
        return juce::jmax(outputPeakL.load(std::memory_order_relaxed),
                          outputPeakR.load(std::memory_order_relaxed));
    }
    void reportOutputPeaks(float left, float right)
    {
        outputPeakL.store(left, std::memory_order_relaxed);
        outputPeakR.store(right, std::memory_order_relaxed);
    }

    // Name and colour (control threads, guarded by controlLock)
    void setName(const juce::String& newName);
    juce::String getName() const;
    void setColor(juce::Colour baseColor);
    TrackColorSet getColors() const;

    // ---- Automation UI state (control threads, guarded by controlLock) ----
    // The list of automation parameters the user has enabled for this track
    // (see Engine::updateAutomation for the paramId scheme) and the one
    // currently displayed in the arrangement view (empty = <None>).
    void addEnabledAutomationParam(const juce::String& paramId);
    void removeEnabledAutomationParam(const juce::String& paramId);
    std::vector<juce::String> getEnabledAutomationParams() const;
    void setSelectedAutomationParam(const juce::String& paramId);
    juce::String getSelectedAutomationParam() const;

    // Chain-cleanup bookkeeping: keeps the enabled/selected param lists in
    // step with the plugin chain / send list after structural edits (the
    // curve data itself is cleaned on the audio thread via the command
    // queue). `prefix` is "plugin" or "send"; `removedIndex` drops every
    // "prefix:<removedIndex>:" id and renumbers higher ones down by one.
    void pruneAutomationParams(const juce::String& prefix, int removedIndex);
    // Swaps the "prefix:<a>:" / "prefix:<b>:" segments (plugin move).
    void swapAutomationParamIndexes(const juce::String& prefix, int a, int b);

    // ---- Clips (control threads) ----
    bool addClip(const Clip& clip, juce::int64 currentBlockCount);
    bool removeClip(int index, juce::int64 currentBlockCount);
    // Move/trim: replaces the clip's start and length atomically.
    bool updateClip(int index, juce::int64 newStart, juce::int64 newLength,
                    juce::int64 currentBlockCount);
    bool setClipLevel(int index, float level, juce::int64 currentBlockCount);
    bool setClipFades(int index, int fadeInSamples, int fadeOutSamples,
                      juce::int64 currentBlockCount);
    bool setClipMuted(int index, bool muted, juce::int64 currentBlockCount);
    bool setClipReversed(int index, bool reversed, juce::int64 currentBlockCount);
    // Sets the fade curve shape (0-3, see Clip::fadeCurve); clamps invalid
    // values to linear.
    bool setClipFadeCurve(int index, int curve, juce::int64 currentBlockCount);
    // Scales the clip so its peak reaches targetDb (e.g. -1). The source
    // buffer may be shared with other clips (duplicate/split/paste), so it
    // is COPIED and scaled — the original is never modified; the peak cache
    // is rebuilt from the scaled buffer. Fails on skeleton clips (no audio).
    bool normalizeClip(int index, float targetDb, juce::int64 currentBlockCount);
    // Creates a crossfade between two overlapping clips on this track: the
    // earlier clip fades out across the overlap, the later fades in (both
    // clamped to half their length). False when the clips do not overlap or
    // the indices are invalid.
    bool createCrossfade(int indexA, int indexB, juce::int64 currentBlockCount);
    // Gain envelope editing (points are keyed by their clip-relative time;
    // setClipEnvelopePoint upserts, removeClipEnvelopePoint deletes by time).
    bool setClipEnvelopePoint(int index, juce::int64 time, float gain,
                              juce::int64 currentBlockCount);
    bool removeClipEnvelopePoint(int index, juce::int64 time, juce::int64 currentBlockCount);
    bool clearClipEnvelope(int index, juce::int64 currentBlockCount);
    // Gain adjustment switch (Clip::gainEnvelopeEnabled): enabling seeds a
    // flat unity envelope when the clip has no points yet; disabling keeps
    // the points but makes the envelope inert.
    bool setClipEnvelopeEnabled(int index, bool enabled, juce::int64 currentBlockCount);
    // Offline content processing: time-stretches the clip (pitch-preserving,
    // factor 0.25-4; the clip length follows the stretched audio) or pitch-
    // shifts it (semitones -12..+12, length unchanged). The source buffer
    // may be shared, so the result is baked into a NEW buffer and the peak
    // cache is rebuilt; the original audio is never modified. Fails on
    // skeleton clips and out-of-range factors.
    bool stretchClip(int index, double factor, juce::int64 currentBlockCount);
    bool pitchShiftClip(int index, double semitones, juce::int64 currentBlockCount);
    // Splits the clip at splitTime (a timeline sample position strictly
    // inside the clip). Both halves share the source's samples/peaks
    // (shared_ptr - no audio copy) and keep its level/mute/reverse; the
    // fades are clamped to each half. One snapshot swap for the whole split.
    // Returns the new (second-half) clip's index, or -1 when invalid.
    int splitClip(int index, juce::int64 splitTime, juce::int64 currentBlockCount);
    // Fills in the audio of a skeleton clip (loading == true) after its
    // background import finished; no-ops when the clip at `index` is not
    // awaiting its load (e.g. an undo/redo replaced it).
    bool setClipData(int index, std::shared_ptr<juce::AudioBuffer<float>> samples,
                     std::shared_ptr<ClipPeaks> peaks, const juce::String& filePath,
                     juce::int64 length, juce::int64 currentBlockCount);
    std::vector<Clip> getClips() const;
    // Read-only iteration over the current clip list without copying it.
    // The callback runs with the control lock held: it must not call engine
    // or track mutators. Use for hot UI paths (paint, hit-testing, drags).
    void forEachClip(const std::function<void(int index, const Clip& clip)>& fn) const;
    int getClipCount() const;
    // The immutable clip snapshot for the audio thread (nullptr until the
    // first swap). Audio thread safe: no lock, the list is never mutated
    // after publication (retired copies go to the graveyard).
    const ClipList* getAudioClips() const { return audioClips.load(std::memory_order_acquire); }

    // ---- Plugin chain (control threads) ----
    struct PluginEntry
    {
        PluginEntry() = default;
        PluginEntry(const PluginEntry&) = delete;
        PluginEntry& operator= (const PluginEntry&) = delete;
        PluginEntry(PluginEntry&& other) noexcept
            : pluginId(std::move(other.pluginId)),
              instance(std::move(other.instance)),
              bypassed(std::move(other.bypassed)),
              loading(other.loading),
              savedParams(std::move(other.savedParams)),
              savedState(std::move(other.savedState))
        {}
        PluginEntry& operator= (PluginEntry&& other) noexcept
        {
            pluginId = std::move(other.pluginId);
            instance = std::move(other.instance);
            bypassed = std::move(other.bypassed);
            loading = other.loading;
            savedParams = std::move(other.savedParams);
            savedState = std::move(other.savedState);
            return *this;
        }

        juce::String pluginId;      // scanner identifier, used to re-create / serialise
        std::unique_ptr<juce::AudioProcessor> instance;
        // Heap-allocated so it outlives the entry: graph nodes reference it
        // until the old render sequence is retired.
        std::unique_ptr<std::atomic<bool>> bypassed;
        // ---- deferred instantiation (project open, transient) ----
        // Skeleton state: the entry carries the saved plugin parameters and
        // state (so undo snapshots and saves stay complete) but no instance
        // yet; the message thread instantiates it in the background and calls
        // fillPluginSkeleton once ready. Never persisted as a flag - the
        // serialiser writes the entry (id/bypass/params/state) either way.
        bool loading = false;
        std::vector<std::pair<int, float>> savedParams; // (paramIndex, value)
        juce::MemoryBlock savedState;                   // Base64-decoded plugin state
    };

    int addPlugin(std::unique_ptr<juce::AudioProcessor> plugin, const juce::String& pluginId);
    void removePlugin(int index, juce::int64 currentBlockCount);
    // Move a plugin up (-1) or down (+1) in the chain.
    bool movePlugin(int index, int delta);
    void setPluginBypassFlag(int index, bool bypass);
    bool isPluginBypassed(int index) const;
    int getNumPlugins() const;
    juce::AudioProcessor* getPlugin(int index);
    juce::String getPluginId(int index) const;
    // Undo/redo restore pooling: a live instance moved out of its entry so
    // the restored skeleton can be re-filled with it instead of re-creating
    // the plugin (VST3 creation is slow and popped the "Loading Plugins"
    // dialog on every undo). The entry is left without an instance; its
    // bypass flag stays behind and dies with the track (graveyard
    // discipline - the old graph nodes still reference it).
    struct PooledPluginInstance
    {
        int trackId = -1;
        bool postFader = false;
        juce::String pluginId;
        std::unique_ptr<juce::AudioProcessor> instance;
    };
    // Moves the live instance of every filled plugin entry out of both chains
    // (pre first) into `out`. Control threads, controlLock held; requires a
    // stopped transport (nothing may read the instances mid-block).
    void takeLivePluginInstances(std::vector<PooledPluginInstance>& out);

    // Deferred instantiation (project open): places a skeleton entry (no
    // instance, saved params/state attached) so project open never blocks on
    // VST3 creation; fillPluginSkeleton swaps the instance in once the
    // message thread has created it (see Engine::addPluginSkeletonToTrack).
    int addPluginSkeleton(const juce::String& pluginId,
                          const std::vector<std::pair<int, float>>& savedParams,
                          const juce::MemoryBlock& savedState);
    // Fills the first unfilled skeleton entry for pluginId (loading == true,
    // no instance yet) with its instance and restores the saved params/state.
    // The loading flag stays set until the graph rebuild has published the
    // instance (the engine clears it via setPluginReady), so loading only
    // reports "ready" once the plugin is actually in the graph. Entries are
    // located by pluginId, NOT by index - the chain can be reordered
    // (movePlugin) while a plugin is still loading. No-ops (and destroys the
    // plugin) when no such skeleton exists.
    bool fillPluginSkeleton(const juce::String& pluginId,
                            std::unique_ptr<juce::AudioProcessor> plugin);
    // Clears the loading flag (and the saved params/state) of the first
    // filled-but-not-ready entry for pluginId, after the rebuilt graph
    // published it; called by the engine's fill path.
    void setPluginReady(const juce::String& pluginId);
    // Removes the first unfilled skeleton for pluginId (deferred instantiation
    // failed); graveyard-retires the bypass flag like removePlugin.
    bool removePluginSkeleton(const juce::String& pluginId, juce::int64 currentBlockCount);
    // Number of not-yet-instantiated skeleton entries across both chains.
    int getPendingPluginCount() const;
    bool isPluginLoading(int index) const;

    // Must be called while holding the engine lock (the Engine's rebuildGraph
    // path) - the vector is not locked here.
    const std::vector<PluginEntry>& getPluginEntries() const { return plugins; }

    // ---- Post-fader plugin chain (control threads) ----
    // A second chain processed AFTER the fader (TrackBaseNode) in the graph
    // topology: TrackProcessor -> pre-fader plugins -> sends tap ->
    // TrackBaseNode -> post-fader plugins -> output target. Same lifecycle
    // rules as the pre-fader chain (instances owned here, destroyed lazily
    // via the graveyard after the audio thread switches graphs).
    int addPostFaderPlugin(std::unique_ptr<juce::AudioProcessor> plugin, const juce::String& pluginId);
    void removePostFaderPlugin(int index, juce::int64 currentBlockCount);
    // Move a post-fader plugin up (-1) or down (+1) in the chain.
    bool movePostFaderPlugin(int index, int delta);
    void setPostFaderPluginBypassFlag(int index, bool bypass);
    bool isPostFaderPluginBypassed(int index) const;
    int getNumPostFaderPlugins() const;
    juce::AudioProcessor* getPostFaderPlugin(int index);
    juce::String getPostFaderPluginId(int index) const;
    // Deferred instantiation, post-fader chain (same contract as
    // addPluginSkeleton / fillPluginSkeleton above).
    int addPostFaderPluginSkeleton(const juce::String& pluginId,
                                   const std::vector<std::pair<int, float>>& savedParams,
                                   const juce::MemoryBlock& savedState);
    bool fillPostFaderPluginSkeleton(const juce::String& pluginId,
                                     std::unique_ptr<juce::AudioProcessor> plugin);
    // Same deferred-ready contract as setPluginReady (post-fader chain).
    void setPostFaderPluginReady(const juce::String& pluginId);
    bool removePostFaderPluginSkeleton(const juce::String& pluginId, juce::int64 currentBlockCount);
    bool isPostFaderPluginLoading(int index) const;
    const std::vector<PluginEntry>& getPostFaderPluginEntries() const { return postFaderPlugins; }

    // ---- Audio processing ----
    void prepareToPlay(double sampleRate, int samplesPerBlock);
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages);
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages,
                      juce::int64 transportPosition, bool transportRunning);

    // Control thread: destroy retired clip lists / plugin instances once the
    // audio thread has rendered enough blocks since their removal.
    void flushRetired(juce::int64 currentBlockCount);

private:
    // Shared skeleton of the clip-mutation ops: lock, bounds check, copy the
    // control list, mutate one clip via `mutate` (false aborts the change),
    // publish the new snapshot. Returns false when the index is out of range
    // or the mutation was rejected.
    bool applyToClip(int index, const std::function<bool(Clip&)>& mutate,
                     juce::int64 currentBlockCount);
    void swapClipList(ClipList* newList, juce::int64 currentBlockCount);
    // Bounds check shared by the clip / plugin index accessors.
    static bool isValidIndex(int index, size_t size)
    {
        return index >= 0 && static_cast<size_t>(index) < size;
    }
    void renderClips(juce::AudioBuffer<float>& buffer, juce::int64 transportPosition);

    int id;
    Type type;
    juce::String name;
    TrackColorSet colors;

    // Guards the control-side mutable state (name, colours, clips, plugins).
    // Never taken by the audio thread.
    mutable juce::CriticalSection controlLock;

    std::atomic<float> volume{1.0f};
    std::atomic<float> pan{0.0f};
    std::atomic<bool> muted{false};
    std::atomic<bool> soloed{false};      // manual solo flag, set by UI/RPC/undo
    std::atomic<bool> effectiveSolo{false}; // solo + routing propagation, engine-published per block
    std::atomic<float> outputPeakL{0.0f};
    std::atomic<float> outputPeakR{0.0f};
    std::atomic<int> outputTargetId{-1}; // -2 = none, -1 = master bus, else a group track id
    std::atomic<WorkingMode> workingMode{WorkingMode::Stereo};
    const std::atomic<bool>* soloFlagRef = nullptr;

    // Clips
    ClipList* controlClips = new ClipList();          // control-thread authoritative copy
    std::atomic<ClipList*> audioClips{nullptr};       // immutable snapshot for the audio thread
    std::vector<ClipList*> retiredClipLists;
    juce::int64 clipRetireAfterBlock = 0;

    // Plugin chains (control threads only). Two chains: pre-fader (`plugins`)
    // processed before TrackBaseNode, post-fader (`postFaderPlugins`) after
    // it. Removed instances / bypass flags are destroyed lazily (graveyard)
    // - the graph's PluginProcessorNodes in the old render sequence still
    // reference them until the audio thread has switched to the rebuilt graph.
    std::vector<PluginEntry> plugins;
    std::vector<std::unique_ptr<juce::AudioProcessor>> pluginGraveyard;
    std::vector<std::unique_ptr<std::atomic<bool>>> bypassGraveyard;
    juce::int64 pluginGraveyardClearAfterBlock = 0;

    std::vector<PluginEntry> postFaderPlugins;
    std::vector<std::unique_ptr<juce::AudioProcessor>> postFaderPluginGraveyard;
    std::vector<std::unique_ptr<std::atomic<bool>>> postFaderBypassGraveyard;
    juce::int64 postFaderPluginGraveyardClearAfterBlock = 0;

    // Sends (control threads only; -1 = master, else group id). The fader
    // (volume/pan) lives in TrackBaseNode, not here, so sends can tap the
    // signal post-plugins/pre-fader in the graph topology. Removed entries'
    // atomics are destroyed lazily (graveyard) - the graph's SendBaseNode
    // still references them until the old render sequence is retired.
    std::vector<SendEntry> sends;

    // Automation UI state (control threads, controlLock held)
    std::vector<juce::String> enabledAutomationParams;
    juce::String selectedAutomationParam; // empty = <None>
    std::vector<std::unique_ptr<std::atomic<float>>> sendVolumeGraveyard;
    std::vector<std::unique_ptr<std::atomic<float>>> sendPanGraveyard;
    std::vector<std::unique_ptr<std::atomic<bool>>> sendMuteGraveyard;
    juce::int64 sendGraveyardClearAfterBlock = 0;

    double sampleRate = 44100.0;
    int blockSize = 512;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Track)
};
