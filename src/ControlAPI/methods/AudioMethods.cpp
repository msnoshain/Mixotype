#include "../MethodRegistry.h"
#include "../ExecutionContext.h"
#include "../Params.h"
#include "../AudioMonitor.h"
#include "../../Audio/Engine.h"

// audio.* - master-output monitoring. The monitor is an optional dependency
// (wired up by the application after startup); while it is missing every call
// fails with -32603 - a startup-order state, not a client error.
namespace
{
    // Returns the monitor or throws -32603.
    AudioMonitor& requireMonitor(ExecutionContext& ctx)
    {
        auto* monitor = ctx.getAudioMonitor();
        if (monitor == nullptr)
            throw RpcError(RpcErrorCode::internalError, "Audio monitor not available");
        return *monitor;
    }

    class StartMonitorMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            requireMonitor(ctx).startMonitoring(p.getInt("channels", 2), p.getInt("sampleRate", 44100));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"channels",   ParamSchema::Type::Int, false},
                {"sampleRate", ParamSchema::Type::Int, false}
            };
            return s;
        }
    };

    class StopMonitorMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            requireMonitor(ctx).stopMonitoring();
            return true;
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class GetBufferStatsMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            const auto stats = requireMonitor(ctx).getStats();
            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("availableToRead", static_cast<juce::int64>(stats.availableToRead));
            info->setProperty("availableToWrite", static_cast<juce::int64>(stats.availableToWrite));
            info->setProperty("overflowCount", static_cast<juce::int64>(stats.overflowCount));
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class GetMonitorInfoMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            auto& monitor = requireMonitor(ctx);
            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("channels", monitor.getChannels());
            info->setProperty("sampleRate", monitor.getSampleRate());
            info->setProperty("capacity", static_cast<juce::int64>(monitor.getCapacity()));
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class GetMasterLevelsMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("outputPeak", ctx.engine.getMasterPeak());
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };
}

void registerAudioMethods(MethodRegistry& registry)
{
    registry.add<StartMonitorMethod>("audio.startMonitor");
    registry.add<StopMonitorMethod>("audio.stopMonitor");
    registry.add<GetBufferStatsMethod>("audio.getBufferStats");
    registry.add<GetMonitorInfoMethod>("audio.getMonitorInfo");
    registry.add<GetMasterLevelsMethod>("audio.getLevels");
}
