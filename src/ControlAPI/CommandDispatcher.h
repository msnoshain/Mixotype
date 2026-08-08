#pragma once
#include <JuceHeader.h>
#include "MethodRegistry.h"
#include "ExecutionContext.h"

// Parses JSON-RPC 2.0 requests and applies them to the engine, plugin factory,
// project manager and audio monitor.
//
// Thread model: dispatch() runs on RPC client threads and holds commandLock
// for the whole call, serialising all commands from all clients (the UI thread
// does NOT take commandLock - the engine's own engineLock coordinates the two).
//
// Unlike the v1 prefix/method-name if-chains, every method is a RpcMethod
// object registered by name in the MethodRegistry (one entry per domain under
// methods/, see Methods.h). dispatch() is a plain lookup: parse the request,
// find the method, validate its parameter contract (validateParams), execute,
// and convert any RpcError into the JSON-RPC error envelope. Adding a method
// never touches this class - see docs/CONTROL_API.md §9.
class CommandDispatcher
{
public:
    CommandDispatcher(Engine& engine, PluginFactory& pluginFactory, ProjectManager& projectManager);

    // Parses and executes one JSON-RPC request; returns the response var.
    juce::var dispatch(const juce::var& request);

    // Optional dependencies wired up by the application (null until set)
    void setDeviceManager(juce::AudioDeviceManager* dm) { ctx.setDeviceManager(dm); }
    void setAudioMonitor(AudioMonitor* monitor) { ctx.setAudioMonitor(monitor); }

private:
    ExecutionContext ctx;
    MethodRegistry registry;
    juce::CriticalSection commandLock;

    // JSON-RPC response builders (id is echoed verbatim, may be string/int/null).
    juce::var makeResult(const juce::var& id, const juce::var& result);
    juce::var makeError(const juce::var& id, int code, const juce::String& message);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CommandDispatcher)
};
