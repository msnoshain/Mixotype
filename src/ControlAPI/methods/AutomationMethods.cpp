#include "../MethodRegistry.h"
#include "../ExecutionContext.h"
#include "../Params.h"
#include "../../Audio/Engine.h"
#include "../../Utils/AudioCommandQueue.h"

// automation.* - automation curves. Mutations (setPoint / removePoint /
// clear) are delivered through the lock-free AudioCommandQueue and applied by
// the audio thread at the start of the next block (fire-and-confirm: the
// response is sent immediately); reads return synchronously. If the queue is
// full the command is dropped and -32015 is returned.
namespace
{
    // Builds and enqueues an automation command; throws -32015 when the
    // queue is full.
    void enqueueAutomation(ExecutionContext& ctx, const Params& p, AudioCommand::Type type)
    {
        const int trackId = p.getInt("trackId", -1);
        const auto paramId = p.getString("paramId", {});

        AudioCommand cmd;
        cmd.type = type;
        cmd.trackId = trackId;
        cmd.paramId = paramId;
        cmd.time = p.getDouble("time", 0);
        cmd.value = static_cast<float>(p.getDouble("value", 0.0));
        cmd.index = p.getInt("pointIndex", 0);

        if (!ctx.engine.enqueueCommand(std::move(cmd)))
            throw RpcError(RpcErrorCode::commandQueueFull, "Command queue full");
    }

    class AutomationSetPointMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ctx.requireTrack(p.getInt("trackId", -1));
            enqueueAutomation(ctx, p, AudioCommand::Type::automationSetPoint);
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId", ParamSchema::Type::Int,    true},
                {"paramId", ParamSchema::Type::String, true},
                {"time",    ParamSchema::Type::Double, true},
                {"value",   ParamSchema::Type::Double, true}
            };
            return s;
        }
    };

    class AutomationGetCurveMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            const auto paramId = p.getString("paramId", {});

            juce::Array<juce::var> pointList;
            for (const auto& pt : ctx.engine.getAutomation().getCurvePoints(trackId, paramId))
            {
                juce::DynamicObject::Ptr point(new juce::DynamicObject());
                point->setProperty("time", pt.time);
                point->setProperty("value", pt.value);
                pointList.add(point.get());
            }
            return pointList;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId", ParamSchema::Type::Int,    true},
                {"paramId", ParamSchema::Type::String, true}
            };
            return s;
        }
    };

    class AutomationRemovePointMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ctx.requireTrack(p.getInt("trackId", -1));
            enqueueAutomation(ctx, p, AudioCommand::Type::automationRemovePoint);
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",    ParamSchema::Type::Int,    true},
                {"paramId",    ParamSchema::Type::String, true},
                {"pointIndex", ParamSchema::Type::Int,    true}
            };
            return s;
        }
    };

    class AutomationClearMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ctx.requireTrack(p.getInt("trackId", -1));
            enqueueAutomation(ctx, p, AudioCommand::Type::automationClear);
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId", ParamSchema::Type::Int,    true},
                {"paramId", ParamSchema::Type::String, true}
            };
            return s;
        }
    };

    // Enumerates every automatable parameter of one track: the three base
    // parameters, every plugin parameter and every send's volume/pan/mute.
    // The display names reuse the UI's automationParamDisplayName (Engine.h).
    class AutomationGetParamsMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const int trackId = p.getInt("trackId", -1);
            auto* track = ctx.requireTrack(trackId);

            juce::Array<juce::var> paramList;
            const auto addParam = [&](const juce::String& paramId)
            {
                juce::DynamicObject::Ptr param(new juce::DynamicObject());
                param->setProperty("paramId", paramId);
                param->setProperty("name", automationParamDisplayName(ctx.engine, *track, paramId));
                paramList.add(param.get());
            };
            addParam("volume");
            addParam("pan");
            addParam("mute");

            const int numPlugins = track->getNumPlugins();
            for (int pluginIndex = 0; pluginIndex < numPlugins; ++pluginIndex)
            {
                if (auto* plugin = track->getPlugin(pluginIndex))
                {
                    const auto& parameters = plugin->getParameters();
                    for (int paramIndex = 0; paramIndex < parameters.size(); ++paramIndex)
                    {
                        juce::DynamicObject::Ptr param(new juce::DynamicObject());
                        const juce::String paramId = "plugin:" + juce::String(pluginIndex) + ":"
                                                     + juce::String(paramIndex);
                        param->setProperty("paramId", paramId);
                        param->setProperty("name", automationParamDisplayName(ctx.engine, *track, paramId));
                        paramList.add(param.get());
                    }
                }
            }

            const int numSends = track->getNumSends();
            for (int sendIndex = 0; sendIndex < numSends; ++sendIndex)
            {
                for (const char* suffix : {"volume", "pan", "mute"})
                {
                    juce::DynamicObject::Ptr param(new juce::DynamicObject());
                    const juce::String paramId = "send:" + juce::String(sendIndex) + ":" + suffix;
                    param->setProperty("paramId", paramId);
                    param->setProperty("name", automationParamDisplayName(ctx.engine, *track, paramId));
                    paramList.add(param.get());
                }
            }
            return paramList;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"trackId", ParamSchema::Type::Int, true}};
            return s;
        }
    };

    class AutomationClearTrackMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);

            AudioCommand cmd;
            cmd.type = AudioCommand::Type::automationClearTrack;
            cmd.trackId = trackId;
            if (!ctx.engine.enqueueCommand(std::move(cmd)))
                throw RpcError(RpcErrorCode::commandQueueFull, "Command queue full");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"trackId", ParamSchema::Type::Int, true}};
            return s;
        }
    };
}

void registerAutomationMethods(MethodRegistry& registry)
{
    registry.add<AutomationSetPointMethod>("automation.setPoint");
    registry.add<AutomationGetCurveMethod>("automation.getCurve");
    registry.add<AutomationRemovePointMethod>("automation.removePoint");
    registry.add<AutomationClearMethod>("automation.clear");
    registry.add<AutomationGetParamsMethod>("automation.getParams");
    registry.add<AutomationClearTrackMethod>("automation.clearTrack");
}
