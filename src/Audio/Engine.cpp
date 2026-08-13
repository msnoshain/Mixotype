// The central audio engine: owns the AudioProcessorGraph and drives
// processing from the audio device callback. This file holds the runtime
// core - lifecycle, transport state, the lock-free command queue, the audio
// callback, offline rendering, deferred destruction and automation
// application. Track/plugin/clip management lives in EngineTrackManagement.cpp
// and graph construction in EngineGraph.cpp.
#include "Engine.h"
#include "../ControlAPI/AudioMonitor.h"
#include "../Utils/AppLogger.h"

Engine::Engine() = default;

Engine::~Engine()
{
    shutdown();

    delete controlTrackArray;
    for (auto* arr : retiredTrackArrays)
        delete arr;
    if (audioTrackArray.load() != nullptr && audioTrackArray.load() != controlTrackArray)
        delete audioTrackArray.load();
}

void Engine::initialise(juce::AudioDeviceManager& dm)
{
    deviceManager = &dm;
    dm.addAudioCallback(this);

    // The master bus is a group-type Track: a summing destination for every
    // track routed to -1, whose signal runs through its own pre-fader
    // plugins / fader / post-fader plugins and straight to the output device.
    // It is created once here and survives clearAllTracks() / project loads.
    {
        const juce::ScopedLock lock(engineLock);
        auto master = std::make_unique<Track>(masterTrackId, Track::Type::Group);
        master->setName("Master");
        master->setSoloReference(&anySoloActive);
        master->prepareToPlay(sampleRate, blockSize);
        tracks.push_back(std::move(master));
    }

    // Default config; audioDeviceAboutToStart will override with the real
    // device settings once a device is running.
    graph.setPlayConfigDetails(2, 2, sampleRate, blockSize);
    graph.prepareToPlay(sampleRate, blockSize);
    rebuildGraph();

    startTimer(100);
    MIXO_LOG("engine: initialised");
}

void Engine::shutdown()
{
    stopTimer();

    if (deviceManager != nullptr)
    {
        deviceManager->removeAudioCallback(this);
        deviceManager = nullptr;
    }

    graph.clear();
    outputNode = nullptr;
    tracks.clear();
    graveyard.clear();
    controlTrackArray->tracks.clear();
    controlTrackArray->automationSnapshots.clear();
    MIXO_LOG("engine: shutdown");
}

//==============================================================================
// Transport

void Engine::setMasterVolume(float volume)
{
    // Up to 2.0 (+6 dB) so the fader can boost, not just attenuate. Applied
    // by the master track's TrackBaseNode (smoothing lives in dsp::Gain).
    if (auto* master = getTrack(masterTrackId))
        master->setVolume(volume);
}

float Engine::getMasterVolume() const
{
    auto* master = const_cast<Engine*>(this)->getTrack(masterTrackId);
    return master != nullptr ? master->getVolume() : 1.0f;
}

void Engine::setMasterMute(bool muted)
{
    if (auto* master = getTrack(masterTrackId))
        master->setMute(muted);
}

bool Engine::isMasterMuted() const
{
    auto* master = const_cast<Engine*>(this)->getTrack(masterTrackId);
    return master != nullptr && master->isMuted();
}

void Engine::setMasterSolo(bool soloed)
{
    if (auto* master = getTrack(masterTrackId))
        master->setSolo(soloed);
}

bool Engine::isMasterSoloed() const
{
    auto* master = const_cast<Engine*>(this)->getTrack(masterTrackId);
    return master != nullptr && master->isSoloed();
}

void Engine::setMasterPan(float pan)
{
    if (auto* master = getTrack(masterTrackId))
        master->setPan(pan);
}

float Engine::getMasterPan() const
{
    auto* master = const_cast<Engine*>(this)->getTrack(masterTrackId);
    return master != nullptr ? master->getPan() : 0.0f;
}

void Engine::play()
{
    if (rendering.load())
        return; // don't start playback while an offline render is running
    playing.store(true);
    MIXO_LOG("transport: play");
}
void Engine::stop()
{
    playing.store(false);
    position.store(0);
    MIXO_LOG("transport: stop");
}
void Engine::pause() { playing.store(false); MIXO_LOG("transport: pause"); }

void Engine::setPosition(juce::int64 samplePosition)
{
    position.store(juce::jmax<juce::int64>(0, samplePosition));
}

void Engine::setBPM(double newBpm) { bpm.store(newBpm); }

void Engine::setLoopEnabled(bool enabled) { loopEnabled.store(enabled); }

void Engine::setLoopRegion(juce::int64 startSample, juce::int64 endSample)
{
    const juce::int64 start = juce::jmax<juce::int64>(0, startSample);
    const juce::int64 end = juce::jmax(start + 1, endSample);
    loopStart.store(start);
    loopEnd.store(end);
}

void Engine::setTimeSignature(int numerator, int denominator)
{
    const int num = juce::jlimit(1, 32, numerator);
    const int den = juce::jlimit(1, 32, denominator);
    timeSigNum.store(num);
    timeSigDen.store(den);
}

int Engine::getLatencySamples() const
{
    int latency = graph.getLatencySamples();
    if (audioDevice != nullptr)
        latency += audioDevice->getOutputLatencyInSamples();
    return latency;
}

//==============================================================================
// Command queue

bool Engine::enqueueCommand(AudioCommand&& cmd)
{
    if (commandQueue.push(std::move(cmd)))
        return true;

    MIXO_LOG("engine: WARNING audio command queue full - command dropped");
    return false;
}

void Engine::drainCommandQueue()
{
    if (hasPendingCommand)
    {
        if (applyCommand(pendingCommand))
            hasPendingCommand = false;
        else
            return; // spin lock contended; try again next block
    }

    AudioCommand cmd;
    while (commandQueue.pop(cmd))
    {
        if (!applyCommand(cmd))
        {
            pendingCommand = std::move(cmd);
            hasPendingCommand = true;
            return;
        }
    }
}

bool Engine::applyCommand(const AudioCommand& cmd)
{
    switch (cmd.type)
    {
        case AudioCommand::Type::automationClear:
            // Deleting a curve settles the parameter at the curve's first
            // point before the erase: both happen in the same drain pass, so
            // updateAutomation later in this block sees no curve and cannot
            // overwrite the settled value (a message-thread-side settle would
            // race the still-active curve).
            settleAutomationParam(cmd.trackId, cmd.paramId);
            return automation.applyCommand(cmd);

        case AudioCommand::Type::automationSetPoint:
        case AudioCommand::Type::automationRemovePoint:
        case AudioCommand::Type::automationClearTrack:
        case AudioCommand::Type::automationRemovePluginCurves:
        case AudioCommand::Type::automationRemovePostFaderPluginCurves:
        case AudioCommand::Type::automationRemoveSendCurves:
        case AudioCommand::Type::automationSwapPluginCurves:
        case AudioCommand::Type::automationSwapPostFaderPluginCurves:
            return automation.applyCommand(cmd);

        default:
            return true;
    }
}

//==============================================================================
// Offline render

juce::Result Engine::renderToFile(const juce::File& file, juce::int64 numSamples,
                                  const std::function<bool(double)>& progress)
{
    if (playing.load())
        return juce::Result::fail("Stop transport before rendering");
    if (audioRealTimeCapture.load(std::memory_order_relaxed) != nullptr)
        return juce::Result::fail("An export is already running");

    const double rate = sampleRate.load() > 0 ? sampleRate.load() : 44100.0;
    const int numChannels = juce::jmax(1, juce::jmax(graph.getTotalNumInputChannels(),
                                                     graph.getTotalNumOutputChannels()));
    const int renderBlockSize = juce::jmax(64, blockSize);

    std::unique_ptr<juce::AudioFormatWriter> writer(createFloat32WavWriter(file, rate, numChannels));
    if (writer == nullptr)
        return juce::Result::fail("Cannot create output file: " + file.getFullPathName());

    rendering.store(true);
    MIXO_LOG("engine: render start -> " << file.getFullPathName() << " (" << numSamples << " samples)");

    juce::AudioBuffer<float> renderBuffer(numChannels, renderBlockSize);
    juce::MidiBuffer midiMessages;

    juce::int64 rendered = 0;
    while (rendered < numSamples)
    {
        const int n = static_cast<int>(juce::jmin<juce::int64>(renderBlockSize, numSamples - rendered));
        renderBuffer.clear();
        midiMessages.clear();

        updateAutomation();
        graph.processBlock(renderBuffer, midiMessages);

        if (!writer->writeFromFloatArrays(renderBuffer.getArrayOfReadPointers(), numChannels, n))
        {
            rendering.store(false);
            return juce::Result::fail("Failed to write audio data");
        }

        position.fetch_add(n);
        rendered += n;

        // The callback returns false to abort (e.g. a user-cancelled export);
        // the partial file is left for the caller to clean up.
        if (progress != nullptr && !progress(rendered / (double) numSamples))
        {
            rendering.store(false);
            return juce::Result::fail("Export cancelled");
        }
    }

    rendering.store(false);
    MIXO_LOG("engine: render finished (" << rendered << " samples)");
    return juce::Result::ok();
}

std::unique_ptr<juce::AudioFormatWriter> Engine::createFloat32WavWriter(
    const juce::File& file, double rate, int numChannels)
{
    // Remove a stale render (e.g. from a crashed previous export) first:
    // JUCE 9's createOutputStream opens in append mode (Agents.md §6.5).
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return nullptr;
    juce::WavAudioFormat wavFormat;
    return std::unique_ptr<juce::AudioFormatWriter>(
        wavFormat.createWriterFor(stream.release(), rate, numChannels, 32, {}, 0));
}

void Engine::writeRealTimeCaptureBlock(RealTimeExportCapture& capture,
                                       const juce::AudioBuffer<float>& buffer, int n)
{
    // Same interleave layout as the audio monitor: sample-major [L,R,L,R,...].
    // The scratch holds maxBlockSize frames; a bigger block (device restart
    // while exporting) cannot be recorded — flag the capture so the export
    // thread aborts instead of writing a corrupted file.
    const size_t numFrames = (size_t) n * (size_t) capture.numChannels;
    if (numFrames > capture.interleaved.size())
    {
        capture.overflow.store(true, std::memory_order_relaxed);
        return;
    }
    auto* dst = capture.interleaved.data();
    for (int s = 0; s < n; ++s)
        for (int ch = 0; ch < capture.numChannels; ++ch)
            dst[(size_t) s * (size_t) capture.numChannels + (size_t) ch]
                = buffer.getReadPointer(ch)[s];
    if (capture.ring.write(dst, numFrames) < numFrames)
        capture.overflow.store(true, std::memory_order_relaxed);
}

// Real-time render: play the project through the device while recording the
// master output. The audio callback pushes each block into the capture ring
// (audio-thread zero-I/O, see writeRealTimeCaptureBlock); this thread drains
// the ring to the WAV file and keeps up in real time. The transport stops
// exactly at the export end (the callback trims the final block), and a
// starved ring — stopped transport or device — aborts with a clear error
// instead of hanging.
juce::Result Engine::renderToFileRealTime(const juce::File& file, juce::int64 numSamples,
                                          bool muteOutput,
                                          const std::function<bool(double)>& progress)
{
    if (playing.load())
        return juce::Result::fail("Stop transport before rendering");
    if (rendering.load() || audioRealTimeCapture.load(std::memory_order_relaxed) != nullptr)
        return juce::Result::fail("An export is already running");
    if (audioDevice == nullptr)
        return juce::Result::fail("No audio device is running; cannot export in real time");

    const double rate = sampleRate.load() > 0 ? sampleRate.load() : 44100.0;
    const int numChannels = juce::jmax(1, juce::jmax(graph.getTotalNumInputChannels(),
                                                     graph.getTotalNumOutputChannels()));

    std::unique_ptr<juce::AudioFormatWriter> writer(createFloat32WavWriter(file, rate, numChannels));
    if (writer == nullptr)
        return juce::Result::fail("Cannot create output file: " + file.getFullPathName());

    // Publish the capture before playback starts: the callback writes into it
    // from the first block on.
    realTimeExportCapture = std::make_unique<RealTimeExportCapture>(numChannels, rate, blockSize);
    auto* capture = realTimeExportCapture.get();
    realTimeExportEnd.store(position.load(std::memory_order_relaxed) + numSamples,
                            std::memory_order_relaxed);
    realTimeExportMute.store(muteOutput, std::memory_order_relaxed);
    realTimeExportCancel.store(false, std::memory_order_relaxed);
    audioRealTimeCapture.store(capture, std::memory_order_release);

    MIXO_LOG("engine: real-time export start -> " << file.getFullPathName()
             << " (" << numSamples << " samples, " << (muteOutput ? "muted" : "audible") << ")");
    play(); // audible unless muted; the loop region does not wrap while exporting

    const int chunkFrames = 4096;
    juce::AudioBuffer<float> planar(numChannels, chunkFrames);
    std::vector<float> interleaved((size_t) numChannels * (size_t) chunkFrames);

    juce::int64 written = 0;
    bool aborted = false;
    juce::Result failure = juce::Result::ok();
    const juce::uint32 stallTimeoutMs = 3000;
    auto lastDataMs = juce::Time::getMillisecondCounter();

    while (written < numSamples)
    {
        // The callback returns false to abort (e.g. a user-cancelled export);
        // the engine cancel flag stops the transport, the partial file is
        // left for the caller to clean up.
        if (progress != nullptr && !progress((double) written / (double) numSamples))
        {
            realTimeExportCancel.store(true, std::memory_order_relaxed);
            failure = juce::Result::fail("Export cancelled");
            aborted = true;
            break;
        }
        if (capture->overflow.load(std::memory_order_relaxed))
        {
            failure = juce::Result::fail("Export aborted: the capture could not keep up");
            aborted = true;
            break;
        }

        const size_t available = capture->ring.getAvailableToRead();
        if (available > 0)
        {
            lastDataMs = juce::Time::getMillisecondCounter();
            const int frames = (int) juce::jmin(available, interleaved.size()) / numChannels;
            capture->ring.read(interleaved.data(), (size_t) frames * (size_t) numChannels);
            for (int f = 0; f < frames; ++f)
                for (int ch = 0; ch < numChannels; ++ch)
                    planar.getWritePointer(ch)[f]
                        = interleaved[(size_t) f * (size_t) numChannels + (size_t) ch];
            if (!writer->writeFromFloatArrays(planar.getArrayOfReadPointers(),
                                              numChannels, frames))
            {
                failure = juce::Result::fail("Failed to write audio data");
                aborted = true;
                break;
            }
            written += frames;
            continue;
        }

        // Nothing new to record: the ring only refills while the transport
        // runs, so a stopped transport or device starves it. Fail with a
        // clear message instead of waiting forever.
        if (juce::Time::getMillisecondCounter() - lastDataMs > stallTimeoutMs)
        {
            failure = juce::Result::fail("The transport stopped during the real-time export");
            aborted = true;
            break;
        }
        juce::Thread::sleep(2);
    }

    playing.store(false, std::memory_order_relaxed);

    // The audio thread may still be inside a block that loaded the capture
    // pointer; retire it through the block-count graveyard like every object
    // the callback references.
    audioRealTimeCapture.store(nullptr, std::memory_order_release);
    retiredRealTimeCapture = std::move(realTimeExportCapture);
    realTimeCaptureRetireAfterBlock = audioBlockCount.load(std::memory_order_relaxed) + 2;
    realTimeExportCancel.store(false, std::memory_order_relaxed);
    realTimeExportMute.store(false, std::memory_order_relaxed);

    if (aborted)
    {
        MIXO_LOG("engine: real-time export aborted (" << written << " samples)");
        return failure;
    }
    MIXO_LOG("engine: real-time export finished (" << written << " samples)");
    return juce::Result::ok();
}

//==============================================================================
// Audio device callback

void Engine::audioDeviceIOCallbackWithContext(
    const float* const* /*inputChannelData*/,
    int /*numInputChannels*/,
    float* const* outputChannelData,
    int numOutputChannels,
    int numSamples,
    const juce::AudioIODeviceCallbackContext& context)
{
    audioBlockCount.fetch_add(1, std::memory_order_relaxed);

    // Clear all device outputs first, so unused ranges stay silent.
    for (int ch = 0; ch < numOutputChannels; ++ch)
        if (outputChannelData[ch] != nullptr)
            juce::FloatVectorOperations::clear(outputChannelData[ch], numSamples);

    juce::MidiBuffer midiMessages;

    // Drain queued commands on every block, even when the transport is
    // stopped: the UI reads curves back live (getCurvePoints), so automation
    // edits made while stopped (add / drag / remove points) must land in the
    // curve map immediately instead of waiting for the next play.
    // While rendering, skip the drain: renderToFile drives updateAutomation
    // from its own thread, and a concurrent drain would race on the map.
    if (!rendering.load())
        drainCommandQueue();

    if (!rendering.load())
    {
        // The graph runs on every block, playing or paused: while paused the
        // meters keep tracking each track's real-time level (plugin self-noise
        // stays visible - UiDesign.md §8.2), so a plugin that keeps injecting
        // analog noise is still metered. The playhead-bound parts stay
        // transport-gated: automation application, clip playback
        // (TrackProcessor gates renderClips on the playing flag, so the frozen
        // playhead cannot emit a constant tone), position advance, and the
        // device output / monitor write (paused = silent speakers).
        const bool transportRunning = playing.load(std::memory_order_relaxed);

        if (transportRunning)
            updateAutomation();

        const auto graphOuts = graph.getTotalNumOutputChannels();

        // The graph writes its output into the first graphOuts channels of
        // the buffer. The graph's input channels carry no signal: the product
        // has no recording or input-monitoring feature, so the device input
        // must never reach the mix (an active input device - e.g. for the
        // Audio settings page's input meter - would otherwise leak into every
        // track). tempBuffer is pre-allocated in audioDeviceAboutToStart; we
        // only view it here (no allocation on the audio thread).
        const int samples = juce::jmin(numSamples, tempBuffer.getNumSamples());
        juce::AudioBuffer<float> buffer(tempBuffer.getArrayOfWritePointers(),
                                        tempBuffer.getNumChannels(), 0, samples);
        buffer.clear();

        graph.processBlock(buffer, midiMessages);

        if (transportRunning)
        {
            const auto prevPos = position.fetch_add(samples);
            const auto newPos = prevPos + samples;

            auto* capture = audioRealTimeCapture.load(std::memory_order_acquire);
            if (capture != nullptr)
            {
                // Real-time export: record the master output into the capture
                // ring and stop the transport exactly at the export end (the
                // final block is trimmed to the range). No loop wrap — the
                // export range is linear even with the loop enabled — and no
                // timeline-end stop: the export end always precedes it.
                if (realTimeExportCancel.load(std::memory_order_relaxed))
                    playing.store(false, std::memory_order_relaxed);

                const auto exportEnd = realTimeExportEnd.load(std::memory_order_relaxed);
                const auto recordSamples = newPos >= exportEnd
                                               ? juce::jmax<juce::int64>(0, exportEnd - prevPos)
                                               : (juce::int64) samples;
                if (recordSamples > 0)
                    writeRealTimeCaptureBlock(*capture, buffer, (int) recordSamples);
                if (newPos >= exportEnd)
                {
                    position.store(exportEnd, std::memory_order_relaxed);
                    playing.store(false, std::memory_order_relaxed);
                }
            }
            else
            {
                // Loop wrap: only an actual crossing of the loop end wraps
                // back to the start — the playhead must have been inside (or
                // before) the region, not starting beyond it. A position
                // manually placed after the loop end therefore plays through
                // untouched, instead of being yanked back to the loop start on
                // the first block. Only live playback loops; offline renders
                // do not wrap.
                if (loopEnabled.load(std::memory_order_relaxed))
                {
                    const auto loopStartVal = loopStart.load(std::memory_order_relaxed);
                    const auto loopEndVal = loopEnd.load(std::memory_order_relaxed);
                    if (loopEndVal > loopStartVal && prevPos < loopEndVal && newPos >= loopEndVal)
                        position.store(loopStartVal, std::memory_order_relaxed);
                }

                // Stop at the end of the timeline: the visible range ends at
                // the project end (duration or last clip — whichever is later)
                // plus a one-minute tail (Engine::timelineTailSeconds), so the
                // playhead must not run past it. Derived from the immutable
                // snapshot + the pushed project duration, so clip edits need
                // no sync. Never call stop() here: it resets the position and
                // logs, both forbidden on the audio thread — two atomic
                // stores suffice.
                juce::int64 timelineEnd = projectDuration.load(std::memory_order_relaxed);
                if (auto* array = audioTrackArray.load(std::memory_order_acquire))
                    for (auto* track : array->tracks)
                        if (const auto* list = track->getAudioClips())
                            for (const auto& clip : list->clips)
                                timelineEnd = juce::jmax(timelineEnd,
                                                         clip.startTime + clip.length);
                if (timelineEnd > 0)
                {
                    timelineEnd += (juce::int64) (getEffectiveSampleRate()
                                                  * timelineTailSeconds);
                    const auto pos = position.load(std::memory_order_relaxed);
                    if (pos >= timelineEnd)
                    {
                        // Freeze the playhead at the end (not reset to 0).
                        position.store(timelineEnd, std::memory_order_relaxed);
                        playing.store(false, std::memory_order_relaxed);
                    }
                }
            } // !capture (live playback)
        }

        // Publish the solo mix state before the next block: any track in solo
        // silences the rest. Solo propagates along the routing graph - a
        // soloed track keeps every group/FX track it routes into
        // effective-soloed (its own output chain stays audible), and keeps
        // the FX tracks it sends into effective-soloed too (the FX chains
        // processing its sends stay audible; group send destinations do not
        // join the solo mix). A manually soloed group keeps its whole
        // sub-tree effective-soloed (the group carries no clips; its inputs
        // are the only way to hear it). FX tracks are never manually soloed
        // (their input comes from other tracks' sends; soloing one would mute
        // its sources and silence it) - they only follow their soloed
        // sources. The master bus is skipped: it is a group-type summing
        // destination and its own solo flag is decorative (soloing it would
        // silence every input and produce silence; child tracks enforce solo
        // themselves). Published every block (not only while playing) so the
        // meters keep respecting solo changes made while paused.
        {
            bool anySolo = false;
            if (auto* array = audioTrackArray.load(std::memory_order_acquire))
            {
                // Phase 1: reset each track's effective solo to its own
                // manual flag (master is decorative and never starts one;
                // FX tracks cannot be manually soloed at all).
                for (auto* track : array->tracks)
                    track->setEffectiveSolo(track->getId() != masterTrackId
                                            && track->canBeSoloed()
                                            && track->isSoloed());

                // Phase 2: a manually soloed group activates its whole
                // sub-tree (every track routing into it).
                for (auto* group : array->tracks)
                {
                    if (group->getType() != Track::Type::Group
                        || group->getId() == masterTrackId
                        || !group->isSoloed())
                        continue;
                    for (auto* child : array->tracks)
                        if (child->getOutputTarget() == group->getId())
                            child->setEffectiveSolo(true);
                }

                // Phase 3: propagate upstream along the OUTPUT edges to a
                // fixed point - a soloed track keeps every group/FX track it
                // feeds (and their outputs, transitively) audible. Routing
                // targets are group/FX tracks by construction; the type check
                // only guards against corrupt state.
                bool changed = true;
                while (changed)
                {
                    changed = false;
                    for (auto* track : array->tracks)
                    {
                        if (!track->isEffectivelySoloed())
                            continue;
                        const int target = track->getOutputTarget();
                        if (target < 0) // -1 master / -2 <None>: sinks
                            continue;
                        for (auto* dest : array->tracks)
                        {
                            if (dest->getId() == target
                                && (dest->getType() == Track::Type::Group
                                    || dest->getType() == Track::Type::FX)
                                && !dest->isEffectivelySoloed())
                            {
                                dest->setEffectiveSolo(true);
                                changed = true;
                                break;
                            }
                        }
                    }
                }

                // Phase 4: propagate along the SEND edges - only FX
                // destinations follow (a group track receiving a send stays
                // out of the solo mix, unlike output routing targets), so an
                // FX track (reverb/compressor bus) stays audible exactly
                // while its sources are soloed, and FX chains feeding each
                // other follow transitively. The send targets come from the
                // published snapshot (the audio thread never reads Track::sends
                // under the control lock).
                changed = true;
                while (changed)
                {
                    changed = false;
                    const size_t numTracks = array->tracks.size();
                    for (size_t i = 0; i < numTracks; ++i)
                    {
                        auto* track = array->tracks[i];
                        if (!track->isEffectivelySoloed())
                            continue;
                        if (i >= array->automationSnapshots.size())
                            continue; // snapshots are built 1:1 with tracks
                        const auto& snapshot = array->automationSnapshots[i];
                        if (snapshot == nullptr)
                            continue;
                        for (const auto& send : snapshot->sendTargets)
                        {
                            if (send.targetId < 0) // -1 master: sink
                                continue;
                            for (auto* dest : array->tracks)
                            {
                                if (dest->getId() == send.targetId
                                    && dest->getType() == Track::Type::FX
                                    && !dest->isEffectivelySoloed())
                                {
                                    dest->setEffectiveSolo(true);
                                    changed = true;
                                    break;
                                }
                            }
                        }
                    }
                }

                // The global mute switch still counts manual solos only (FX
                // tracks can never set theirs).
                for (auto* track : array->tracks)
                    if (track->getId() != masterTrackId
                        && track->canBeSoloed() && track->isSoloed())
                    {
                        anySolo = true;
                        break;
                    }
            }
            anySoloActive.store(anySolo, std::memory_order_relaxed);
        }

        // Master meter levels: windowed per-channel RMS over the master bus
        // (LevelDetector), the same measurement as the per-track fader nodes -
        // the bars move smoothly instead of jumping with every transient. The
        // master bus is always stereo (a Group track), so the strip shows two
        // L/R bars.
        masterLevelDetectorL.processChannel(buffer, 0);
        masterLevelDetectorR.processChannel(buffer, 1);
        masterPeakL.store(masterLevelDetectorL.getLevel(), std::memory_order_relaxed);
        masterPeakR.store(masterLevelDetectorR.getLevel(), std::memory_order_relaxed);

        if (transportRunning)
        {
            // A muted real-time export keeps the device silent while the
            // master output is still recorded (and the monitor below still
            // receives it) — the audible and the recorded signals stay
            // identical by construction.
            const bool mutedExport = audioRealTimeCapture.load(std::memory_order_relaxed) != nullptr
                                     && realTimeExportMute.load(std::memory_order_relaxed);
            if (!mutedExport)
                for (int ch = 0; ch < juce::jmin(graphOuts, numOutputChannels); ++ch)
                    if (outputChannelData[ch] != nullptr)
                        juce::FloatVectorOperations::copy(outputChannelData[ch],
                                                          buffer.getReadPointer(ch), samples);

            // Feed the master-bus output into the shared-memory monitor if
            // enabled.
            if (auto* monitor = audioMonitor.load(std::memory_order_relaxed))
                monitor->writeAudioBlock(buffer.getArrayOfReadPointers(),
                                         juce::jmin(graphOuts, buffer.getNumChannels()), samples);
        }
    }
}

void Engine::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    const juce::ScopedLock lock(engineLock);

    audioDevice = device;
    sampleRate = device->getCurrentSampleRate();
    blockSize = device->getCurrentBufferSizeSamples();

    const auto numIns = juce::jmax(0, device->getActiveInputChannels().countNumberOfSetBits());
    const auto numOuts = juce::jmax(0, device->getActiveOutputChannels().countNumberOfSetBits());

    graph.setPlayConfigDetails(numIns, numOuts, sampleRate, blockSize);
    graph.prepareToPlay(sampleRate, blockSize);

    tempBuffer.setSize(juce::jmax(1, juce::jmax(numIns, numOuts)), blockSize);
    masterLevelDetectorL.prepare(sampleRate, blockSize);
    masterLevelDetectorR.prepare(sampleRate, blockSize);

    for (auto& track : tracks)
        track->prepareToPlay(sampleRate, blockSize);

    MIXO_LOG("audio: device started - " << (audioDevice != nullptr ? audioDevice->getName() : "?")
            << " rate " << sampleRate << " block " << blockSize
            << " ins " << numIns << " outs " << numOuts);
}

void Engine::audioDeviceStopped()
{
    MIXO_LOG("audio: device stopped");
    audioDevice = nullptr;
    graph.releaseResources();
}

//==============================================================================
// Housekeeping

void Engine::timerCallback()
{
    const juce::ScopedLock lock(engineLock);

    const auto blockCount = audioBlockCount.load(std::memory_order_relaxed);

    if (!graveyard.empty() && blockCount >= graveyardClearAfterBlock.load(std::memory_order_relaxed))
        graveyard.clear();

    if (!pluginGraveyard.empty()
        && blockCount >= pluginGraveyardClearAfterBlock.load(std::memory_order_relaxed))
        pluginGraveyard.clear();

    if (!retiredTrackArrays.empty() && blockCount >= trackArrayRetireAfterBlock)
    {
        for (auto* arr : retiredTrackArrays)
            delete arr;
        retiredTrackArrays.clear();
    }

    if (retiredRealTimeCapture != nullptr
        && blockCount >= realTimeCaptureRetireAfterBlock.load(std::memory_order_relaxed))
        retiredRealTimeCapture.reset();

    for (auto& track : tracks)
        track->flushRetired(blockCount);

    // Plugins may report or change their latency after the graph was built
    // (VST3 kLatencyChanged, latency appearing after the first process call);
    // the graph's delay compensation is rebuilt only on topology changes, so
    // sweep each tick and rebuild when a latency differs from the last build.
    // Skipped while rendering: an offline render must not swap the graph
    // (fresh delay lines) under its own thread.
    if (!rendering.load())
        checkPluginLatencyChanges();
}

void Engine::updateAutomation()
{
    const auto currentPos = position.load();

    // Iterate the immutable snapshot, never the live vector (the audio thread
    // must not touch data structures mutated on control threads). The snapshot
    // carries the plugin/send automation targets, built by rebuildGraph.
    //
    // Empty curves are skipped: a curve that exists but has no points (e.g.
    // after clear, or after removing its last point) must not force the
    // parameter to interpolate()'s 0.0 default.
    TrackArray* array = audioTrackArray.load(std::memory_order_acquire);
    if (array == nullptr)
        return;

    const int numTracks = static_cast<int>(array->tracks.size());
    for (int i = 0; i < numTracks; ++i)
    {
        auto* track = array->tracks[i];
        const int trackId = track->getId();

        // Track-level params (atomics). Volume automation interpolates in the
        // dB-position space of the envelope editor's y-axis (curve value
        // 0.5 = 0 dB unity, 1.0 = +6 dB) and returns the linear gain for
        // Track::setVolume's [0..2] range directly, so playback follows the
        // straight envelope segments drawn on screen. Other params below
        // interpolate linearly in value space.
        if (const auto* curve = automation.findCurve(trackId, "volume"))
            if (curve->getNumPoints() > 0)
                track->setVolume(curve->getGainValueAtTime(static_cast<double>(currentPos)));

        // Pan curves are normalised 0..1 and map onto the pan range -1..1
        // with 0.5 = centre (ControlAPI contract); the fader's own range is
        // already -1..1, so a curve value must be remapped before setPan.
        if (const auto* curve = automation.findCurve(trackId, "pan"))
            if (curve->getNumPoints() > 0)
                track->setPan(static_cast<float>(curve->getValueAtTime(static_cast<double>(currentPos))
                                                 * 2.0 - 1.0));

        if (const auto* curve = automation.findCurve(trackId, "mute"))
            if (curve->getNumPoints() > 0)
                track->setMute(curve->getValueAtTime(static_cast<double>(currentPos)) >= 0.5f);

        // Plugin / send params (from the graph-build snapshot).
        if (i < static_cast<int>(array->automationSnapshots.size()))
        {
            const auto& snapshot = array->automationSnapshots[i];
            if (snapshot == nullptr)
                continue;

            for (const auto& target : snapshot->pluginTargets)
            {
                if (const auto* curve = automation.findCurve(trackId, target.paramId))
                    if (curve->getNumPoints() > 0)
                        target.param->setValue(curve->getValueAtTime(static_cast<double>(currentPos)));
            }

            for (const auto& target : snapshot->postFaderPluginTargets)
            {
                if (const auto* curve = automation.findCurve(trackId, target.paramId))
                    if (curve->getNumPoints() > 0)
                        target.param->setValue(curve->getValueAtTime(static_cast<double>(currentPos)));
            }

            for (const auto& target : snapshot->sendTargets)
            {
                // Send volume shares the track-volume semantics: same dB
                // y-axis in the editor, same dB-position interpolation, and
                // the same gain scale (curve value 0.5 = 0 dB → gain 1.0).
                if (const auto* curve = automation.findCurve(trackId, target.volumeParamId))
                    if (curve->getNumPoints() > 0)
                        target.volume->store(curve->getGainValueAtTime(static_cast<double>(currentPos)),
                                             std::memory_order_relaxed);

                // Send pan shares the track-pan semantics: curve values are
                // normalised 0..1 with 0.5 = centre, mapped onto -1..1.
                if (const auto* curve = automation.findCurve(trackId, target.panParamId))
                    if (curve->getNumPoints() > 0)
                        target.pan->store(static_cast<float>(
                                              curve->getValueAtTime(static_cast<double>(currentPos))
                                              * 2.0 - 1.0),
                                          std::memory_order_relaxed);

                if (const auto* curve = automation.findCurve(trackId, target.muteParamId))
                    if (curve->getNumPoints() > 0)
                        target.muted->store(curve->getValueAtTime(static_cast<double>(currentPos)) >= 0.5f,
                                            std::memory_order_relaxed);
            }
        }
    }
}

//==============================================================================
// Automation settle (automationClear)

// Called from applyCommand (audio thread) when an automationClear lands:
// writes the curve's first-point value into the parameter target before the
// curve is erased, so deleting a curve leaves the parameter at the value the
// curve started at. Mirrors updateAutomation's target resolution (track
// atomics, snapshot plugin params / send atoms) and the same value mappings,
// so it stays lock-free and allocation-free on the audio thread. Points are
// time-sorted (AutomationCurve::addPoint), so index 0 is the first point.
void Engine::settleAutomationParam(int trackId, const juce::String& paramId)
{
    const auto* curve = automation.findCurve(trackId, paramId);
    if (curve == nullptr || curve->getNumPoints() == 0)
        return; // nothing to settle: an empty curve never touched the parameter

    const float v = curve->getPoint(0).value;

    auto* array = audioTrackArray.load(std::memory_order_acquire);
    if (array == nullptr)
        return;

    for (size_t i = 0; i < array->tracks.size(); ++i)
    {
        auto* track = array->tracks[i];
        if (track->getId() != trackId)
            continue;

        // Track params: curve value -> native range (the updateAutomation
        // mapping: volume 0.5 = 0 dB = gain 1.0, pan 0.5 = centre).
        if (paramId == "volume")
        {
            track->setVolume(v * 2.0f);
            return;
        }
        if (paramId == "pan")
        {
            track->setPan(v * 2.0f - 1.0f);
            return;
        }
        if (paramId == "mute")
        {
            track->setMute(v >= 0.5f);
            return;
        }

        // Plugin / send params resolve through the published snapshot (the
        // same one updateAutomation uses per block).
        if (i >= array->automationSnapshots.size())
            return;
        const auto& snapshot = array->automationSnapshots[i];
        if (snapshot == nullptr)
            return;

        if (paramId.startsWith("plugin:") || paramId.startsWith("postfader:"))
        {
            const auto& targets = paramId.startsWith("postfader:")
                                      ? snapshot->postFaderPluginTargets
                                      : snapshot->pluginTargets;
            for (const auto& target : targets)
                if (target.paramId == paramId)
                {
                    target.param->setValue(v); // normalized 0..1
                    return;
                }
            return;
        }

        if (paramId.startsWith("send:"))
        {
            for (const auto& target : snapshot->sendTargets)
            {
                if (paramId == target.volumeParamId)
                {
                    target.volume->store(v * 2.0f, std::memory_order_relaxed);
                    return;
                }
                if (paramId == target.panParamId)
                {
                    target.pan->store(v * 2.0f - 1.0f, std::memory_order_relaxed);
                    return;
                }
                if (paramId == target.muteParamId)
                {
                    target.muted->store(v >= 0.5f, std::memory_order_relaxed);
                    return;
                }
            }
            return;
        }
        return; // unknown paramId: nothing to settle
    }
}

//==============================================================================
// Automation display names (moved here from the UI layer so the RPC methods
// in src/ControlAPI can use them without depending on UI headers)

juce::String automationParamDisplayName(Engine& engine, Track& track,
                                        const juce::String& paramId)
{
    if (paramId == "volume") return "Volume";
    if (paramId == "pan")    return "Pan";
    if (paramId == "mute")   return "Mute";

    if (paramId.startsWith("plugin:") || paramId.startsWith("postfader:"))
    {
        const bool isPost = paramId.startsWith("postfader:");
        const auto parts = juce::StringArray::fromTokens(paramId, ":", "");
        if (parts.size() >= 3)
        {
            const int pluginIndex = parts[1].getIntValue();
            const int paramIndex = parts[2].getIntValue();
            auto* plugin = isPost ? track.getPostFaderPlugin(pluginIndex)
                                  : track.getPlugin(pluginIndex);
            if (plugin != nullptr)
            {
                const auto& parameters = plugin->getParameters();
                if (paramIndex >= 0 && paramIndex < parameters.size())
                    return plugin->getName() + " - " + parameters[paramIndex]->getName(40);
            }
        }
        return paramId;
    }

    if (paramId.startsWith("send:"))
    {
        const auto parts = juce::StringArray::fromTokens(paramId, ":", "");
        if (parts.size() >= 3)
        {
            const int sendIndex = parts[1].getIntValue();
            const auto views = track.getSendEntryViews();
            if (sendIndex >= 0 && sendIndex < (int) views.size())
            {
                const int target = views[sendIndex].targetId;
                juce::String targetName;
                if (target == -1)
                    targetName = "Master";
                else if (auto* targetTrack = engine.getTrack(target))
                    targetName = targetTrack->getName();
                else
                    targetName = "?";

                // Suffix by the param kind: Volume / Pan / Mute.
                juce::String suffix;
                if (parts[2] == "volume")
                    suffix = " Volume";
                else if (parts[2] == "pan")
                    suffix = " Pan";
                else
                    suffix = " Mute";

                return "Send " + juce::String(sendIndex + 1) + " (" + targetName + ")" + suffix;
            }
        }
        return paramId;
    }

    return paramId;
}

float automationParamCurrentValue(Track& track, const juce::String& paramId)
{
    // Track params: convert from the fader's native ranges to curve space.
    // Volume is a linear gain 0..2 (curve value 0.5 = 0 dB = gain 1.0, see
    // Engine::updateAutomation), pan -1..1 maps onto 0..1 with 0.5 = centre.
    if (paramId == "volume")
        return track.getVolume() * 0.5f;
    if (paramId == "pan")
        return (track.getPan() + 1.0f) * 0.5f;
    if (paramId == "mute")
        return track.isMuted() ? 1.0f : 0.0f;

    if (paramId.startsWith("plugin:") || paramId.startsWith("postfader:"))
    {
        const bool isPost = paramId.startsWith("postfader:");
        const auto parts = juce::StringArray::fromTokens(paramId, ":", "");
        if (parts.size() >= 3)
        {
            const int pluginIndex = parts[1].getIntValue();
            const int paramIndex = parts[2].getIntValue();
            auto* plugin = isPost ? track.getPostFaderPlugin(pluginIndex)
                                  : track.getPlugin(pluginIndex);
            if (plugin != nullptr)
            {
                const auto& parameters = plugin->getParameters();
                if (paramIndex >= 0 && paramIndex < parameters.size())
                    return parameters[paramIndex]->getValue();
            }
        }
        return 0.5f;
    }

    if (paramId.startsWith("send:"))
    {
        const auto parts = juce::StringArray::fromTokens(paramId, ":", "");
        if (parts.size() >= 3)
        {
            const int sendIndex = parts[1].getIntValue();
            const juce::String suffix = parts[2];
            if (suffix == "volume")
                return track.getSendVolume(sendIndex) * 0.5f;
            if (suffix == "pan")
                return (track.getSendPan(sendIndex) + 1.0f) * 0.5f;
            if (suffix == "mute")
                return track.isSendMuted(sendIndex) ? 1.0f : 0.0f;
        }
    }
    return 0.5f;
}
