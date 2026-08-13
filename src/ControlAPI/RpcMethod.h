#pragma once
#include <JuceHeader.h>
#include <vector>

class ExecutionContext;
class Params;

// JSON-RPC error codes. The -32000 range is reserved by the JSON-RPC 2.0
// spec for implementation-defined server errors; we use it for domain errors
// (missing resources, illegal operations, external failures) so clients can
// handle them programmatically. The standard codes keep their spec semantics:
// -32602 is *only* a parameter-contract violation, -32603 *only* an internal
// failure. See docs/ControlApi.md §5.
namespace RpcErrorCode
{
    // Standard JSON-RPC codes
    constexpr int parseError          = -32700;
    constexpr int invalidRequest      = -32600;
    constexpr int methodNotFound      = -32601;
    constexpr int invalidParams       = -32602;
    constexpr int internalError       = -32603;

    // Domain: resource not found
    constexpr int trackNotFound       = -32001;
    constexpr int pluginNotFound      = -32002;
    constexpr int clipNotFound        = -32003;
    constexpr int sendNotFound        = -32004;
    constexpr int paramNotFound       = -32005;
    constexpr int automationParamNotFound = -32006;

    // Domain: illegal target / operation
    constexpr int invalidSendTarget   = -32007;
    constexpr int invalidOutputTarget = -32008;
    // Clip import into a track type that never holds clips (group / FX).
    constexpr int trackCannotHoldClips = -32009;
    constexpr int transportNotStopped = -32010;
    // Working-mode change rejected (only audio tracks have a mode; group / FX
    // / MIDI tracks are always-stereo buses, or the value is not mono/stereo).
    constexpr int invalidMode = -32016;

    // Domain: external resource failure
    constexpr int audioFileLoadFailed = -32011;
    constexpr int pluginLoadFailed    = -32012;
    constexpr int deviceNotFound      = -32013;
    constexpr int deviceNotAvailable  = -32014;
    constexpr int commandQueueFull    = -32015;
}

// Exception thrown by method implementations (or the shared helpers in
// ExecutionContext). CommandDispatcher::dispatch catches it and builds the
// JSON-RPC error envelope; message texts stay human-readable.
// Deliberately copyable (exception objects are copied/moved by the runtime);
// the JUCE non-copyable macro would break `throw RpcError(...)`.
class RpcError
{
public:
    RpcError(int code, const juce::String& message)
        : code(code), message(message) {}

    int code;
    juce::String message;
};

// One entry of a method's parameter contract: name, expected JSON type and
// whether the client must pass it. The schema is the single source of truth
// for argument validation - validateParams() (Params.cpp) checks it before
// the method executes, so Params getters can assume type-correct values.
struct ParamSchema
{
    enum class Type { Int, Int64, Double, Bool, String };

    const char* name = nullptr;
    Type type = Type::Double;
    bool required = false;
};

// Base class of every JSON-RPC method. One implementation per method
// (registered by name in MethodRegistry); execute() receives the validated
// params and returns the `result` value of the response. Errors are reported
// by throwing RpcError - dispatch builds the envelope, handlers never touch
// the request id.
class RpcMethod
{
public:
    // Subclasses are created via make_unique; the non-copyable macro below
    // would suppress this implicit default constructor otherwise.
    RpcMethod() = default;
    virtual ~RpcMethod() = default;

    virtual juce::var execute(ExecutionContext& ctx, const Params& params) = 0;

    // The parameter contract (see ParamSchema above); nullptr-terminated via
    // the returned array's size - return {} for no parameters.
    virtual const std::vector<ParamSchema>& schema() const = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RpcMethod)
};

// Shared empty contract for parameterless methods.
inline const std::vector<ParamSchema>& emptySchema()
{
    static const std::vector<ParamSchema> s;
    return s;
}
