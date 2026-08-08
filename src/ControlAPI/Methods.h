#pragma once

// Registration entry points of the method registry - one per domain, defined
// in methods/<Domain>Methods.cpp. CommandDispatcher's constructor calls all
// of them so every method is registered exactly once at startup.
//
// Adding a new method: implement a RpcMethod subclass in the domain's file,
// then add one `registry.add<XxxMethod>("domain.name")` line in its
// register*Methods() function. Nothing else in the dispatch path changes.

class MethodRegistry;

void registerProjectMethods(MethodRegistry& registry);
void registerHistoryMethods(MethodRegistry& registry);
void registerTransportMethods(MethodRegistry& registry);
void registerTrackMethods(MethodRegistry& registry);
void registerClipMethods(MethodRegistry& registry);
void registerPluginMethods(MethodRegistry& registry);
void registerAutomationMethods(MethodRegistry& registry);
void registerAudioMethods(MethodRegistry& registry);
void registerSystemMethods(MethodRegistry& registry);
