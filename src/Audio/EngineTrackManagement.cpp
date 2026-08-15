// Engine's control-thread API for the track model: adding/removing tracks,
// output routing, sends, plugin chains and clips. Every mutation takes the
// engine lock, then triggers a graph rebuild on the message thread via
// runTopologyUpdate (never while holding the lock). The graph construction
// itself lives in EngineGraph.cpp; the audio callback in Engine.cpp.
#include "Engine.h"
#include "../Utils/AppLogger.h"
#include "../Utils/TrackColor.h"

namespace
{
    // A track that other tracks can route audio into: a group track (summing
    // destination) or an FX track (send destination). Both exist purely as
    // routing targets - they never carry clips. Master is handled by its
    // sentinel id (-1) before any track lookup.
    bool isRoutingDestination(const Track* target)
    {
        const auto type = target->getType();
        return type == Track::Type::Group || type == Track::Type::FX;
    }
}

//==============================================================================
// Track management

Track* Engine::addTrack(Track::Type type, int insertAfterId)
{
    return addTrack(type, nextTrackId++, insertAfterId);
}

Track* Engine::addTrack(Track::Type type, int explicitId, int insertAfterId)
{
    Track* ptr = nullptr;
    {
        const juce::ScopedLock lock(engineLock);
        ptr = createTrackLocked(type, explicitId, insertAfterId);
    }

    // Topology update must run on the message thread (graph requirement) and
    // must not be called while holding the engine lock.
    runTopologyUpdate([this] { rebuildGraph(); });
    return ptr;
}

std::vector<Track*> Engine::addTracks(int count, Track::Type type)
{
    std::vector<Track*> created;
    created.reserve(count);
    {
        const juce::ScopedLock lock(engineLock);
        for (int i = 0; i < count; ++i)
            created.push_back(createTrackLocked(type, nextTrackId, -1));
    }
    runTopologyUpdate([this] { rebuildGraph(); });
    return created;
}

std::vector<Track*> Engine::addTracksWithIds(const std::vector<std::pair<int, Track::Type>>& specs)
{
    std::vector<Track*> created;
    created.reserve(specs.size());
    {
        const juce::ScopedLock lock(engineLock);
        for (const auto& spec : specs)
        {
            bool exists = false;
            for (const auto& t : tracks)
                if (t->getId() == spec.first)
                {
                    exists = true;
                    break;
                }
            if (!exists)
                created.push_back(createTrackLocked(spec.second, spec.first, -1));
        }
    }
    if (!created.empty())
        runTopologyUpdate([this] { rebuildGraph(); });
    return created;
}

Track* Engine::createTrackLocked(Track::Type type, int explicitId, int insertAfterId)
{
    auto track = std::make_unique<Track>(explicitId, type);
    track->setSoloReference(&anySoloActive);
    track->prepareToPlay(sampleRate, blockSize);

    // A random colour from the preset palette for every new track (the user
    // can change it via the colour picker); the Track default blue is only
    // a fallback. Project loads overwrite this with the saved colour right
    // after addTrack.
    const auto palette = TrackColor::getPresetPalette();
    track->setColor(palette[juce::Random::getSystemRandom().nextInt(palette.size())]);

    Track* ptr = track.get();

    // The track list rows, lanes and mixer strips all follow the vector
    // order, so "below the current track" is one position after the anchor
    // track in `tracks`. A missing anchor (or none given - the master bus
    // id -1 also lands here, it is never a valid anchor) appends at the end.
    auto insertIt = tracks.end();
    if (insertAfterId >= 0)
        for (auto search = tracks.begin(); search != tracks.end(); ++search)
            if ((*search)->getId() == insertAfterId)
            {
                insertIt = search + 1;
                break;
            }
    tracks.insert(insertIt, std::move(track));

    if (explicitId >= nextTrackId)
        nextTrackId = explicitId + 1;
    MIXO_LOG("engine: track " << explicitId << " added (" << tracks.size() << " total)");
    return ptr;
}

void Engine::removeTrack(int trackId)
{
    if (trackId == masterTrackId)
        return; // the master bus is permanent

    bool found = false;
    {
        const juce::ScopedLock lock(engineLock);

        // Any track routed into the removed track falls back to master, and
        // sends pointing at it are dropped, so no dangling routing references
        // survive the rebuild.
        const auto blockCount = audioBlockCount.load(std::memory_order_relaxed);
        for (auto& t : tracks)
        {
            if (t->getOutputTarget() == trackId)
                t->setOutputTarget(-1);

            // Automation closure for every send that pointed at the removed
            // track (same cleanup as removeSendFromTrack): the "send:<i>:"
            // curves must follow the collapsed list. Largest index first, so
            // each renumbering step leaves the lower indexes untouched.
            const auto sendTargets = t->getSendTargets();
            for (int i = (int) sendTargets.size() - 1; i >= 0; --i)
            {
                if (sendTargets[i] != trackId)
                    continue;
                t->pruneAutomationParams("send", i);
                AudioCommand cmd;
                cmd.type = AudioCommand::Type::automationRemoveSendCurves;
                cmd.trackId = t->getId();
                cmd.index = i;
                enqueueCommand(std::move(cmd));
            }

            t->removeSendsTo(trackId, blockCount);
        }

        for (auto it = tracks.begin(); it != tracks.end(); ++it)
        {
            if ((*it)->getId() == trackId)
            {
                // Remove from the live vector and defer the actual destruction
                // until the audio thread has switched to the rebuilt graph
                // (the fresh track snapshot is published by rebuildGraph).
                graveyard.emplace_back(std::move(*it));
                tracks.erase(it);
                graveyardClearAfterBlock.store(audioBlockCount.load(std::memory_order_relaxed) + 2,
                                               std::memory_order_relaxed);
                MIXO_LOG("engine: track " << trackId << " removed");
                found = true;
                break;
            }
        }
    }

    if (found)
    {
        // Drop every automation curve of the removed track (applied on the
        // audio thread via the command queue, so this is safe while playing).
        AudioCommand cmd;
        cmd.type = AudioCommand::Type::automationClearTrack;
        cmd.trackId = trackId;
        enqueueCommand(std::move(cmd));

        runTopologyUpdate([this] { rebuildGraph(); }); // graph no longer references it
    }
}

bool Engine::moveTrack(int trackId, int newIndex)
{
    {
        const juce::ScopedLock lock(engineLock);

        // Locate the track in the USER track order (the master bus is
        // skipped — it has a fixed position and is never reordered).
        int userIndex = -1;
        int userCount = 0;
        auto it = tracks.end();
        for (auto search = tracks.begin(); search != tracks.end(); ++search)
        {
            if ((*search)->getId() == masterTrackId)
                continue;
            if ((*search)->getId() == trackId)
            {
                it = search;
                userIndex = userCount;
            }
            ++userCount;
        }
        if (it == tracks.end())
            return false; // no such user track (or the master bus)
        newIndex = juce::jlimit(0, userCount - 1, newIndex);
        if (newIndex == userIndex)
            return false; // no-op: already at that position

        // Re-insert the track so it becomes the (newIndex)-th user track.
        // The Track itself must survive: the audio thread's current snapshot
        // still references it, so the unique_ptr is moved out and back in,
        // never destroyed (unlike removeTrack's graveyard hand-off).
        std::unique_ptr<Track> moved = std::move(*it);
        tracks.erase(it);

        auto insertIt = tracks.end();
        int seen = 0;
        for (auto search = tracks.begin(); search != tracks.end(); ++search)
        {
            if ((*search)->getId() == masterTrackId)
                continue;
            if (seen == newIndex)
            {
                insertIt = search;
                break;
            }
            ++seen;
        }
        tracks.insert(insertIt, std::move(moved));
        MIXO_LOG("engine: track " << trackId << " moved to user index " << newIndex);
    }

    // Publish the new order (lanes/rows/strips rebuild on the next tick).
    runTopologyUpdate([this] { rebuildGraph(); });
    return true;
}

void Engine::clearAllTracks()
{
    {
        const juce::ScopedLock lock(engineLock);

        // Move every user track to the graveyard; their destruction is
        // deferred until the audio thread has switched to the (now empty)
        // graph. The master bus survives, reset to its defaults (a new
        // project / loaded project starts from a clean master: no plugins,
        // neutral volume/pan, unmuted, unsoloed). The master chains must be
        // cleared even when there are no user tracks to remove - a
        // master-only engine would otherwise keep the previous project's
        // master plugins and a subsequent load would stack the restored
        // ones on top of them.
        const auto blockCount = audioBlockCount.load(std::memory_order_relaxed);
        Track* master = nullptr;
        bool removedAny = false;
        for (auto it = tracks.begin(); it != tracks.end();)
        {
            if ((*it)->getId() == masterTrackId)
            {
                master = it->get();
                ++it;
                continue;
            }
            graveyard.emplace_back(std::move(*it));
            it = tracks.erase(it);
            removedAny = true;
        }
        if (removedAny)
            graveyardClearAfterBlock.store(blockCount + 2, std::memory_order_relaxed);

        if (master != nullptr)
        {
            for (int i = master->getNumPlugins() - 1; i >= 0; --i)
                master->removePlugin(i, blockCount);
            for (int i = master->getNumPostFaderPlugins() - 1; i >= 0; --i)
                master->removePostFaderPlugin(i, blockCount);
            master->setVolume(1.0f);
            master->setPan(0.0f);
            master->setMute(false);
            master->setSolo(false);
        }
    }

    // Drop every curve of the removed tracks (track ids are never reused, so
    // they would otherwise linger in the map forever). ProjectManager only
    // calls this with the transport stopped, which is the documented safe
    // condition for the control-side clearAll (it takes the map's spin lock,
    // so a concurrent drain is excluded too).
    automation.clearAll();

    runTopologyUpdate([this] { rebuildGraph(); });
}

void Engine::setTrackOutput(int trackId, int outputTargetId)
{
    bool changed = false;
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return;

        // Routing to one's self would bypass the graph entirely; always invalid.
        if (outputTargetId == trackId)
            return;

        // -2 (<None>) and -1 (master) are valid without any track lookup.
        if (outputTargetId == -2 || outputTargetId == -1)
        {
            track->setOutputTarget(outputTargetId);
            changed = true;
        }
        else
        {
            auto* target = getTrack(outputTargetId);
            // The destination must exist and be a group or FX track: only
            // they can be mixed into by other tracks.
            if (target == nullptr || !isRoutingDestination(target))
                return;
            if (wouldCreateRoutingCycle(trackId, outputTargetId))
                return;

            track->setOutputTarget(outputTargetId);
            changed = true;
        }
    }

    if (changed)
    {
        MIXO_LOG("engine: track " << trackId << " output -> " << outputTargetId);
        runTopologyUpdate([this] { rebuildGraph(); });
    }
}

int Engine::getTrackOutput(int trackId) const
{
    const juce::ScopedLock lock(engineLock);
    auto* track = const_cast<Engine*>(this)->getTrack(trackId);
    return track != nullptr ? track->getOutputTarget() : -1;
}

void Engine::requestGraphRebuild()
{
    runTopologyUpdate([this] { rebuildGraph(); });
}

int Engine::addSendToTrack(int trackId, int targetId)
{
    int index = -1;
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return -1;

        // Destination must be master (-1) or an existing group/FX track.
        if (targetId != -1)
        {
            auto* target = getTrack(targetId);
            if (target == nullptr || !isRoutingDestination(target))
                return -1;
        }
        // A send to the same place as the output would duplicate the signal
        // into one bus (post-fader + pre-fader copies summing together).
        if (targetId == track->getOutputTarget())
            return -1;
        if (wouldCreateRoutingCycle(trackId, targetId))
            return -1;

        index = track->addSend(targetId);
    }

    if (index >= 0)
    {
        MIXO_LOG("engine: track " << trackId << " send " << index << " -> " << targetId);
        runTopologyUpdate([this] { rebuildGraph(); });
    }
    return index;
}

bool Engine::removeSendFromTrack(int trackId, int index)
{
    bool ok = false;
    {
        const juce::ScopedLock lock(engineLock);
        auto* track = getTrack(trackId);
        ok = track != nullptr
             && track->removeSend(index, audioBlockCount.load(std::memory_order_relaxed));
        if (ok && track != nullptr)
        {
            // Automation closure: drop "send:<index>:" curves, renumber the
            // higher ones down (their paramIds move with the collapsed list).
            track->pruneAutomationParams("send", index);
            AudioCommand cmd;
            cmd.type = AudioCommand::Type::automationRemoveSendCurves;
            cmd.trackId = trackId;
            cmd.index = index;
            enqueueCommand(std::move(cmd));
        }
    }
    if (ok)
    {
        MIXO_LOG("engine: track " << trackId << " send " << index << " removed");
        runTopologyUpdate([this] { rebuildGraph(); });
    }
    return ok;
}

bool Engine::setSendTargetOnTrack(int trackId, int index, int targetId)
{
    bool ok = false;
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return false;
        if (targetId != -1)
        {
            auto* target = getTrack(targetId);
            if (target == nullptr || !isRoutingDestination(target))
                return false;
        }
        if (targetId == track->getOutputTarget())
            return false;
        if (wouldCreateRoutingCycle(trackId, targetId))
            return false;

        ok = track->setSendTarget(index, targetId);
    }
    if (ok)
    {
        MIXO_LOG("engine: track " << trackId << " send " << index << " -> " << targetId);
        runTopologyUpdate([this] { rebuildGraph(); });
    }
    return ok;
}

std::vector<int> Engine::getSendTargetsOfTrack(int trackId)
{
    const juce::ScopedLock lock(engineLock);
    auto* track = getTrack(trackId);
    return track != nullptr ? track->getSendTargets() : std::vector<int>();
}

Track* Engine::getTrack(int trackId)
{
    const juce::ScopedLock lock(engineLock);
    for (auto& t : tracks)
        if (t->getId() == trackId) return t.get();
    return nullptr;
}

Track* Engine::getMasterTrack()
{
    return getTrack(masterTrackId);
}

int Engine::getNumTracks() const
{
    const juce::ScopedLock lock(engineLock);
    return static_cast<int>(tracks.size());
}

std::vector<Track*> Engine::getAllTracks()
{
    const juce::ScopedLock lock(engineLock);
    std::vector<Track*> result;
    for (auto& t : tracks)
        if (t->getId() != masterTrackId)
            result.push_back(t.get());
    return result;
}

std::vector<Track*> Engine::getAllTracksIncludingMaster()
{
    const juce::ScopedLock lock(engineLock);
    std::vector<Track*> result;
    for (auto& t : tracks)
        result.push_back(t.get());
    return result;
}

//==============================================================================
// Plugin chain

int Engine::addPluginInstanceToTrack(int trackId, std::unique_ptr<juce::AudioProcessor> instance,
                                     const juce::String& pluginId)
{
    int index = -1;
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return -1;

        index = track->addPlugin(std::move(instance), pluginId);
        MIXO_LOG("engine: plugin added to track " << trackId << " (" << pluginId << ")");
    }

    runTopologyUpdate([this] { rebuildGraph(); });
    return index;
}

int Engine::addPluginSkeletonToTrack(int trackId, const juce::String& pluginId,
                                     const std::vector<std::pair<int, float>>& savedParams,
                                     const juce::MemoryBlock& savedState)
{
    // No graph rebuild: the rebuild graph skips instance-less entries, so the
    // skeleton is simply not rendered until fillPluginSkeletonOnTrack swaps
    // the instance in (which rebuilds). The deferred load path drives that.
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return -1;
    return track->addPluginSkeleton(pluginId, savedParams, savedState);
}

bool Engine::fillPluginSkeletonOnTrack(int trackId, bool postFader, const juce::String& pluginId,
                                       std::unique_ptr<juce::AudioProcessor> plugin)
{
    bool filled = false;
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return false;

        filled = postFader ? track->fillPostFaderPluginSkeleton(pluginId, std::move(plugin))
                           : track->fillPluginSkeleton(pluginId, std::move(plugin));
    }
    if (!filled)
        return false; // the skeleton was replaced/removed; plugin destroyed above

    runTopologyUpdate([this] { rebuildGraph(); });

    // The graph now publishes the plugin node; only then clear the loading
    // flag, so getLoadStatus reports the plugin ready only once it is
    // actually in the graph (see Track::fillPluginSkeleton).
    {
        const juce::ScopedLock lock(engineLock);
        if (auto* track = getTrack(trackId))
        {
            if (postFader)
                track->setPostFaderPluginReady(pluginId);
            else
                track->setPluginReady(pluginId);
        }
    }
    MIXO_LOG("engine: plugin ready on track " << trackId << " (" << pluginId << ")");
    return true;
}

void Engine::removePluginSkeletonFromTrack(int trackId, bool postFader, const juce::String& pluginId)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return;
    if (postFader)
        track->removePostFaderPluginSkeleton(pluginId,
            audioBlockCount.load(std::memory_order_relaxed));
    else
        track->removePluginSkeleton(pluginId,
            audioBlockCount.load(std::memory_order_relaxed));
}

std::vector<Track::PooledPluginInstance> Engine::takeAllLivePluginInstances()
{
    std::vector<Track::PooledPluginInstance> pool;
    {
        const juce::ScopedLock lock(engineLock);

        // All tracks including the master bus (its chain is cleared by
        // clearAllTracks during the restore; the pool keeps the instances).
        for (auto& track : tracks)
            track->takeLivePluginInstances(pool);
    }
    return pool;
}

void Engine::retirePluginInstances(std::vector<std::unique_ptr<juce::AudioProcessor>> instances)
{
    if (instances.empty())
        return;

    const juce::ScopedLock lock(engineLock);

    for (auto& instance : instances)
        pluginGraveyard.push_back(std::move(instance));
    pluginGraveyardClearAfterBlock.store(
        audioBlockCount.load(std::memory_order_relaxed) + 2, std::memory_order_relaxed);
}

void Engine::removePluginFromTrack(int trackId, int index)
{
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return;

        track->removePlugin(index, audioBlockCount.load(std::memory_order_relaxed));

        // Automation closure: the removed plugin's curves ("plugin:<index>:*")
        // are dropped and the higher indexes renumber down by one - on the
        // audio thread via the queue (safe while playing), plus the track's
        // enabled/selected param lists.
        track->pruneAutomationParams("plugin", index);
        AudioCommand cmd;
        cmd.type = AudioCommand::Type::automationRemovePluginCurves;
        cmd.trackId = trackId;
        cmd.index = index;
        enqueueCommand(std::move(cmd));

        MIXO_LOG("engine: plugin " << index << " removed from track " << trackId);
    }

    runTopologyUpdate([this] { rebuildGraph(); }); // retire the old sequence
}

void Engine::setPluginBypass(int trackId, int index, bool bypass)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return;

    // The atomic flag is read by the plugin's graph node on the audio thread.
    track->setPluginBypassFlag(index, bypass);

    // Link the host-side bypass to the plugin's own bypass parameter (VST3
    // kIsBypass) - the same property the plugin's internal bypass button
    // drives. Setting it here flips flag and parameter together (the sweep
    // mirroring in checkPluginLatencyChanges then sees them in agreement,
    // no race window), and the plugin reports its bypassed latency (0 for
    // most plugins) which the latency sweep turns into a graph rebuild for
    // delay compensation.
    if (auto* plugin = track->getPlugin(index))
        if (auto* bypassParam = plugin->getBypassParameter())
            bypassParam->setValueNotifyingHost(bypass ? 1.0f : 0.0f);
    MIXO_LOG("engine: plugin bypass track " << trackId << " index " << index << " = " << (bypass ? 1 : 0));
}

bool Engine::movePluginOnTrack(int trackId, int index, int delta)
{
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return false;
        const int newIndex = index + delta;
        if (newIndex < 0 || newIndex >= track->getNumPlugins())
            return false;
        if (!track->movePlugin(index, delta))
            return false;

        // Automation closure: the two plugins swapped chain positions, so the
        // "plugin:<i>:" param ids must follow the instances.
        track->swapAutomationParamIndexes("plugin", index, newIndex);
        AudioCommand cmd;
        cmd.type = AudioCommand::Type::automationSwapPluginCurves;
        cmd.trackId = trackId;
        cmd.index = index;
        cmd.index2 = newIndex;
        enqueueCommand(std::move(cmd));

        MIXO_LOG("engine: plugin " << index << " moved by " << delta << " on track " << trackId);
    }

    runTopologyUpdate([this] { rebuildGraph(); }); // node order changed
    return true;
}

bool Engine::reorderPluginOnTrack(int trackId, int fromIndex, int toIndex)
{
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return false;
        const int count = track->getNumPlugins();
        if (fromIndex < 0 || fromIndex >= count)
            return false;
        if (toIndex < 0 || toIndex >= count)
            return false;
        if (toIndex == fromIndex)
            return false; // no-op: already at that position

        // Bubble the plugin across the chain in one topology update: each
        // adjacent step is exactly what movePluginOnTrack does, so the
        // automation param ids / curve data follow the instances at every
        // step (same final state as repeated Move Up/Down, but a single graph
        // rebuild).
        const int step = toIndex > fromIndex ? 1 : -1;
        for (int i = fromIndex; i != toIndex; i += step)
        {
            track->movePlugin(i, step);
            track->swapAutomationParamIndexes("plugin", i, i + step);
            AudioCommand cmd;
            cmd.type = AudioCommand::Type::automationSwapPluginCurves;
            cmd.trackId = trackId;
            cmd.index = i;
            cmd.index2 = i + step;
            enqueueCommand(std::move(cmd));
        }

        MIXO_LOG("engine: plugin " << fromIndex << " reordered to " << toIndex
                 << " on track " << trackId);
    }

    runTopologyUpdate([this] { rebuildGraph(); }); // node order changed
    return true;
}

//==============================================================================
// Post-fader plugin chain

int Engine::addPostFaderPluginToTrack(int trackId, std::unique_ptr<juce::AudioProcessor> instance,
                                      const juce::String& pluginId)
{
    int index = -1;
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return -1;

        index = track->addPostFaderPlugin(std::move(instance), pluginId);
        MIXO_LOG("engine: post-fader plugin added to track " << trackId << " (" << pluginId << ")");
    }

    runTopologyUpdate([this] { rebuildGraph(); });
    return index;
}

int Engine::addPostFaderPluginSkeletonToTrack(int trackId, const juce::String& pluginId,
                                              const std::vector<std::pair<int, float>>& savedParams,
                                              const juce::MemoryBlock& savedState)
{
    // No graph rebuild - see addPluginSkeletonToTrack.
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return -1;
    return track->addPostFaderPluginSkeleton(pluginId, savedParams, savedState);
}

void Engine::removePostFaderPluginFromTrack(int trackId, int index)
{
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return;

        track->removePostFaderPlugin(index, audioBlockCount.load(std::memory_order_relaxed));

        // Automation closure: the removed plugin's curves ("postfader:<index>:*")
        // are dropped and the higher indexes renumber down by one.
        track->pruneAutomationParams("postfader", index);
        AudioCommand cmd;
        cmd.type = AudioCommand::Type::automationRemovePostFaderPluginCurves;
        cmd.trackId = trackId;
        cmd.index = index;
        enqueueCommand(std::move(cmd));

        MIXO_LOG("engine: post-fader plugin " << index << " removed from track " << trackId);
    }

    runTopologyUpdate([this] { rebuildGraph(); }); // retire the old sequence
}

void Engine::setPostFaderPluginBypass(int trackId, int index, bool bypass)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return;

    // The atomic flag is read by the plugin's graph node on the audio thread.
    track->setPostFaderPluginBypassFlag(index, bypass);

    // Same bypass-parameter linkage as setPluginBypass (see there): flag and
    // plugin bypass parameter flip together, the plugin reports its bypassed
    // latency, and the latency sweep rebuilds the graph's delay compensation.
    if (auto* plugin = track->getPostFaderPlugin(index))
        if (auto* bypassParam = plugin->getBypassParameter())
            bypassParam->setValueNotifyingHost(bypass ? 1.0f : 0.0f);
    MIXO_LOG("engine: post-fader plugin bypass track " << trackId << " index " << index << " = " << (bypass ? 1 : 0));
}

bool Engine::movePostFaderPluginOnTrack(int trackId, int index, int delta)
{
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return false;
        const int newIndex = index + delta;
        if (newIndex < 0 || newIndex >= track->getNumPostFaderPlugins())
            return false;
        if (!track->movePostFaderPlugin(index, delta))
            return false;

        // Automation closure: the "postfader:<i>:" param ids follow the swap.
        track->swapAutomationParamIndexes("postfader", index, newIndex);
        AudioCommand cmd;
        cmd.type = AudioCommand::Type::automationSwapPostFaderPluginCurves;
        cmd.trackId = trackId;
        cmd.index = index;
        cmd.index2 = newIndex;
        enqueueCommand(std::move(cmd));

        MIXO_LOG("engine: post-fader plugin " << index << " moved by " << delta << " on track " << trackId);
    }

    runTopologyUpdate([this] { rebuildGraph(); }); // node order changed
    return true;
}

bool Engine::reorderPostFaderPluginOnTrack(int trackId, int fromIndex, int toIndex)
{
    {
        const juce::ScopedLock lock(engineLock);

        auto* track = getTrack(trackId);
        if (track == nullptr)
            return false;
        const int count = track->getNumPostFaderPlugins();
        if (fromIndex < 0 || fromIndex >= count)
            return false;
        if (toIndex < 0 || toIndex >= count)
            return false;
        if (toIndex == fromIndex)
            return false; // no-op: already at that position

        // Bubble the plugin across the chain in one topology update (same
        // stepping as reorderPluginOnTrack, with the post-fader param prefix
        // so the automation ids / curve data follow the instances).
        const int step = toIndex > fromIndex ? 1 : -1;
        for (int i = fromIndex; i != toIndex; i += step)
        {
            track->movePostFaderPlugin(i, step);
            track->swapAutomationParamIndexes("postfader", i, i + step);
            AudioCommand cmd;
            cmd.type = AudioCommand::Type::automationSwapPostFaderPluginCurves;
            cmd.trackId = trackId;
            cmd.index = i;
            cmd.index2 = i + step;
            enqueueCommand(std::move(cmd));
        }

        MIXO_LOG("engine: post-fader plugin " << fromIndex << " reordered to "
                 << toIndex << " on track " << trackId);
    }

    runTopologyUpdate([this] { rebuildGraph(); }); // node order changed
    return true;
}

//==============================================================================
// Clips

bool Engine::addClipToTrack(int trackId, const Clip& clip)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    if (track->getType() == Track::Type::Group || track->getType() == Track::Type::FX)
        return false; // Group/FX tracks are fed by routing/sends, never by clips
    const bool ok = track->addClip(clip, audioBlockCount.load(std::memory_order_relaxed));
    MIXO_LOG("engine: clip added to track " << trackId << " at " << clip.startTime
            << " len " << clip.length << " (" << clip.filePath << ")");
    return ok;
}

bool Engine::removeClipFromTrack(int trackId, int index)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    const bool ok = track->removeClip(index, audioBlockCount.load(std::memory_order_relaxed));
    MIXO_LOG("engine: clip " << index << " removed from track " << trackId);
    return ok;
}

bool Engine::resizeClipOnTrack(int trackId, int index, juce::int64 newStart, juce::int64 newLength)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    // Track::updateClip validates the index and clamps the range itself.
    return track->updateClip(index, newStart, newLength,
                             audioBlockCount.load(std::memory_order_relaxed));
}

bool Engine::setClipDataOnTrack(int trackId, int index,
                                std::shared_ptr<juce::AudioBuffer<float>> samples,
                                std::shared_ptr<ClipPeaks> peaks,
                                const juce::String& filePath, juce::int64 length)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    return track->setClipData(index, std::move(samples), std::move(peaks), filePath, length,
                              audioBlockCount.load(std::memory_order_relaxed));
}

bool Engine::setClipLevelOnTrack(int trackId, int index, float level)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    return track->setClipLevel(index, level, audioBlockCount.load(std::memory_order_relaxed));
}

bool Engine::setClipFadesOnTrack(int trackId, int index, int fadeInSamples, int fadeOutSamples)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    return track->setClipFades(index, fadeInSamples, fadeOutSamples,
                               audioBlockCount.load(std::memory_order_relaxed));
}

bool Engine::setClipMutedOnTrack(int trackId, int index, bool muted)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    return track->setClipMuted(index, muted, audioBlockCount.load(std::memory_order_relaxed));
}

bool Engine::setClipReversedOnTrack(int trackId, int index, bool reversed)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    return track->setClipReversed(index, reversed,
                                  audioBlockCount.load(std::memory_order_relaxed));
}

bool Engine::setClipFadeCurveOnTrack(int trackId, int index, int curve)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    return track->setClipFadeCurve(index, curve,
                                   audioBlockCount.load(std::memory_order_relaxed));
}

bool Engine::normalizeClipOnTrack(int trackId, int index, float targetDb)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    const bool ok = track->normalizeClip(index, targetDb,
                                         audioBlockCount.load(std::memory_order_relaxed));
    if (ok)
        MIXO_LOG("engine: clip " << index << " on track " << trackId
                << " normalized to " << targetDb << " dBFS");
    return ok;
}

bool Engine::createCrossfadeOnTrack(int trackId, int indexA, int indexB)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    const bool ok = track->createCrossfade(indexA, indexB,
                                           audioBlockCount.load(std::memory_order_relaxed));
    if (ok)
        MIXO_LOG("engine: crossfade on track " << trackId
                << " between clips " << indexA << " and " << indexB);
    return ok;
}

bool Engine::setClipEnvelopePointOnTrack(int trackId, int index, juce::int64 time, float gain)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    return track->setClipEnvelopePoint(index, time, gain,
                                       audioBlockCount.load(std::memory_order_relaxed));
}

bool Engine::removeClipEnvelopePointOnTrack(int trackId, int index, juce::int64 time)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    return track->removeClipEnvelopePoint(index, time,
                                          audioBlockCount.load(std::memory_order_relaxed));
}

bool Engine::clearClipEnvelopeOnTrack(int trackId, int index)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    return track->clearClipEnvelope(index, audioBlockCount.load(std::memory_order_relaxed));
}

bool Engine::setClipEnvelopeEnabledOnTrack(int trackId, int index, bool enabled)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    return track->setClipEnvelopeEnabled(index, enabled,
                                         audioBlockCount.load(std::memory_order_relaxed));
}

bool Engine::stretchClipOnTrack(int trackId, int index, double factor)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    const bool ok = track->stretchClip(index, factor,
                                       audioBlockCount.load(std::memory_order_relaxed));
    if (ok)
        MIXO_LOG("engine: clip " << index << " on track " << trackId
                << " stretched by " << factor);
    return ok;
}

bool Engine::pitchShiftClipOnTrack(int trackId, int index, double semitones)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return false;
    const bool ok = track->pitchShiftClip(index, semitones,
                                          audioBlockCount.load(std::memory_order_relaxed));
    if (ok)
        MIXO_LOG("engine: clip " << index << " on track " << trackId
                << " pitch-shifted by " << semitones << " st");
    return ok;
}

int Engine::splitClipOnTrack(int trackId, int index, juce::int64 splitTime)
{
    const juce::ScopedLock lock(engineLock);

    auto* track = getTrack(trackId);
    if (track == nullptr)
        return -1;
    const int newIndex = track->splitClip(index, splitTime,
                                          audioBlockCount.load(std::memory_order_relaxed));
    if (newIndex >= 0)
        MIXO_LOG("engine: clip " << index << " on track " << trackId
                << " split at " << splitTime << " -> new clip " << newIndex);
    return newIndex;
}
