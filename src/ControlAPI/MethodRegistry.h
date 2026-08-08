#pragma once
#include <JuceHeader.h>
#include <map>
#include <memory>
#include "RpcMethod.h"

// Central registry of all JSON-RPC methods, keyed by full method name
// ("track.create"). This replaces the v1 prefix/method-name if-chains:
// dispatch() does a single map lookup, so method names cannot collide
// (duplicate registration fails an assert) and unknown names resolve to a
// plain -32601 without any branching.
//
// Registration happens once in CommandDispatcher's constructor via the
// register*Methods() functions in Methods.h - one file per domain under
// methods/. Adding a method = one class + one registry.add line.
class MethodRegistry
{
public:
    MethodRegistry() = default;

    // Constructs the method object in place; duplicate names are a
    // programming error (asserted in debug builds, silently ignored in
    // release - the first registration wins).
    template <typename T, typename... Args>
    void add(const juce::String& name, Args&&... args)
    {
        jassert(methods.count(name) == 0);
        if (methods.count(name) == 0)
            methods.emplace(name, std::make_unique<T>(std::forward<Args>(args)...));
    }

    RpcMethod* find(const juce::String& name) const
    {
        const auto it = methods.find(name);
        return it == methods.end() ? nullptr : it->second.get();
    }

    // All registered method names, sorted (backing the system.listMethods
    // introspection method).
    juce::StringArray getMethodNames() const
    {
        juce::StringArray names;
        for (const auto& [name, method] : methods)
            names.add(name);
        return names;
    }

private:
    std::map<juce::String, std::unique_ptr<RpcMethod>> methods;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MethodRegistry)
};
