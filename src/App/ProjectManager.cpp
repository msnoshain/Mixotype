#include "ProjectManager.h"
#include "../Utils/AudioFileUtils.h"
#include "../Utils/AppLogger.h"

namespace
{
    // New projects start at this duration (the timeline's maximum range);
    // the Preferences > Projects page edits the current project's duration
    // afterwards (per-project, persisted in the .mxp).
    constexpr double defaultNewProjectDurationSeconds = 300.0; // 5 minutes

    const juce::Identifier projectTag("MixotypeProject");
    const juce::Identifier transportTag("Transport");
    const juce::Identifier trackTag("Track");
    const juce::Identifier clipTag("Clip");
    const juce::Identifier envelopePointTag("EnvelopePoint");
    const juce::Identifier pluginTag("Plugin");
    const juce::Identifier parameterTag("Parameter");
    const juce::Identifier stateTag("State");
    const juce::Identifier automationTag("Automation");
    const juce::Identifier pointTag("Point");
    const juce::Identifier sendTag("Send");

    // The device currently runs at `rate`?
    bool isDeviceRunningAt(juce::AudioDeviceManager& dm, double rate)
    {
        auto* device = dm.getCurrentAudioDevice();
        if (device == nullptr)
            return true; // no device: nothing to verify/switch
        const double actual = device->getCurrentSampleRate();
        return actual <= 0.0 || juce::approximatelyEqual(actual, rate);
    }
}

ProjectManager::ProjectManager(Engine& e, PluginFactory& pf, juce::AudioDeviceManager& dm)
    : engine(e), pluginFactory(pf), deviceManager(dm)
{
    for (int i = 0; i < numImportWorkers; ++i)
    {
        importLoaders.emplace_back(std::make_unique<ImportLoader>(*this));
        importLoaders.back()->startThread();
    }
}

ProjectManager::~ProjectManager()
{
    // Let the loaders finish the file they are working on (or time out), then
    // die: pending entries just no-op on the message thread afterwards.
    for (auto& loader : importLoaders)
        loader->stopThread(5000);
}

void ProjectManager::attachUndoGesture(juce::Slider& slider, ProjectManager& pm,
                                       std::unique_ptr<UndoScope>& scope)
{
    slider.onDragStart = [&pm, &scope] { scope = std::make_unique<UndoScope>(pm); };
    slider.onDragEnd = [&scope] { scope.reset(); };
}

juce::Result ProjectManager::switchDeviceToSampleRate(double targetRate)
{
    if (targetRate <= 0.0 || isDeviceRunningAt(deviceManager, targetRate))
        return juce::Result::ok();

    auto setup = deviceManager.getAudioDeviceSetup();
    if (setup.outputDeviceName.isEmpty() && setup.inputDeviceName.isEmpty())
        return juce::Result::ok(); // no device configured: nothing to switch

    setup.sampleRate = targetRate;
    // Re-open the same device at the requested rate. treatAsChosenDevice=false
    // keeps the user's chosen settings in Audio Settings untouched - the
    // switch is a project-driven, temporary configuration.
    const auto error = deviceManager.setAudioDeviceSetup(setup, false);

    if (error.isNotEmpty() || !isDeviceRunningAt(deviceManager, targetRate))
    {
        const double actual = deviceManager.getCurrentAudioDevice() != nullptr
            ? deviceManager.getCurrentAudioDevice()->getCurrentSampleRate() : 0.0;
        return juce::Result::fail("Cannot set the audio device to "
            + juce::String((int) juce::roundToInt(targetRate)) + " Hz"
            + (actual > 0 ? " (device is running at " + juce::String((int) juce::roundToInt(actual)) + " Hz)" : "")
            + ". Change it in Audio Settings.");
    }
    MIXO_LOG("project: audio device switched to " << (int) juce::roundToInt(targetRate) << " Hz");
    return juce::Result::ok();
}

void ProjectManager::setProjectDuration(juce::int64 samples)
{
    projectDuration = juce::jmax<juce::int64>(0, samples);
    engine.setProjectDuration(projectDuration);
    dirty = true;
}

void ProjectManager::setBitDepth(int bits)
{
    bitDepth = (bits == 16 || bits == 24 || bits == 32) ? bits : 32;
    dirty = true;
}

juce::Result ProjectManager::setProjectSampleRate(double rate)
{
    if (rate <= 0.0)
        return juce::Result::fail("Invalid sample rate");
    const auto deviceResult = switchDeviceToSampleRate(rate);
    if (deviceResult.failed())
        return deviceResult;
    projectSampleRate = rate;
    dirty = true;
    return juce::Result::ok();
}

juce::Result ProjectManager::newProject(double sampleRate, int bitDepth)
{
    if (engine.isPlaying())
        return juce::Result::fail("Stop transport first");

    if (sampleRate > 0.0)
    {
        const auto deviceResult = switchDeviceToSampleRate(sampleRate);
        if (deviceResult.failed())
            return deviceResult; // refuse to create a project at a rate we cannot play
    }

    engine.clearAllTracks();
    engine.getAutomation().clearAll();
    engine.setBPM(120.0);
    engine.setTimeSignature(4, 4);
    engine.setLoopEnabled(false);
    engine.setLoopRegion(0, 1);
    engine.setMasterVolume(1.0f);
    engine.setPosition(0);
    projectSampleRate = sampleRate > 0.0 ? sampleRate : engine.getEffectiveSampleRate();
    bitDepth = (bitDepth == 16 || bitDepth == 24) ? bitDepth : 32;
    projectDuration = (juce::int64) (defaultNewProjectDurationSeconds
                                     * engine.getEffectiveSampleRate());
    // The engine stops the transport at the end of the timeline (duration +
    // tail); keep its copy in step with the project state.
    engine.setProjectDuration(projectDuration);
    {
        const juce::ScopedLock lock(currentFileLock);
        currentFile = juce::File();
    }
    undoStack.clear();
    redoStack.clear();
    pending.active = false;
    {
        const juce::ScopedLock lock(pendingPluginsLock);
        pendingPlugins.clear(); // any deferred plugin skeletons from a previous load
    }
    dirty = false;
    projectOpen = true;
    return juce::Result::ok();
}

void ProjectManager::closeProject()
{
    if (engine.isPlaying())
        engine.stop();

    // Reset the engine to its minimal state (the master bus survives
    // clearAllTracks, reset to its defaults) and drop every piece of project
    // metadata. The audio device is intentionally left untouched.
    engine.clearAllTracks();
    engine.getAutomation().clearAll();
    engine.setBPM(120.0);
    engine.setTimeSignature(4, 4);
    engine.setLoopEnabled(false);
    engine.setLoopRegion(0, 1);
    engine.setMasterVolume(1.0f);
    engine.setPosition(0);
    {
        const juce::ScopedLock lock(currentFileLock);
        currentFile = juce::File();
    }
    projectName = "Mixotype Project";
    projectSampleRate = 0.0;
    projectDuration = 0;
    engine.setProjectDuration(0); // no project: no transport stop bound
    bitDepth = 32;
    undoStack.clear();
    redoStack.clear();
    pending.active = false;
    {
        const juce::ScopedLock lock(pendingPluginsLock);
        pendingPlugins.clear(); // deferred plugin skeletons die with the project
    }
    dirty = false;
    projectOpen = false;
}

juce::Result ProjectManager::save(const juce::File& file)
{
    auto tree = buildProjectTree();
    // The view state (timeline zoom, lane heights) rides along in the .mxp
    // but is NOT part of undo snapshots: buildProjectTree stays engine-only
    // (see viewStateBuilder in the header).
    if (viewStateBuilder != nullptr)
        viewStateBuilder(tree);
    if (file.replaceWithText(tree.toXmlString()))
    {
        {
            const juce::ScopedLock lock(currentFileLock);
            currentFile = file;
        }
        dirty = false;
        return juce::Result::ok();
    }
    return juce::Result::fail("Cannot write project file: " + file.getFullPathName());
}

juce::Result ProjectManager::load(const juce::File& file)
{
    if (engine.isPlaying())
        return juce::Result::fail("Stop transport before loading a project");

    // Stage timings: load() runs synchronously on the message thread, so the
    // total is exactly the UI freeze the user sees after picking a project
    // (the welcome page cannot switch to the DAW panels until this returns).
    const auto loadStart = juce::Time::getMillisecondCounter();

    const auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr)
        return juce::Result::fail("Cannot parse project file: " + file.getFullPathName());
    const auto parseEnd = juce::Time::getMillisecondCounter();

    const auto tree = juce::ValueTree::fromXml(*xml);
    if (!tree.hasType(projectTag))
        return juce::Result::fail("Not a Mixotype project file");

    // Project metadata; old files (no attributes) keep the current device rate.
    projectSampleRate = tree.getProperty("sampleRate", 0.0);
    bitDepth = static_cast<int>(tree.getProperty("bitDepth", 32));
    copyAudioOnImport = static_cast<int>(tree.getProperty("copyAudioOnImport", 1)) != 0;

    // Try to enforce the project sample rate; failure is not fatal - clips
    // are loaded resampled to whatever rate the device actually runs at.
    if (projectSampleRate > 0.0)
    {
        const auto deviceResult = switchDeviceToSampleRate(projectSampleRate);
        if (deviceResult.failed())
            MIXO_LOG("project: " << deviceResult.getErrorMessage());
    }
    const auto deviceEnd = juce::Time::getMillisecondCounter();

    // Publish the file BEFORE applyProjectTree: the message thread's 30 Hz
    // scan runs concurrently while load() is executing on an RPC thread, and
    // it resolves stored clip paths against currentFile. With the write moved
    // after the tree apply, the scan saw the previous (empty) project and
    // every restored clip was enqueued against the exe directory - all loads
    // failed. Restored on failure so a failed load keeps the previous project.
    const juce::File previousFile = getCurrentFile();
    {
        const juce::ScopedLock lock(currentFileLock);
        currentFile = file;
    }

    const auto result = applyProjectTree(tree);
    const auto applyEnd = juce::Time::getMillisecondCounter();
    if (result.wasOk())
    {
        // Old files have no duration property: derive it from the restored
        // clip extents (the timeline range must cover the clips).
        if (projectDuration <= 0)
        {
            projectDuration = maxClipEnd();
            engine.setProjectDuration(projectDuration);
        }
        // Restore the playhead position saved in the Transport element. This
        // lives here (not in applyProjectTree) on purpose: undo/redo restore
        // through applyProjectTree and must not move the playhead.
        const auto transport = tree.getChildWithName(transportTag);
        if (transport.isValid())
            engine.setPosition(static_cast<juce::int64>(transport.getProperty("position", 0)));

        // Hand the view state (zoom scale + lane heights) to the UI; it
        // applies it on the message thread (deferred when this load ran on
        // an RPC thread).
        if (viewStateApplier != nullptr)
            viewStateApplier(tree, file);
        dirty = false;
        projectOpen = true;
        // Cast the deltas to int: juce::uint32 aliases juce_wchar, so String's
        // operator<< picks the character overload and prints the number as a
        // Unicode code point.
        MIXO_LOG("project: loaded " << file.getFullPathName() << " in "
                 << (int) (applyEnd - loadStart) << " ms (parse "
                 << (int) (parseEnd - loadStart) << ", device switch "
                 << (int) (deviceEnd - parseEnd) << ", apply "
                 << (int) (applyEnd - deviceEnd) << ")");
    }
    else
    {
        const juce::ScopedLock lock(currentFileLock);
        currentFile = previousFile;
    }
    return result;
}

//==============================================================================
// Undo / redo

juce::String ProjectManager::captureStateXml() const
{
    return buildProjectTree().toXmlString();
}

juce::Result ProjectManager::restoreStateXml(const juce::String& xml)
{
    if (engine.isPlaying())
        return juce::Result::fail("Stop transport before restoring");

    const auto tree = juce::ValueTree::fromXml(xml);
    if (!tree.hasType(projectTag))
        return juce::Result::fail("Not a Mixotype project snapshot");

    // Undo/redo fast restore: the snapshot usually differs from the current
    // state in a few parameters while the clip audio and the plugin
    // instances are still fully loaded in memory. Pool them so
    // applyProjectTree restores the snapshot in place instead of re-loading
    // every clip from disk and re-creating every plugin - the old path made
    // undo look exactly like reopening the project (skeleton clips flashed
    // in one by one and the "Loading Plugins" dialog popped).
    RestorePool pool;
    for (auto* track : engine.getAllTracks())
    {
        if (track->getType() == Track::Type::Group || track->getType() == Track::Type::FX)
            continue; // group/FX tracks never hold clips
        track->forEachClip([&](int, const Clip& clip)
        {
            if (clip.loading || clip.samples == nullptr)
                return; // still loading: the background loader handles it
            pool.clips.emplace(resolveProjectFile(clip.filePath).getFullPathName(),
                               RestorePool::PooledClip{clip.samples, clip.peaks});
        });
    }
    pool.plugins = engine.takeAllLivePluginInstances();

    const auto result = applyProjectTree(tree, &pool);

    // Instances no restored skeleton claimed (the snapshot dropped the
    // plugin): retire them lazily like a removed plugin - the old graph
    // sequence may still reference them until it is retired.
    std::vector<std::unique_ptr<juce::AudioProcessor>> unused;
    for (auto& p : pool.plugins)
        if (p.instance != nullptr)
            unused.push_back(std::move(p.instance));
    if (!unused.empty())
        engine.retirePluginInstances(std::move(unused));

    return result;
}

void ProjectManager::beginUndoAction()
{
    if (!projectOpen)
        return; // nothing to undo while no project is open

    // A previous action that never got an explicit end is finalised now,
    // capturing the current state as its after-state.
    if (pending.active)
        endUndoAction();

    pending.before = captureStateXml();
    pending.active = true;
}

void ProjectManager::endUndoAction()
{
    if (!pending.active)
        return;

    const auto after = captureStateXml();
    pushUndoEntry(pending.before, after);
    pending.active = false;
    dirty = true;
}

void ProjectManager::undo()
{
    if (pending.active)
        endUndoAction(); // finalise any in-flight action first

    if (undoStack.empty())
        return;

    const auto entry = undoStack.back();
    undoStack.pop_back();
    redoStack.push_back(entry.second);

    engine.stop(); // restoring requires a stopped transport (spec §6)
    const auto error = restoreStateXml(entry.first);
    if (error.failed())
        MIXO_LOG("undo: restore failed - " << error.getErrorMessage());
    dirty = true;
}

void ProjectManager::redo()
{
    if (pending.active)
        endUndoAction();

    if (redoStack.empty())
        return;

    const auto after = redoStack.back();
    redoStack.pop_back();
    undoStack.emplace_back(captureStateXml(), after);

    engine.stop();
    const auto error = restoreStateXml(after);
    if (error.failed())
        MIXO_LOG("redo: restore failed - " << error.getErrorMessage());
    dirty = true;
}

void ProjectManager::pushUndoEntry(const juce::String& before, const juce::String& after)
{
    // Skip no-op actions (nothing actually changed).
    if (before == after)
        return;

    undoStack.emplace_back(before, after);
    if (undoStack.size() > static_cast<size_t>(maxUndoEntries))
        undoStack.erase(undoStack.begin());

    redoStack.clear(); // a new action invalidates the redo history
}

//==============================================================================
// Clean unused files (Audio/, Cache/, Peak/)

juce::Result ProjectManager::previewUnusedFiles(CleanSummary& summary) const
{
    return collectUnusedFiles(summary, false);
}

juce::Result ProjectManager::cleanUnusedFiles(CleanSummary& summary)
{
    return collectUnusedFiles(summary, true);
}

juce::Result ProjectManager::collectUnusedFiles(CleanSummary& summary, bool remove) const
{
    if (!projectOpen || !getCurrentFile().existsAsFile())
        return juce::Result::fail(
            "Save the project first - unsaved projects have no audio folder");

    const juce::File projectDir = getCurrentFile().getParentDirectory();
    const juce::File audioFolder = projectDir.getChildFile("Audio");
    const juce::File cacheFolder = projectDir.getChildFile("Cache");
    const juce::File peakFolder = projectDir.getChildFile("Peak");

    // 1. Every clip path referenced by the current state or by any undo/redo
    // snapshot: undoing restores an earlier state, so a file referenced only
    // there must survive too. The cache/peak keys are derived from these.
    std::set<juce::File> referencedAudio;
    const auto collectFromSnapshot = [&](const juce::String& xml)
    {
        const auto tree = juce::ValueTree::fromXml(xml);
        for (const auto& track : tree)
        {
            if (!track.hasType(trackTag))
                continue;
            for (const auto& clipNode : track)
                if (clipNode.hasType(clipTag))
                    referencedAudio.insert(resolveProjectFile(
                        clipNode.getProperty("file", "").toString()));
        }
    };
    collectFromSnapshot(captureStateXml());
    for (const auto& entry : undoStack)
    {
        collectFromSnapshot(entry.first);
        collectFromSnapshot(entry.second);
    }
    for (const auto& after : redoStack)
        collectFromSnapshot(after);

    // 2. The SRC/peak cache keys of those files: Cache/<key>@<rate>.wav and
    // Peak/<key>@<rate>.pk are keyed by the source fingerprint
    // (AudioFileUtils::cacheKeyFor), so an entry whose key matches any
    // referenced file is kept regardless of the rate suffix.
    std::set<juce::String> referencedKeys;
    for (const auto& file : referencedAudio)
        referencedKeys.insert(AudioFileUtils::cacheKeyFor(file));

    // 3. Sweep a folder. Audio/ originals are matched by absolute path (their
    // names are not keyed); cache/peak entries by the key part before the
    // first '@' (the rate suffix, and anything not matching the pattern,
    // counts as unreferenced).
    const auto sweep = [&](const juce::File& folder, int& removed)
    {
        if (!folder.isDirectory())
            return;
        for (const auto& file : folder.findChildFiles(juce::File::findFiles, false))
        {
            const bool referenced = file.isAChildOf(audioFolder)
                ? referencedAudio.count(file) > 0
                : referencedKeys.count(file.getFileName().upToFirstOccurrenceOf(
                      "@", false, false)) > 0;
            if (referenced)
                continue;
            const juce::int64 size = file.getSize();
            if (remove)
            {
                if (file.deleteFile())
                {
                    ++removed;
                    summary.freedBytes += size;
                }
            }
            else
            {
                ++removed;
                summary.freedBytes += size;
            }
        }
    };
    sweep(audioFolder, summary.audioFiles);
    sweep(cacheFolder, summary.cacheFiles);
    sweep(peakFolder, summary.peakFiles);
    return juce::Result::ok();
}

int ProjectManager::getPendingClipCount() const
{
    // Counts skeleton clips (loading flag, no samples yet) across all tracks.
    // Mirrors scanAndEnqueueLoadingClips' view of "not ready": queued, in-
    // flight and not-yet-scanned skeletons all count until setClipData (or
    // the failure removal) flips them. No project = nothing pending.
    if (!projectOpen)
        return 0;
    int pending = 0;
    for (auto* track : engine.getAllTracks())
    {
        if (track->getType() == Track::Type::Group || track->getType() == Track::Type::FX)
            continue; // group/FX tracks never hold clips

        track->forEachClip([&](int, const Clip& clip)
        {
            if (clip.loading && clip.samples == nullptr)
                ++pending;
        });
    }
    return pending;
}

//==============================================================================
// Import / export

juce::File ProjectManager::resolveProjectFile(const juce::String& storedPath) const
{
    const juce::File current = getCurrentFile(); // locked snapshot (RPC loads write it concurrently)
    juce::File f(storedPath);
    if (!juce::File::isAbsolutePath(storedPath) && current.existsAsFile())
        f = current.getParentDirectory().getChildFile(storedPath);
    return f;
}

juce::File ProjectManager::getAudioFolder() const
{
    const juce::File current = getCurrentFile(); // locked snapshot
    if (!current.existsAsFile())
        return {};
    return current.getParentDirectory().getChildFile("Audio");
}

juce::File ProjectManager::getCacheFolder() const
{
    const juce::File current = getCurrentFile(); // locked snapshot
    if (!current.existsAsFile())
        return {};
    return current.getParentDirectory().getChildFile("Cache");
}

juce::File ProjectManager::getPeakFolder() const
{
    const juce::File current = getCurrentFile(); // locked snapshot
    if (!current.existsAsFile())
        return {};
    return current.getParentDirectory().getChildFile("Peak");
}

juce::String ProjectManager::reserveImportPath(const juce::File& source) const
{
    // Decides the final stored path before any background work runs: the
    // drag-drop skeleton carries it, so a save during the load already
    // writes the final path (a stale absolute path in the .mxp made every
    // subsequent open re-copy the file into Audio/).
    const juce::File current = getCurrentFile(); // locked snapshot
    if (copyAudioOnImport && current.existsAsFile()
        && !source.isAChildOf(current.getParentDirectory()))
    {
        const juce::File audioFolder = current.getParentDirectory().getChildFile("Audio");
        const juce::File dest = audioFolder.getChildFile(source.getFileName())
                                           .getNonexistentSibling();
        return dest.getRelativePathFrom(current.getParentDirectory());
    }
    return source.isAChildOf(current.getParentDirectory())
               ? source.getRelativePathFrom(current.getParentDirectory())
               : source.getFullPathName();
}

int ProjectManager::importClip(int trackId, const juce::File& source,
                               juce::int64 startTime, float level)
{
    // Locked snapshot of the project file: importClip can run on an RPC
    // thread (clip.import) while load()/save() write currentFile.
    const juce::File current = getCurrentFile();

    // 1. Copy the ORIGINAL audio into the project's Audio/ folder whenever the
    // project setting asks for it, the project is saved (has a directory) and
    // the source is outside it (the resampled audio only lives in memory;
    // Cache/ holds it only as a speed-up). The skip reasons are logged so an
    // unexpected absolute path in the .mxp can be traced.
    juce::File stored = source;
    const juce::File audioFolder = getAudioFolder();
    if (copyAudioOnImport && current.existsAsFile()
        && !source.isAChildOf(current.getParentDirectory()))
    {
        // Same folder-creation race guard as processImport: clip.import may
        // land while the drag-drop workers are creating Audio/ (or vice
        // versa) - CreateDirectory fails with ERROR_ALREADY_EXISTS for the
        // loser, so "the folder exists now" counts as success.
        if (!audioFolder.isDirectory()
            && !audioFolder.createDirectory().wasOk()
            && !audioFolder.isDirectory())
        {
            MIXO_LOG("project: could not create " << audioFolder.getFullPathName());
        }
        else
        {
            auto dest = audioFolder.getChildFile(source.getFileName()).getNonexistentSibling();
            if (source.copyFileTo(dest))
                stored = dest;
            else
                MIXO_LOG("project: could not copy " << source.getFileName() << " into " << audioFolder.getFullPathName());
        }
    }
    else if (copyAudioOnImport && !current.existsAsFile())
    {
        MIXO_LOG("import: copy skipped for " << source.getFileName()
                 << " (project not saved yet - stored as an absolute path)");
    }
    else if (!copyAudioOnImport)
    {
        MIXO_LOG("import: copy skipped for " << source.getFileName()
                 << " (copyAudioOnImport is off - stored as "
                 << (source.isAChildOf(current.getParentDirectory()) ? "a project-relative path" : "an absolute path") << ")");
    }

    // 2. Load resampled to the playback sample rate (SRC cache under Cache/,
    // created on demand when the project is saved), and the waveform peak
    // pyramid the arrangement view draws from (Peak/ cache).
    const double targetRate = engine.getEffectiveSampleRate();
    std::shared_ptr<juce::AudioBuffer<float>> samples;
    if (current.existsAsFile())
        samples = AudioFileUtils::loadAudioFileWithCache(stored, targetRate, getCacheFolder());
    else
        samples = AudioFileUtils::loadAudioFile(stored, targetRate);
    if (samples == nullptr)
        return -1;

    // 3. Store the clip with the path as it will be persisted (relative when
    // inside the project directory).
    Clip clip;
    clip.filePath = stored.isAChildOf(current.getParentDirectory())
                        ? stored.getRelativePathFrom(current.getParentDirectory())
                        : stored.getFullPathName();
    clip.startTime = juce::jmax<juce::int64>(0, startTime);
    clip.length = samples->getNumSamples();
    clip.level = juce::jlimit(0.0f, 2.0f, level);
    clip.samples = samples;
    if (current.existsAsFile())
        clip.peaks = AudioFileUtils::loadClipPeaks(stored, targetRate, getPeakFolder(), *samples);

    if (!engine.addClipToTrack(trackId, clip))
        return -1;
    if (auto* track = engine.getTrack(trackId))
        return track->getClipCount() - 1;
    return -1;
}

//==============================================================================
// Async import (drag & drop): skeleton clips are added by the UI, the heavy
// work runs here on one background thread, results are applied on the
// message thread.

void ProjectManager::scanAndEnqueueLoadingClips()
{
    // Message thread (called from the arrangement view's timer). Every
    // skeleton clip (loading flag, no samples yet) is queued for the import
    // worker unless an entry for it is already queued. The scan is what
    // starts dropped imports; it also re-queues skeletons restored by
    // undo/redo, which never pass through the drop handler again.
    for (auto* track : engine.getAllTracks())
    {
        if (track->getType() == Track::Type::Group || track->getType() == Track::Type::FX)
            continue; // group/FX tracks never hold clips

        const int trackId = track->getId();
        track->forEachClip([&](int index, const Clip& clip)
        {
            if (!clip.loading || clip.samples != nullptr)
                return;

            // Dedup covers both queued and in-flight jobs: a worker pops a
            // job before the clip is filled (setClipData runs later on the
            // message thread), so checking only the queue would re-enqueue
            // the same skeleton on every 33 ms scan while its file loads.
            const juce::ScopedLock lock(importQueueLock);
            if (importingClips.count({trackId, index}) != 0)
                return; // queued or currently being loaded
            // Stored paths are relative to the project directory (or
            // absolute for external sources); resolve before loading.
            importQueue.push_back(makePendingImport(trackId, index,
                                                    resolveProjectFile(clip.filePath)));
            importingClips.emplace(trackId, index);
            // Wake every worker: one notification would leave the others
            // asleep, serialising the queue through the first woken thread.
            for (auto& loader : importLoaders)
                loader->notify();
        });
    }

    // One plugin skeleton per tick: VST3 creation must run on the message
    // thread, and instantiating every restored plugin at once would freeze
    // the UI for the sum of all creation times (see processNextPendingPlugin).
    processNextPendingPlugin();
}

int ProjectManager::getPendingPluginCount() const
{
    if (!projectOpen)
        return 0;
    int pending = 0;
    for (auto* track : engine.getAllTracksIncludingMaster())
        pending += track->getPendingPluginCount();
    return pending;
}

void ProjectManager::processNextPendingPlugin()
{
    // Message thread (called from the 30 Hz scan). Creates the next restored
    // plugin skeleton: createPlugin (which may take seconds for heavy VST3s)
    // runs here, fillPluginSkeleton restores the saved state/params and the
    // graph rebuild publishes the new node. A failed creation removes the
    // skeleton entry (like a failed clip import).
    PendingPlugin job;
    {
        // Pop under the queue lock: applyProjectTree may still be pushing
        // entries (project.load on an RPC thread).
        const juce::ScopedLock lock(pendingPluginsLock);
        if (pendingPlugins.empty())
            return;

        job = std::move(pendingPlugins.front());
        pendingPlugins.pop_front();
    }

    auto plugin = pluginFactory.createPlugin(job.pluginId);
    if (plugin == nullptr)
    {
        // The skeleton is located by pluginId: it may have been reordered or
        // the chain edited while the plugin was loading.
        engine.removePluginSkeletonFromTrack(job.trackId, job.postFader, job.pluginId);
        MIXO_LOG("project: plugin load failed, skeleton removed: " << job.pluginId);
        return;
    }

    const auto start = juce::Time::getMillisecondCounter();
    engine.fillPluginSkeletonOnTrack(job.trackId, job.postFader, job.pluginId, std::move(plugin));
    int remaining;
    {
        const juce::ScopedLock lock(pendingPluginsLock);
        remaining = static_cast<int>(pendingPlugins.size());
    }
    MIXO_LOG("project: plugin ready " << job.pluginId << " in "
             << (int) (juce::Time::getMillisecondCounter() - start) << " ms ("
             << remaining << " pending)");
}

ProjectManager::PendingImport ProjectManager::makePendingImport(int trackId, int clipIndex,
                                                                const juce::File& source)
{
    // Capture the import policy and the project folders now (message
    // thread); the project may change while the file loads.
    PendingImport job;
    job.trackId = trackId;
    job.clipIndex = clipIndex;
    job.source = source;
    job.projectDir = getCurrentFile().getParentDirectory(); // locked snapshot
    job.audioFolder = getAudioFolder();
    job.cacheFolder = getCacheFolder();
    job.peakFolder = getPeakFolder();
    job.copyAudio = copyAudioOnImport;
    job.targetRate = engine.getEffectiveSampleRate();

    // Open/undo skeletons carry the project-file length (authoritative —
    // clips may be trimmed or extend past the source end); the loader keeps
    // it. Drag-drop skeletons (header estimates) get the buffer length.
    // Drag-drop skeletons also carry Clip::copyOnImport (the import policy
    // copies their source into Audio/); open/undo skeletons reference
    // existing files and leave it false.
    job.savedLength = -1;
    if (auto* track = engine.getTrack(trackId))
    {
        const auto clips = track->getClips();
        if (clipIndex >= 0 && clipIndex < (int) clips.size())
        {
            const auto& clip = clips[(size_t) clipIndex];
            if (clip.lengthFromProject)
                job.savedLength = clip.length;
            job.copyOnImport = clip.copyOnImport;
            // Drag-drop skeletons carry the ORIGINAL dropped file here; the
            // skeleton's filePath already holds the reserved Audio/
            // destination (relative), which becomes destFile - the copy must
            // land exactly there so the persisted path always matches the
            // file on disk. An unsaved project has no Audio/ folder: it
            // references the source in place (reserveImportPath returned
            // the absolute source path), so destFile stays invalid and no
            // copy happens.
            if (clip.importSourceFile.isNotEmpty())
            {
                job.source = juce::File(clip.importSourceFile);
                if (job.projectDir.isDirectory())
                    job.destFile = job.projectDir.getChildFile(clip.filePath);
            }
        }
    }
    return job;
}

void ProjectManager::runImportLoader(ImportLoader& self)
{
    // One of several workers sharing the queue (importQueueLock). Each worker
    // takes one file at a time; a worker that finds the queue empty sleeps on
    // its own condition variable until a job is signalled (or the exit check
    // fires). processImport holds no shared mutable state, so the workers
    // only contend on the queue and the cache-file writes.
    while (!self.threadShouldExit())
    {
        PendingImport job;
        bool hasJob = false;
        {
            const juce::ScopedLock lock(importQueueLock);
            if (!importQueue.empty())
            {
                job = importQueue.front();
                importQueue.pop_front();
                hasJob = true;
            }
        }

        if (!hasJob)
        {
            self.wait(500); // sleeps until notified (or the exit check)
            continue;
        }

        processImport(job);
    }
}

void ProjectManager::processImport(const PendingImport& job)
{
    // Mirrors importClip's steps 1-2, off the message thread: copy the
    // ORIGINAL audio into the project's Audio/ folder whenever the captured
    // policy asks for it, then load resampled to the playback rate (SRC
    // cache under Cache/, created on demand).
    //
    // Only drag-drop skeletons copy (Clip::copyOnImport): their source is a
    // file the user just dropped. Project-open and undo/redo skeletons
    // reference existing files (an Audio/ copy or an external absolute path)
    // - copying those here on every open multiplied files in Audio/
    // (getNonexistentSibling renames) and regenerated Cache//Peak/ entries
    // (each copy is a new file, so a new cache key) every time the project
    // was loaded.
    juce::File stored = job.source;
    if (job.copyOnImport && job.copyAudio && job.destFile != juce::File{}
        && !job.source.isAChildOf(job.projectDir))
    {
        // Copy to the reserved destination (the skeleton's filePath): the
        // .mxp may already reference it, and re-running getNonexistentSibling
        // here could pick a name different from the one the skeleton carries.
        //
        // The four workers race to create Audio/ on a fresh project: the
        // winner's CreateDirectory succeeds, the losers get
        // ERROR_ALREADY_EXISTS and JUCE reports failure. Treat "the folder
        // exists now" as success - a silent skip left the clip's absolute
        // source path in the .mxp and no copy in Audio/ (mixed relative/
        // absolute paths after a multi-file drop).
        if (!job.audioFolder.isDirectory()
            && !job.audioFolder.createDirectory().wasOk()
            && !job.audioFolder.isDirectory())
        {
            MIXO_LOG("project: could not create " << job.audioFolder.getFullPathName());
        }
        else if (job.source.copyFileTo(job.destFile))
        {
            stored = job.destFile;
        }
        else
        {
            MIXO_LOG("project: could not copy " << job.source.getFileName()
                    << " into " << job.audioFolder.getFullPathName());
        }
    }
    else if (job.copyOnImport)
    {
        // A drag-drop import that skips the copy leaves an absolute path in
        // the .mxp; log every reason so it stays traceable.
        MIXO_LOG("import: copy skipped for " << job.source.getFileName()
                 << " (copyAudioOnImport=" << (job.copyAudio ? "on" : "off")
                 << ", dest=" << (job.destFile == juce::File{}
                                   ? juce::String("none")
                                   : job.destFile.getFullPathName())
                 << ", sourceInsideProject=" << (job.source.isAChildOf(job.projectDir) ? "yes" : "no")
                 << ", projectDir=" << (job.projectDir.isDirectory()
                                         ? job.projectDir.getFullPathName()
                                         : juce::String("none")) << ")");
    }

    std::shared_ptr<juce::AudioBuffer<float>> samples;
    if (job.cacheFolder != juce::File{})
        samples = AudioFileUtils::loadAudioFileWithCache(stored, job.targetRate, job.cacheFolder);
    else
        samples = AudioFileUtils::loadAudioFile(stored, job.targetRate);

    if (samples == nullptr)
    {
        // Unloadable file: drop the skeleton clip on the message thread.
        const juce::String name = job.source.getFileName();
        juce::MessageManager::callAsync([this, job, name]
        {
            engine.removeClipFromTrack(job.trackId, job.clipIndex);
            {
                const juce::ScopedLock lock(importQueueLock);
                importingClips.erase({job.trackId, job.clipIndex});
            }
            MIXO_LOG("import: failed to load " << name << " (skeleton clip removed)");
        });
        return;
    }

    // Waveform peaks are computed on this worker thread too (Peak/ cache
    // under the project directory, same read-or-compute rule as importClip).
    const auto peaks = job.peakFolder != juce::File{}
        ? AudioFileUtils::loadClipPeaks(stored, job.targetRate, job.peakFolder, *samples)
        : nullptr;

    const juce::String storedPath = job.projectDir.isDirectory()
                                        && stored.isAChildOf(job.projectDir)
                                        ? stored.getRelativePathFrom(job.projectDir)
                                        : stored.getFullPathName();
    // Project-file skeletons keep their saved length (setClipData skips the
    // override for them); drag-drop skeletons get the exact buffer length.
    const juce::int64 clipLength = job.savedLength >= 0
                                       ? job.savedLength
                                       : (juce::int64) samples->getNumSamples();
    juce::MessageManager::callAsync([this, job, samples, peaks, storedPath, clipLength]
    {
        // No-ops when the skeleton was replaced/undone in the meantime.
        engine.setClipDataOnTrack(job.trackId, job.clipIndex, samples, peaks,
                                  storedPath, clipLength);
        // Free the dedup entry after the fill: the clip's loading flag is
        // cleared by setClipData, so a later scan would skip it anyway; the
        // erase keeps the set clean for skeletons replaced by undo/redo.
        {
            const juce::ScopedLock lock(importQueueLock);
            importingClips.erase({job.trackId, job.clipIndex});
        }
    });
}

juce::Result ProjectManager::exportAudio(const juce::File& file, const ExportOptions& options,
                                         const std::function<bool(double)>& progress)
{
    if (engine.isPlaying())
        return juce::Result::fail("Stop transport before rendering");

    // Make sure the target folder exists (e.g. the project's Export/ dir).
    if (!file.getParentDirectory().isDirectory()
        && !file.getParentDirectory().createDirectory().wasOk())
        return juce::Result::fail("Cannot create the export folder: "
                                  + file.getParentDirectory().getFullPathName());

    // Render range: the loop region (loopStart..loopEnd) or the whole project
    // (from position 0, matching mainstream DAW "export all" behaviour).
    juce::int64 renderStart = 0;
    juce::int64 numSamples = options.durationSamples;
    if (options.useLoopRange)
    {
        const auto start = engine.getLoopStart(), end = engine.getLoopEnd();
        if (end <= start)
            return juce::Result::fail("The loop range is not set (enable and size a loop first)");
        renderStart = start;
        numSamples = end - start;
    }
    if (numSamples < 0)
        numSamples = calculateProjectLength();
    if (numSamples <= 0)
        return juce::Result::fail("Nothing to render: the project has no clips");

    const double renderRate = engine.getEffectiveSampleRate();
    const double outRate = options.sampleRate > 0.0 ? options.sampleRate : getProjectSampleRate();
    const int outBits = (options.bitDepth == 16 || options.bitDepth == 24)
                            ? options.bitDepth : bitDepth;

    // Render to a temporary WAV (playback rate, float32), then convert to the
    // requested rate/bit depth. Two-pass keeps the offline render simple and
    // lets SRC reuse the same pipeline as imports.
    const juce::File renderTemp = file.getSiblingFile(
        file.getFileNameWithoutExtension() + ".render.wav");
    engine.setPosition(renderStart);
    // The render dominates the export time; report it as 0..95% and let the
    // re-encode below finish at 100%. Real-time export plays the project
    // through the device (optionally muted) while recording it.
    const auto renderResult = options.realTime
        ? engine.renderToFileRealTime(
              renderTemp, numSamples, options.muteOutput,
              progress != nullptr
                  ? std::function<bool(double)>([&progress](double p) { return progress(0.95 * p); })
                  : std::function<bool(double)>{})
        : engine.renderToFile(
              renderTemp, numSamples,
              progress != nullptr
                  ? std::function<bool(double)>([&progress](double p) { return progress(0.95 * p); })
                  : std::function<bool(double)>{});
    if (renderResult.failed())
    {
        renderTemp.deleteFile();
        return renderResult;
    }

    // No conversion needed: move the rendered file into place.
    if (juce::approximatelyEqual(renderRate, outRate) && outBits == 32)
    {
        file.deleteFile(); // moveFileTo does not overwrite an existing target
        renderTemp.moveFileTo(file);
        if (progress != nullptr)
            progress(1.0);
        MIXO_LOG("project: exported " << file.getFullPathName()
                 << " (" << numSamples << " samples @ " << (int) juce::roundToInt(outRate) << " Hz, " << outBits << "-bit)");
        return juce::Result::ok();
    }

    // Read the render back, resample if needed, write with the target bit
    // depth (JUCE dithers when downconverting to 16/24-bit).
    juce::AudioFormatManager readerManager;
    readerManager.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(readerManager.createReaderFor(renderTemp));
    if (reader == nullptr)
    {
        renderTemp.deleteFile();
        return juce::Result::fail("Cannot read the rendered audio");
    }

    const int numChannels = juce::jmax(1, (int) reader->numChannels);
    juce::AudioBuffer<float> rendered(numChannels, (int) reader->lengthInSamples);
    const bool readOk = reader->read(&rendered, 0, (int) reader->lengthInSamples, 0, true, true);
    reader.reset();
    if (!readOk)
    {
        renderTemp.deleteFile();
        return juce::Result::fail("Cannot read the rendered audio");
    }
    const int outLength = juce::approximatelyEqual(renderRate, outRate)
                              ? rendered.getNumSamples()
                              : juce::roundToInt(rendered.getNumSamples() * outRate / renderRate);

    // The export target may already exist from a previous export; remove it
    // first - JUCE 9's createOutputStream opens in append mode, which would
    // concatenate the new render onto the old one (Agents.md §6.5).
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
    {
        renderTemp.deleteFile();
        return juce::Result::fail("Cannot create output file: " + file.getFullPathName());
    }

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(
        stream.release(), outRate, numChannels, outBits, {}, 0));
    if (writer == nullptr)
    {
        renderTemp.deleteFile();
        return juce::Result::fail("Cannot create WAV writer for: " + file.getFullPathName());
    }

    if (juce::approximatelyEqual(renderRate, outRate))
    {
        writer->writeFromAudioSampleBuffer(rendered, 0, outLength);
    }
    else
    {
        // Per-channel streaming SRC into the writer (4-point Lagrange, the
        // same converter as imports; process() produces N outputs and returns
        // the consumed inputs, see AudioFileUtils).
        juce::AudioBuffer<float> converted(numChannels, outLength);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            juce::LagrangeInterpolator interp;
            const auto* in = rendered.getReadPointer(ch);
            auto* dst = converted.getWritePointer(ch);
            int srcPos = 0, dstPos = 0;
            while (dstPos < outLength)
            {
                // Cancellation check: the re-encode can be long for big
                // projects; abort and remove both the partial target and the
                // temporary render file.
                if (progress != nullptr
                    && !progress(0.95 + 0.05 * dstPos / outLength))
                {
                    writer.reset(); // close the stream before deleting the file
                    renderTemp.deleteFile();
                    file.deleteFile();
                    return juce::Result::fail("Export cancelled");
                }
                const int outChunk = juce::jmin(1024, outLength - dstPos);
                const int available = rendered.getNumSamples() - srcPos;
                if (available <= 0)
                    break;
                // speedRatio = input per output sample = renderRate / outRate
                srcPos += interp.process(renderRate / outRate, in + srcPos, dst + dstPos,
                                         outChunk, available, 0);
                dstPos += outChunk;
            }
        }
        writer->writeFromAudioSampleBuffer(converted, 0, outLength);
    }
    writer.reset();
    renderTemp.deleteFile();

    if (progress != nullptr)
        progress(1.0);
    MIXO_LOG("project: exported " << file.getFullPathName()
             << " (" << outLength << " samples @ " << (int) juce::roundToInt(outRate) << " Hz, " << outBits << "-bit)");
    return juce::Result::ok();
}

//==============================================================================

juce::int64 ProjectManager::maxClipEnd() const
{
    juce::int64 end = 0;
    for (auto* track : engine.getAllTracks())
        track->forEachClip([&end](int, const Clip& clip)
        {
            end = juce::jmax(end, clip.startTime + clip.length);
        });
    return end;
}

juce::int64 ProjectManager::calculateProjectLength() const
{
    return maxClipEnd() + static_cast<juce::int64>(engine.getSampleRate()) * 2; // 2 s tail
}

juce::ValueTree ProjectManager::buildProjectTree() const
{
    juce::ValueTree root(projectTag);
    root.setProperty("version", "1.2", nullptr);
    root.setProperty("name", projectName, nullptr);
    root.setProperty("sampleRate", projectSampleRate > 0 ? projectSampleRate : engine.getEffectiveSampleRate(), nullptr);
    root.setProperty("bitDepth", bitDepth, nullptr);
    root.setProperty("copyAudioOnImport", copyAudioOnImport ? 1 : 0, nullptr);
    // Effective duration: clips dragged beyond the set duration grow it, so
    // the persisted property always covers the whole timeline.
    root.setProperty("duration", juce::jmax(projectDuration, maxClipEnd()), nullptr);

    juce::ValueTree transport(transportTag);
    transport.setProperty("bpm", engine.getBPM(), nullptr);
    transport.setProperty("position", engine.getPosition(), nullptr);
    transport.setProperty("timeSigNum", engine.getTimeSignatureNum(), nullptr);
    transport.setProperty("timeSigDen", engine.getTimeSignatureDen(), nullptr);
    transport.setProperty("loopEnabled", engine.isLoopEnabled() ? 1 : 0, nullptr);
    transport.setProperty("loopStart", engine.getLoopStart(), nullptr);
    transport.setProperty("loopEnd", engine.getLoopEnd(), nullptr);
    root.appendChild(transport, nullptr);

    for (auto* track : engine.getAllTracksIncludingMaster())
    {
        juce::ValueTree trackNode(trackTag);
        trackNode.setProperty("id", track->getId(), nullptr);
        trackNode.setProperty("name", track->getName(), nullptr);
        trackNode.setProperty("type", Track::typeToString(track->getType()), nullptr);
        trackNode.setProperty("mode", Track::modeToString(track->getWorkingMode()), nullptr);
        trackNode.setProperty("volume", track->getVolume(), nullptr);
        trackNode.setProperty("pan", track->getPan(), nullptr);
        trackNode.setProperty("muted", track->isMuted() ? 1 : 0, nullptr);
        trackNode.setProperty("soloed", track->isSoloed() ? 1 : 0, nullptr);
        trackNode.setProperty("color", static_cast<juce::int64>(track->getColors().base.getARGB()), nullptr);
        trackNode.setProperty("sampleRate", engine.getSampleRate(), nullptr);
        trackNode.setProperty("outputTarget", track->getOutputTarget(), nullptr);

        // Clips: clip.filePath is already the stored form (relative when the
        // source lives inside the project directory, absolute otherwise).
        for (const auto& clip : track->getClips())
        {
            juce::ValueTree clipNode(clipTag);
            clipNode.setProperty("file", clip.filePath, nullptr);
            clipNode.setProperty("start", clip.startTime, nullptr);
            clipNode.setProperty("length", clip.length, nullptr);
            clipNode.setProperty("sourceOffset", clip.sourceOffset, nullptr);
            clipNode.setProperty("level", clip.level, nullptr);
            clipNode.setProperty("fadeIn", clip.fadeInSamples, nullptr);
            clipNode.setProperty("fadeOut", clip.fadeOutSamples, nullptr);
            clipNode.setProperty("muted", clip.muted ? 1 : 0, nullptr);
            clipNode.setProperty("reversed", clip.reversed ? 1 : 0, nullptr);
            clipNode.setProperty("fadeCurve", clip.fadeCurve, nullptr);
            clipNode.setProperty("envelopeEnabled", clip.gainEnvelopeEnabled ? 1 : 0, nullptr);
            // Gain envelope: one child per point (already sorted by time).
            for (const auto& pt : clip.gainEnvelope)
            {
                juce::ValueTree envNode(envelopePointTag);
                envNode.setProperty("time", pt.time, nullptr);
                envNode.setProperty("gain", pt.gain, nullptr);
                clipNode.appendChild(envNode, nullptr);
            }
            trackNode.appendChild(clipNode, nullptr);
        }

        // Plugins. `chain` distinguishes the pre-fader ("pre", default for
        // backward compatibility) and post-fader ("post") chains.
        const auto appendPlugin = [&trackNode](const Track::PluginEntry& entry, const juce::String& chain)
        {
            // Only skeleton entries (loading) may lack an instance; a fully
            // empty entry should not exist.
            if (entry.instance == nullptr && !entry.loading)
                return;

            juce::ValueTree pluginNode(pluginTag);
            pluginNode.setProperty("id", entry.pluginId, nullptr);
            pluginNode.setProperty("bypassed", entry.bypassed->load() ? 1 : 0, nullptr);
            pluginNode.setProperty("chain", chain, nullptr);

            if (entry.instance != nullptr)
            {
                // Live instance: serialise its current parameters and state.
                const auto& parameters = entry.instance->getParameters();
                for (int i = 0; i < parameters.size(); ++i)
                {
                    juce::ValueTree paramNode(parameterTag);
                    paramNode.setProperty("index", i, nullptr);
                    paramNode.setProperty("value", parameters[i]->getValue(), nullptr);
                    pluginNode.appendChild(paramNode, nullptr);
                }

                juce::MemoryBlock state;
                entry.instance->getStateInformation(state);
                juce::MemoryOutputStream encoded;
                juce::Base64::convertToBase64(encoded, state.getData(), state.getSize());
                juce::ValueTree stateNode(stateTag);
                stateNode.setProperty("data", encoded.toString(), nullptr);
                pluginNode.appendChild(stateNode, nullptr);
            }
            else
            {
                // Loading skeleton: serialise its saved params/state, so an
                // undo snapshot or a save taken while the plugin is still
                // loading restores exactly what the skeleton carries. Saved
                // params are (index, value) pairs - the index is explicit.
                for (const auto& pv : entry.savedParams)
                {
                    juce::ValueTree paramNode(parameterTag);
                    paramNode.setProperty("index", pv.first, nullptr);
                    paramNode.setProperty("value", pv.second, nullptr);
                    pluginNode.appendChild(paramNode, nullptr);
                }

                if (entry.savedState.getSize() > 0)
                {
                    juce::MemoryOutputStream encoded;
                    juce::Base64::convertToBase64(encoded, entry.savedState.getData(),
                                                  entry.savedState.getSize());
                    juce::ValueTree stateNode(stateTag);
                    stateNode.setProperty("data", encoded.toString(), nullptr);
                    pluginNode.appendChild(stateNode, nullptr);
                }
            }

            trackNode.appendChild(pluginNode, nullptr);
        };

        for (const auto& entry : track->getPluginEntries())
            appendPlugin(entry, "pre");
        for (const auto& entry : track->getPostFaderPluginEntries())
            appendPlugin(entry, "post");

        // Sends (post-plugins / pre-fader taps). Each send carries its own
        // target plus level/pan/mute (the send-control popup edits them, so
        // they must survive save/load and undo snapshots like the track
        // parameters above).
        for (const auto& view : track->getSendEntryViews())
        {
            juce::ValueTree sendNode(sendTag);
            sendNode.setProperty("target", view.targetId, nullptr);
            sendNode.setProperty("volume", view.volume != nullptr
                                               ? view.volume->load(std::memory_order_relaxed)
                                               : 1.0f, nullptr);
            sendNode.setProperty("pan", view.pan != nullptr
                                            ? view.pan->load(std::memory_order_relaxed)
                                            : 0.0f, nullptr);
            sendNode.setProperty("muted", view.muted != nullptr
                                              ? (view.muted->load(std::memory_order_relaxed) ? 1 : 0)
                                              : 0, nullptr);
            trackNode.appendChild(sendNode, nullptr);
        }

        // Enabled automation parameters (the UI dropdown state): comma-
        // separated paramIds, plus the one currently shown in the arrangement
        // view. The curves themselves are saved below under Automation.
        const auto enabledParams = track->getEnabledAutomationParams();
        if (!enabledParams.empty())
        {
            juce::StringArray paramIds;
            for (const auto& p : enabledParams)
                paramIds.add(p);
            trackNode.setProperty("automationParams", paramIds.joinIntoString(","), nullptr);
        }
        const auto selectedParam = track->getSelectedAutomationParam();
        if (selectedParam.isNotEmpty())
            trackNode.setProperty("automationSelected", selectedParam, nullptr);

        // Automation
        for (const auto& key : engine.getAutomation().getCurveKeys())
        {
            if (key.first != track->getId())
                continue;

            const auto points = engine.getAutomation().getCurvePoints(key.first, key.second);
            if (points.empty())
                continue;

            juce::ValueTree autoNode(automationTag);
            autoNode.setProperty("paramId", key.second, nullptr);
            for (const auto& pt : points)
            {
                juce::ValueTree pointNode(pointTag);
                pointNode.setProperty("time", pt.time, nullptr);
                pointNode.setProperty("value", pt.value, nullptr);
                autoNode.appendChild(pointNode, nullptr);
            }
            trackNode.appendChild(autoNode, nullptr);
        }

        root.appendChild(trackNode, nullptr);
    }

    return root;
}

juce::Result ProjectManager::applyProjectTree(const juce::ValueTree& tree, RestorePool* pool)
{
    const auto t0 = juce::Time::getMillisecondCounter();
    engine.clearAllTracks();
    engine.getAutomation().clearAll();
    {
        // Drop jobs and dedup entries from the previous tree: stale ones
        // would re-run the old import (harmless but wasteful) and stale
        // dedup entries would block the new project's skeletons.
        const juce::ScopedLock lock(importQueueLock);
        importQueue.clear();
        importingClips.clear();
    }
    {
        const juce::ScopedLock lock(pendingPluginsLock);
        pendingPlugins.clear(); // skeletons from a previous tree (undo/redo) are gone
    }

    projectName = tree.getProperty("name", projectName).toString();
    projectDuration = static_cast<juce::int64>(tree.getProperty("duration", 0));
    engine.setProjectDuration(projectDuration); // transport stop bound follows undo/redo too

    const auto transport = tree.getChildWithName(transportTag);
    if (transport.isValid())
    {
        engine.setBPM(static_cast<double>(transport.getProperty("bpm", 120.0)));
        engine.setTimeSignature(static_cast<int>(transport.getProperty("timeSigNum", 4)),
                                static_cast<int>(transport.getProperty("timeSigDen", 4)));
        engine.setLoopEnabled(static_cast<int>(transport.getProperty("loopEnabled", 0)) != 0);
        engine.setLoopRegion(static_cast<juce::int64>(transport.getProperty("loopStart", 0)),
                             static_cast<juce::int64>(transport.getProperty("loopEnd", 1)));
    }

    // Create every declared track in ONE batched topology update before
    // configuring any of them: addTrack() rebuilds the whole graph per call,
    // which would make the load O(tracks^2). The master bus already exists
    // (created at initialise, preserved by clearAllTracks) and is skipped;
    // a project file with a master <Track> element only restores its state
    // in place. Old files without one keep the default. The graph is rebuilt
    // once more at the end (requestGraphRebuild below) so the restored
    // routing takes effect in a single pass.
    {
        std::vector<std::pair<int, Track::Type>> specs;
        for (const auto& trackNode : tree)
        {
            if (!trackNode.hasType(trackTag))
                continue;
            const int id = static_cast<int>(trackNode.getProperty("id", -1));
            if (engine.getTrack(id) != nullptr)
                continue; // already exists (the master bus)
            specs.emplace_back(id,
                Track::typeFromString(trackNode.getProperty("type", "audio").toString()));
        }
        engine.addTracksWithIds(specs);
    }
    const auto tracksEnd = juce::Time::getMillisecondCounter();

    for (const auto& trackNode : tree)
    {
        if (!trackNode.hasType(trackTag))
            continue;

        const int id = static_cast<int>(trackNode.getProperty("id", -1));

        // Created by the batched pass above; a missing track means creation
        // failed and the rest of its state is skipped.
        auto* track = engine.getTrack(id);
        if (track == nullptr)
            continue;

        track->setName(trackNode.getProperty("name", "Track").toString());
        // Working mode: files saved before the mode existed default to stereo
        // (modeFromString maps unknown / missing values to Stereo).
        track->setWorkingMode(
            Track::modeFromString(trackNode.getProperty("mode", "stereo").toString()));
        track->setVolume(static_cast<float>(trackNode.getProperty("volume", 1.0)));
        track->setPan(static_cast<float>(trackNode.getProperty("pan", 0.0)));
        track->setMute(static_cast<int>(trackNode.getProperty("muted", 0)) != 0);
        track->setSolo(static_cast<int>(trackNode.getProperty("soloed", 0)) != 0);
        track->setColor(juce::Colour(static_cast<juce::uint32>(
            static_cast<juce::int64>(trackNode.getProperty("color",
                static_cast<juce::int64>(0xFF4FC3F7))))));

        // Output routing. The graph is rebuilt once after all tracks have been
        // created and their routing targets resolved (see requestGraphRebuild
        // at the end); intermediate rebuilds from addTrack/addPlugin calls
        // would otherwise wire a partially-restored routing.
        track->setOutputTarget(static_cast<int>(trackNode.getProperty("outputTarget", -1)));

        // Enabled automation parameters (the UI dropdown state). The curves
        // are restored below; this list decides which curves are visible.
        const auto paramsStr = trackNode.getProperty("automationParams", "").toString();
        if (paramsStr.isNotEmpty())
        {
            for (const auto& p : juce::StringArray::fromTokens(paramsStr, ",", ""))
                track->addEnabledAutomationParam(p.trim());
        }
        track->setSelectedAutomationParam(trackNode.getProperty("automationSelected", "").toString());

        // Clips
        for (const auto& clipNode : trackNode)
        {
            if (!clipNode.hasType(clipTag))
                continue;

            Clip clip;
            // Stored form (relative when the source is inside the project
            // directory, absolute for external sources); the background
            // loader resolves it against the project directory (see
            // scanAndEnqueueLoadingClips).
            clip.filePath = clipNode.getProperty("file", "").toString();
            clip.startTime = static_cast<juce::int64>(clipNode.getProperty("start", 0));
            clip.length = static_cast<juce::int64>(clipNode.getProperty("length", 0));
            // Content-window offset (split halves / left-trims); v1.1 and
            // earlier files lack it -> 0 (whole-file clips).
            clip.sourceOffset = static_cast<juce::int64>(clipNode.getProperty("sourceOffset", 0));
            clip.level = static_cast<float>(clipNode.getProperty("level", 1.0));
            clip.fadeInSamples = static_cast<int>(clipNode.getProperty("fadeIn", 0));
            clip.fadeOutSamples = static_cast<int>(clipNode.getProperty("fadeOut", 0));
            clip.muted = static_cast<int>(clipNode.getProperty("muted", 0)) != 0;
            clip.reversed = static_cast<int>(clipNode.getProperty("reversed", 0)) != 0;
            clip.fadeCurve = juce::jlimit(0, 3, static_cast<int>(clipNode.getProperty("fadeCurve", 0)));
            clip.gainEnvelopeEnabled = static_cast<int>(clipNode.getProperty("envelopeEnabled", 0)) != 0;
            // Gain envelope points (file order is sorted by time already).
            for (const auto& envNode : clipNode)
            {
                if (!envNode.hasType(envelopePointTag))
                    continue;
                Clip::EnvelopePoint pt;
                pt.time = static_cast<juce::int64>(envNode.getProperty("time", 0));
                pt.gain = static_cast<float>(envNode.getProperty("gain", 1.0));
                clip.gainEnvelope.push_back(pt);
            }
            // Files saved before the gain-adjustment switch existed carried
            // only points, and an envelope with points was always active:
            // default such clips to enabled (backward compatibility).
            if (!clipNode.hasProperty("envelopeEnabled") && !clip.gainEnvelope.empty())
                clip.gainEnvelopeEnabled = true;
            // The saved length is authoritative — clips may be trimmed or
            // extend past the source end (the tail plays silence) — and
            // survives the load via Clip::lengthFromProject.
            clip.lengthFromProject = true;
            // Undo/redo fast restore: when the clip's audio is still in
            // memory (the snapshot restores within the same project), reuse
            // it instead of placing a skeleton that would re-read the file
            // from disk (Cache/ SRC + Peak/) one at a time — that made undo
            // look exactly like reopening the project. The resolved path
            // matches the background loader's resolution, so the key is
            // exact.
            if (pool != nullptr)
            {
                const auto it = pool->clips.find(
                    resolveProjectFile(clip.filePath).getFullPathName());
                if (it != pool->clips.end())
                {
                    clip.samples = it->second.samples;
                    clip.peaks = it->second.peaks;
                }
            }
            if (clip.samples == nullptr)
            {
                // Skeleton: the audio (+ waveform peaks) loads on the
                // background import thread, one file at a time, so opening a
                // project never blocks the message thread on the clip data.
                clip.loading = true;
            }
            engine.addClipToTrack(id, clip);
        }

        // Plugins: restored as skeletons - the VST3 instances are created by
        // the message thread one at a time after the load returns (see
        // processNextPendingPlugin), so opening a project whose plugins take
        // seconds to instantiate never freezes the UI. The saved parameters
        // and state travel with the skeleton entry; fillPluginSkeleton
        // restores them onto the instance. Undo/redo restores skip the
        // deferred path: the pooled live instance (restoreStateXml) fills
        // the skeleton right away, so the plugin chain stays intact.
        for (const auto& pluginNode : trackNode)
        {
            if (!pluginNode.hasType(pluginTag))
                continue;

            const auto pluginId = pluginNode.getProperty("id", "").toString();
            if (pluginId.isEmpty())
                continue;

            const bool isPost = pluginNode.getProperty("chain", "pre").toString() == "post";

            std::vector<std::pair<int, float>> savedParams;
            for (const auto& paramNode : pluginNode)
            {
                if (!paramNode.hasType(parameterTag))
                    continue;
                savedParams.emplace_back(
                    static_cast<int>(paramNode.getProperty("index", 0)),
                    static_cast<float>(paramNode.getProperty("value", 0.0)));
            }

            juce::MemoryBlock savedState;
            const auto stateNode = pluginNode.getChildWithName(stateTag);
            if (stateNode.isValid())
            {
                juce::MemoryOutputStream decoded;
                if (juce::Base64::convertFromBase64(decoded,
                        stateNode.getProperty("data", "").toString()))
                    savedState = decoded.getMemoryBlock();
            }

            const int index = isPost
                ? engine.addPostFaderPluginSkeletonToTrack(id, pluginId, savedParams, savedState)
                : engine.addPluginSkeletonToTrack(id, pluginId, savedParams, savedState);
            if (index < 0)
            {
                MIXO_LOG("project: plugin skeleton failed on load, skipped: " << pluginId);
                continue;
            }

            const bool bypassed = static_cast<int>(pluginNode.getProperty("bypassed", 0)) != 0;
            if (isPost)
                engine.setPostFaderPluginBypass(id, index, bypassed);
            else
                engine.setPluginBypass(id, index, bypassed);

            // Undo/redo fast restore: re-fill the skeleton with the pooled
            // live instance instead of re-creating the plugin (VST3 creation
            // is slow and popped the "Loading Plugins" dialog on every
            // undo). fillPluginSkeletonOnTrack applies the snapshot's saved
            // params/state onto the reused instance, rebuilds the graph and
            // clears the loading flag — the same end state the deferred
            // instantiation produces.
            std::unique_ptr<juce::AudioProcessor> pooled;
            if (pool != nullptr)
            {
                for (auto& p : pool->plugins)
                {
                    if (p.instance != nullptr && p.trackId == id
                        && p.postFader == isPost && p.pluginId == pluginId)
                    {
                        pooled = std::move(p.instance);
                        break;
                    }
                }
            }
            if (pooled != nullptr)
            {
                engine.fillPluginSkeletonOnTrack(id, isPost, pluginId, std::move(pooled));
            }
            else
            {
                // The 30 Hz scan pops this queue on the message thread while
                // applyProjectTree is still running (project.load on an RPC
                // thread) - same lock discipline as importQueue.
                const juce::ScopedLock lock(pendingPluginsLock);
                pendingPlugins.push_back({id, isPost, pluginId});
            }
        }

        // Automation
        for (const auto& autoNode : trackNode)
        {
            if (!autoNode.hasType(automationTag))
                continue;

            const auto paramId = autoNode.getProperty("paramId", "volume").toString();
            for (const auto& pointNode : autoNode)
            {
                if (!pointNode.hasType(pointTag))
                    continue;
                engine.getAutomation().setPoint(
                    id, paramId,
                    static_cast<double>(pointNode.getProperty("time", 0.0)),
                    static_cast<float>(pointNode.getProperty("value", 0.0)));
            }
        }
    }

    // Second pass: restore sends. They are wired after ALL tracks exist,
    // because a send destination must be an existing group track.
    for (const auto& trackNode : tree)
    {
        if (!trackNode.hasType(trackTag))
            continue;

        const int id = static_cast<int>(trackNode.getProperty("id", -1));
        for (const auto& sendNode : trackNode)
        {
            if (!sendNode.hasType(sendTag))
                continue;

            const int target = static_cast<int>(sendNode.getProperty("target", -1));
            const int index = engine.addSendToTrack(id, target);
            if (index < 0)
            {
                MIXO_LOG("project: send skipped (track " << id << " -> " << target << ")");
                continue;
            }
            // Restore the per-send level/pan/mute (old projects default to
            // volume 1.0 / pan centre / unmuted via getProperty defaults).
            if (auto* restored = engine.getTrack(id))
            {
                restored->setSendVolume(index, static_cast<float>(
                    sendNode.getProperty("volume", 1.0)));
                restored->setSendPan(index, static_cast<float>(
                    sendNode.getProperty("pan", 0.0)));
                restored->setSendMute(index, static_cast<int>(
                    sendNode.getProperty("muted", 0)) != 0);
            }
        }
    }

    // Final graph rebuild so the restored output routing takes effect.
    engine.requestGraphRebuild();
    const auto t1 = juce::Time::getMillisecondCounter();

    MIXO_LOG("project: applyProjectTree " << (int) (t1 - t0)
             << " ms (reset+tracks " << (int) (tracksEnd - t0)
             << ", configure+clips+skeletons " << (int) (t1 - tracksEnd) << ")");
    return juce::Result::ok();
}
