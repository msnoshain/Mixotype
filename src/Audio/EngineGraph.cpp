// Engine's graph construction: publishing the track/automation snapshot,
// running topology updates on the message thread, building the
// AudioProcessorGraph wiring (inputs, plugin chains, sends, faders, output
// routing), routing-cycle detection and channel connection. Split out of
// Engine.cpp so the engine's runtime core stays focused on the audio callback
// and transport state.
#include "Engine.h"
#include "TrackProcessor.h"
#include "TrackGainNode.h"
#include "PluginProcessorNode.h"
#include "SendLevelNode.h"
#include "../Utils/AppLogger.h"
#include <condition_variable>
#include <chrono>
#include <functional>
#include <unordered_map>
#include <unordered_set>

void Engine::rebuildTrackSnapshot()
{
    // Build a new immutable snapshot for the audio thread and retire the old
    // one after the audio thread has rendered a few blocks with the new one.
    auto* newArray = new TrackArray();
    for (auto& t : tracks)
    {
        newArray->tracks.push_back(t.get());

        // Automation targets: prebuild the paramId strings so the audio
        // thread performs no allocation while applying automation. The raw
        // pointers (plugin parameters, send atomics) are stable for the
        // snapshot's lifetime: removals retire them via the graveyards only
        // after the audio thread has switched to a newer snapshot.
        auto snapshot = std::make_unique<TrackAutomationSnapshot>();

        const auto& entries = t->getPluginEntries();
        for (int pluginIndex = 0; pluginIndex < (int) entries.size(); ++pluginIndex)
        {
            const auto& entry = entries[pluginIndex];
            if (entry.instance == nullptr)
                continue;

            const auto& parameters = entry.instance->getParameters();
            for (int p = 0; p < parameters.size(); ++p)
            {
                PluginAutomationTarget target;
                target.param = parameters[p];
                target.paramId = "plugin:" + juce::String(pluginIndex) + ":" + juce::String(p);
                snapshot->pluginTargets.push_back(target);
            }
        }

        const auto& postEntries = t->getPostFaderPluginEntries();
        for (int pluginIndex = 0; pluginIndex < (int) postEntries.size(); ++pluginIndex)
        {
            const auto& entry = postEntries[pluginIndex];
            if (entry.instance == nullptr)
                continue;

            const auto& parameters = entry.instance->getParameters();
            for (int p = 0; p < parameters.size(); ++p)
            {
                PluginAutomationTarget target;
                target.param = parameters[p];
                target.paramId = "postfader:" + juce::String(pluginIndex) + ":" + juce::String(p);
                snapshot->postFaderPluginTargets.push_back(target);
            }
        }

        int sendIndex = 0;
        for (const auto& view : t->getSendEntryViews())
        {
            SendAutomationTarget target;
            // The destination id rides the snapshot too: the audio thread's
            // solo propagation walks the send edges (a soloed source keeps
            // its send targets effective-soloed), and it cannot take the
            // control lock to read Track::sends.
            target.targetId = view.targetId;
            target.volume = const_cast<std::atomic<float>*>(view.volume);
            target.pan = const_cast<std::atomic<float>*>(view.pan);
            target.muted = const_cast<std::atomic<bool>*>(view.muted);
            target.volumeParamId = "send:" + juce::String(sendIndex) + ":volume";
            target.panParamId = "send:" + juce::String(sendIndex) + ":pan";
            target.muteParamId = "send:" + juce::String(sendIndex) + ":mute";
            snapshot->sendTargets.push_back(target);
            ++sendIndex;
        }

        newArray->automationSnapshots.push_back(std::move(snapshot));
    }

    TrackArray* oldArray = audioTrackArray.exchange(newArray, std::memory_order_acq_rel);
    // Always defer destruction of the exchanged-out pointer (the audio
    // thread may still be processing a block against it); never delete it in
    // place. The previous control copy is either that oldArray (now retired)
    // or the never-published initial array, which is safe to delete here.
    if (oldArray != nullptr)
    {
        retiredTrackArrays.push_back(oldArray);
        trackArrayRetireAfterBlock = audioBlockCount.load(std::memory_order_relaxed) + 2;
    }

    if (controlTrackArray != nullptr && controlTrackArray != oldArray)
        delete controlTrackArray;
    controlTrackArray = newArray;
}

void Engine::runTopologyUpdate(const std::function<void()>& op)
{
    auto* messageManager = juce::MessageManager::getInstance();
    if (messageManager == nullptr || messageManager->isThisTheMessageThread())
    {
        op();
        return;
    }

    // From a control (RPC) thread: delegate to the message thread and wait.
    // The wait state lives on the heap so the message thread can finish the
    // operation safely even if we time out and return. Never hold the engine
    // lock while waiting (the message thread's timer takes it).
    struct WaitState
    {
        std::function<void()> op;
        std::mutex mutex;
        std::condition_variable cv;
        bool done = false;
    };
    auto state = std::make_shared<WaitState>();
    state->op = op;

    juce::MessageManager::callAsync([state]
    {
        state->op();
        {
            std::lock_guard<std::mutex> guard(state->mutex);
            state->done = true;
        }
        state->cv.notify_one();
    });

    std::unique_lock<std::mutex> guard(state->mutex);
    if (!state->cv.wait_for(guard, std::chrono::seconds(5), [state] { return state->done; }))
        MIXO_LOG("engine: WARNING topology update timed out");
}

void Engine::rebuildGraph()
{
    // Take the control lock: an RPC thread may be mutating the track/plugin
    // vectors while the message thread rebuilds here (getTrack et al. take
    // the same lock, so this must not call back into them - it iterates the
    // vectors directly). The audio thread never takes engineLock, so holding
    // it on the message thread cannot stall the audio callback.
    const juce::ScopedLock lock(engineLock);

    // Publish the track + automation-target snapshot first (message thread):
    // the audio thread switches to it at the next block boundary, together
    // with the new render sequence, so snapshots and graph stay consistent.
    rebuildTrackSnapshot();

    graph.clear();

    // Output-only graph: the product has no recording or input-monitoring
    // feature, so the device input must never reach the mix. There is no
    // input node and no track receives any external signal - every track
    // starts from silence and only clip playback (plus its own chain) adds
    // signal. The graph ignores the device input channels entirely, so an
    // active input device (the Audio settings page's input meter) can never
    // leak into the mix.
    outputNode = graph.addNode(std::make_unique<juce::AudioProcessorGraph::AudioGraphIOProcessor>(
        juce::AudioProcessorGraph::AudioGraphIOProcessor::audioOutputNode));

    // Phase 1: create a TrackProcessor node and a fader (TrackGainNode) node
    // for every track, including the master bus (id masterTrackId). Group
    // tracks exist as summing destinations here: child tracks connect into
    // their TrackProcessor inputs, and the graph's built-in mixer sums all
    // incoming connections (their topological sort also guarantees children
    // render first). The master track receives every routed-to-master signal
    // the same way; its chain end is wired to the output device in Phase 2.
    std::unordered_map<int, juce::AudioProcessorGraph::Node::Ptr> trackNodes;
    std::unordered_map<int, juce::AudioProcessorGraph::Node::Ptr> trackGainNodes;
    for (auto& track : tracks)
    {
        trackNodes[track->getId()] =
            graph.addNode(std::make_unique<TrackProcessor>(*track, &position, &playing, &rendering));
        trackGainNodes[track->getId()] =
            graph.addNode(std::make_unique<TrackGainNode>(*track));
    }

    // Phase 2: wire each track's input, plugin chains, sends, fader and output
    // destination:
    //
    //   TrackProcessor -> pre-fader plugins -> ... -> TrackGainNode (fader)
    //                          |                       |
    //                          +----> send targets     +----> post-fader plugins -> output
    //                           (pre-fader tap)
    //
    // The master bus (id masterTrackId) follows the same shape, except its
    // chain end connects to the output device instead of a routing target.
    auto findTrackNode = [&trackNodes](int trackId) -> juce::AudioProcessorGraph::Node::Ptr
    {
        auto it = trackNodes.find(trackId);
        return it != trackNodes.end() ? it->second : nullptr;
    };

    for (auto& track : tracks)
    {
        const bool isMaster = track->getId() == masterTrackId;
        juce::AudioProcessorGraph::Node::Ptr prevNode = trackNodes[track->getId()];

        // No device input is connected anywhere: the graph's input channels
        // are unused, so every track's buffer starts zeroed (the graph clears
        // unconnected inputs) and only clips/plugins add signal. Group tracks
        // (and the master bus) additionally start silent by design - they
        // receive audio exclusively through routing connections.

        // Build the pre-fader plugin chain
        for (const auto& entry : track->getPluginEntries())
        {
            if (entry.instance == nullptr)
                continue;

            auto pluginNode = graph.addNode(
                std::make_unique<PluginProcessorNode>(*entry.instance, entry.bypassed.get()));
            connectNodes(prevNode, pluginNode);
            prevNode = pluginNode;
        }

        // Sends: copy the post-plugin / pre-fader signal into each destination
        // (the master bus, or a group track's input). Each path passes through
        // a SendLevelNode applying that send's own volume/pan/mute (read from
        // the entry's atomics every block, so send automation works without
        // graph rebuilds). A missing target is skipped - the engine drops
        // sends on removal, so this only guards against stale state.
        for (const auto& sendEntry : track->getSendEntryViews())
        {
            auto sendLevelNode = graph.addNode(std::make_unique<SendLevelNode>(
                *sendEntry.volume, *sendEntry.pan, *sendEntry.muted));
            connectNodes(prevNode, sendLevelNode);

            if (sendEntry.targetId == -1)
                connectNodes(sendLevelNode, findTrackNode(masterTrackId)); // master bus input
            else
            {
                auto dest = findTrackNode(sendEntry.targetId);
                if (dest != nullptr)
                    connectNodes(sendLevelNode, dest);
            }
        }

        // Fader: volume/pan applied to the main path only (not the sends).
        auto gainNode = trackGainNodes[track->getId()];
        connectNodes(prevNode, gainNode);
        prevNode = gainNode;

        // Post-fader plugin chain: processed after the fader, on the main
        // path only (the sends stay pre-fader).
        for (const auto& entry : track->getPostFaderPluginEntries())
        {
            if (entry.instance == nullptr)
                continue;

            auto pluginNode = graph.addNode(
                std::make_unique<PluginProcessorNode>(*entry.instance, entry.bypassed.get()));
            connectNodes(prevNode, pluginNode);
            prevNode = pluginNode;
        }

        // Output routing: the master bus terminates at the output device;
        // other tracks route to <None> (-2, signal discarded), master (-1,
        // the master TrackProcessor), or a group track's input. A missing
        // group target falls back to master.
        if (isMaster)
        {
            for (int ch = 0; ch < 2; ++ch)
                graph.addConnection({ {prevNode->nodeID, ch}, {outputNode->nodeID, ch} });
            continue;
        }

        const int targetId = track->getOutputTarget();
        if (targetId == -2)
            continue;
        auto dest = targetId == -1 ? findTrackNode(masterTrackId) : findTrackNode(targetId);
        if (dest != nullptr)
            connectNodes(prevNode, dest);
        else
            connectNodes(prevNode, findTrackNode(masterTrackId));
    }

    // Record each plugin's effective latency as seen by this build (the
    // bypass-adjusted value the wrapper reports to the graph): the render
    // sequence's delay compensation is baked from these values, and
    // checkPluginLatencyChanges compares against this snapshot to catch
    // changes that happen after the build (VST3 kLatencyChanged, a latency
    // that only appears after the first process call, a bypass flip on a
    // plugin without a bypass parameter) and trigger a rebuild.
    pluginLatenciesAtLastBuild.clear();
    for (auto& track : tracks)
    {
        const auto record = [this](const std::vector<Track::PluginEntry>& entries)
        {
            for (const auto& entry : entries)
                if (entry.instance != nullptr)
                    pluginLatenciesAtLastBuild[entry.instance.get()] =
                        effectivePluginLatency(*entry.bypassed, *entry.instance);
        };
        record(track->getPluginEntries());
        record(track->getPostFaderPluginEntries());
    }
}

void Engine::checkPluginLatencyChanges()
{
    // Message thread (timer callback), engineLock held by the caller. The
    // graph rebuilds its render sequence - and with it the per-path delay
    // compensation - only when the topology changes or prepareToPlay runs,
    // sampling each node's latency at that moment. A plugin that reports or
    // changes its latency afterwards (VST3 kLatencyChanged, a linear-phase /
    // lookahead mode switched by state restore, a latency that only appears
    // after the first process call, a bypass flip on a plugin without a
    // bypass parameter) therefore stays uncompensated - its track plays
    // audibly early or late relative to the others - until the graph happens
    // to be rebuilt for another reason. Comparing each plugin's current
    // effective latency (the bypass-adjusted value the wrapper reports) with
    // the values recorded at the last build turns the change into a rebuild,
    // which re-reads each wrapper's latency and aligns the other paths with
    // the new delay lines.
    //
    // This sweep also mirrors the plugin's own bypass parameter (VST3
    // kIsBypass, toggled from inside the plugin editor) back into the host
    // bypass flag, so the insert-bar LED and the graph node follow the
    // plugin: the two bypasses are the same property.
    if (pluginLatenciesAtLastBuild.empty())
        return; // no plugins in the graph yet - the first build records them

    for (auto& track : tracks)
    {
        const auto syncAndCheck = [this, &track](bool postFader) -> bool
        {
            const auto& entries = postFader ? track->getPostFaderPluginEntries()
                                            : track->getPluginEntries();
            for (int i = 0; i < (int) entries.size(); ++i)
            {
                const auto& entry = entries[i];
                if (entry.instance == nullptr)
                    continue;

                if (auto* bypassParam = entry.instance->getBypassParameter())
                {
                    const bool paramBypassed = bypassParam->getValue() > 0.5f;
                    if (paramBypassed != entry.bypassed->load(std::memory_order_relaxed))
                    {
                        if (postFader)
                            track->setPostFaderPluginBypassFlag(i, paramBypassed);
                        else
                            track->setPluginBypassFlag(i, paramBypassed);
                    }
                }

                const auto it = pluginLatenciesAtLastBuild.find(entry.instance.get());
                if (it == pluginLatenciesAtLastBuild.end())
                    continue; // instance added since the last build - next build records it
                if (it->second != effectivePluginLatency(*entry.bypassed, *entry.instance))
                    return true;
            }
            return false;
        };
        if (syncAndCheck(false) || syncAndCheck(true))
        {
            MIXO_LOG("engine: plugin latency changed, rebuilding graph for delay compensation");
            rebuildGraph();
            return;
        }
    }
}

bool Engine::wouldCreateRoutingCycle(int sourceId, int targetId) const
{
    // Walk the routing graph downstream of the proposed target over BOTH edge
    // kinds (outputs and sends); if the source is reachable, adding
    // source -> target would close a loop. engineLock is held by the caller,
    // so tracks are iterated inline (no re-entrant lock); send targets are
    // read with Track's own control lock (engineLock -> controlLock order).
    std::unordered_set<int> visited;
    std::vector<int> stack{ targetId };
    const int maxDepth = 1024;

    while (!stack.empty())
    {
        const int current = stack.back();
        stack.pop_back();

        if (current == sourceId)
            return true;
        // master (-1) and <None> (-2) are sinks; any repeated visit means a
        // cycle already exists (pathological state, guard anyway).
        if (current < 0 || !visited.insert(current).second)
            continue;
        if ((int) visited.size() > maxDepth)
            return true;

        Track* t = nullptr;
        for (auto& tr : tracks)
        {
            if (tr->getId() == current)
            {
                t = tr.get();
                break;
            }
        }
        if (t == nullptr)
            continue;

        const int out = t->getOutputTarget();
        if (out >= 0)
            stack.push_back(out);
        for (int send : t->getSendTargets())
            stack.push_back(send);
    }

    return false;
}

void Engine::connectNodes(const juce::AudioProcessorGraph::Node::Ptr& source,
                          const juce::AudioProcessorGraph::Node::Ptr& dest)
{
    const int srcChannels = source->getProcessor()->getTotalNumOutputChannels();
    const int dstChannels = dest->getProcessor()->getTotalNumInputChannels();

    // Direct routing for the overlapping channels
    const int n = juce::jmin(2, juce::jmin(srcChannels, dstChannels));
    for (int i = 0; i < n; ++i)
        graph.addConnection({ {source->nodeID, i}, {dest->nodeID, i} });

    // Mono source feeding a stereo destination: duplicate to the right channel
    if (srcChannels == 1 && dstChannels >= 2)
        graph.addConnection({ {source->nodeID, 0}, {dest->nodeID, 1} });
    // Stereo source feeding a mono destination: sum both channels (downmix)
    else if (srcChannels >= 2 && dstChannels == 1)
        graph.addConnection({ {source->nodeID, 1}, {dest->nodeID, 0} });
}
