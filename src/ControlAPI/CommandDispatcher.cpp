#include "CommandDispatcher.h"
#include "Params.h"
#include "Methods.h"
#include "../Utils/AppLogger.h"

CommandDispatcher::CommandDispatcher(Engine& e, PluginFactory& pf, ProjectManager& pm)
    : ctx(e, pf, pm)
{
    // One registration call per domain; each adds its methods to the registry.
    registerProjectMethods(registry);
    registerHistoryMethods(registry);
    registerTransportMethods(registry);
    registerTrackMethods(registry);
    registerClipMethods(registry);
    registerPluginMethods(registry);
    registerAutomationMethods(registry);
    registerAudioMethods(registry);
    registerSystemMethods(registry);

    ctx.setMethodRegistry(&registry);
}

juce::var CommandDispatcher::dispatch(const juce::var& request)
{
    const juce::ScopedLock lock(commandLock);

    if (!request.isObject())
        return makeError(juce::var(), RpcErrorCode::invalidRequest, "Invalid Request");

    const auto id = request.getProperty("id", juce::var());
    const auto methodName = request.getProperty("method", "").toString();

    if (methodName.isEmpty())
        return makeError(id, RpcErrorCode::invalidRequest, "Invalid Request: missing method");

    auto* method = registry.find(methodName);
    if (method == nullptr)
    {
        MIXO_LOG("rpc: method not found - " << methodName);
        return makeError(id, RpcErrorCode::methodNotFound, "Method not found: " + methodName);
    }

    try
    {
        // Per JSON-RPC 2.0, params may be omitted (equivalent to {}). An
        // explicitly-passed non-object value is a contract violation.
        juce::var paramsVar = request.hasProperty("params")
            ? request.getProperty("params", juce::var())
            : juce::var(new juce::DynamicObject());

        Params params(paramsVar);
        validateParams(method->schema(), params);
        return makeResult(id, method->execute(ctx, params));
    }
    catch (const RpcError& e)
    {
        return makeError(id, e.code, e.message);
    }
}

juce::var CommandDispatcher::makeResult(const juce::var& id, const juce::var& result)
{
    juce::DynamicObject::Ptr response(new juce::DynamicObject());
    response->setProperty("jsonrpc", "2.0");
    response->setProperty("id", id);
    response->setProperty("result", result);
    return response.get();
}

juce::var CommandDispatcher::makeError(const juce::var& id, int code, const juce::String& message)
{
    MIXO_LOG("rpc: error " << code << " - " << message);
    juce::DynamicObject::Ptr error(new juce::DynamicObject());
    error->setProperty("code", code);
    error->setProperty("message", message);

    juce::DynamicObject::Ptr response(new juce::DynamicObject());
    response->setProperty("jsonrpc", "2.0");
    response->setProperty("id", id);
    response->setProperty("error", error.get());
    return response.get();
}
