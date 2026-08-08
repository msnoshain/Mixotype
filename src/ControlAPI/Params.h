#pragma once
#include <JuceHeader.h>
#include "RpcMethod.h"

// Type-safe accessor over the `params` member of a JSON-RPC request.
//
// validateParams() (declared below) is called by CommandDispatcher::dispatch
// BEFORE the method executes: it walks the method's ParamSchema, rejects
// missing required parameters and type mismatches with RpcError(-32602), so
// inside execute() the getters below can trust the declared type (a mismatch
// there is a programming error and throws defensively). Optional parameters
// missing from the request fall back to the caller-supplied default.
class Params
{
public:
    // `raw` must be a JSON object; anything else is a contract violation.
    explicit Params(const juce::var& raw);

    // True when the client explicitly passed `key` (distinct from "absent").
    bool has(const juce::String& key) const;

    int getInt(const juce::String& key, int defaultValue) const;
    juce::int64 getInt64(const juce::String& key, juce::int64 defaultValue) const;
    double getDouble(const juce::String& key, double defaultValue) const;
    bool getBool(const juce::String& key, bool defaultValue) const;
    juce::String getString(const juce::String& key, const juce::String& defaultValue) const;

    // True when `key` is present and its value matches the declared type
    // (used by validateParams; numeric kinds accept integral doubles).
    bool typeMatches(const juce::String& key, ParamSchema::Type type) const;

private:
    // Returns nullptr when the key is absent.
    const juce::var* find(const juce::String& key) const;

    juce::NamedValueSet data;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Params)
};

// Enforces a method's parameter contract: every required entry must be
// present, every present entry must match its declared type. Throws
// RpcError(-32602) with a specific message on the first violation.
void validateParams(const std::vector<ParamSchema>& schema, const Params& params);
