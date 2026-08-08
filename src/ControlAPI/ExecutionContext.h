#pragma once
#include <JuceHeader.h>
#include "RpcMethod.h"

class AudioMonitor;
class Engine;
class MethodRegistry;
class PluginFactory;
class ProjectManager;
class Track;

// Dependency injection point for every RPC method: the engine, plugin
// factory, project manager (and the optional device manager / audio monitor
// wired up by the application once available). Methods receive this context
// from dispatch() and read dependencies from it directly.
//
// Also hosts the shared resource-lookup helpers that replace the v1
// requireTrack() boilerplate: each helper resolves one resource and throws
// the matching domain error (see RpcErrorCode) when it does not exist, so
// methods are two lines shorter and the error codes are consistent.
class ExecutionContext
{
public:
    ExecutionContext(Engine& engine, PluginFactory& pluginFactory, ProjectManager& projectManager);

    Engine& engine;
    PluginFactory& pluginFactory;
    ProjectManager& projectManager;

    // Optional dependencies (null until the application wires them up).
    void setDeviceManager(juce::AudioDeviceManager* dm) { deviceManager = dm; }
    void setAudioMonitor(AudioMonitor* monitor) { audioMonitor = monitor; }
    juce::AudioDeviceManager* getDeviceManager() const { return deviceManager; }
    AudioMonitor* getAudioMonitor() const { return audioMonitor; }

    // The method registry itself (wired by CommandDispatcher after
    // registration; backs system.listMethods). Never null after startup.
    void setMethodRegistry(const MethodRegistry* registry) { methodRegistry = registry; }
    const MethodRegistry* getMethodRegistry() const { return methodRegistry; }

    // ---- Shared resource helpers (throw RpcError on failure) ----
    Track* requireTrack(int trackId);                                    // -32001
    // `postFader` selects the track's post-fader chain (default: pre-fader).
    juce::AudioProcessor* requirePlugin(int trackId, int pluginIndex, bool postFader = false);   // -32001 / -32002
    // -32001 / -32002 / -32005 (parameter index out of range)
    juce::AudioProcessorParameter* requirePluginParam(int trackId, int pluginIndex, int paramIndex,
                                                      bool postFader = false);

private:
    juce::AudioDeviceManager* deviceManager = nullptr;
    AudioMonitor* audioMonitor = nullptr;
    const MethodRegistry* methodRegistry = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ExecutionContext)
};
