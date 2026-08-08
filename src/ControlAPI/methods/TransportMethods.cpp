#include "../MethodRegistry.h"
#include "../ExecutionContext.h"
#include "../Params.h"
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"

// transport.* - transport control (play/stop/pause, position, tempo, loop,
// time signature). Pure pass-throughs to the engine's atomics; no domain
// errors are possible here beyond the parameter contract.
namespace
{
    class PlayMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            ctx.engine.play();
            return true;
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class StopMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            ctx.engine.stop();
            return true;
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class PauseMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            ctx.engine.pause();
            return true;
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class SetPositionMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ctx.engine.setPosition(p.getInt64("position", 0));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"position", ParamSchema::Type::Int64, true}};
            return s;
        }
    };

    class GetPositionMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            return juce::var(static_cast<juce::int64>(ctx.engine.getPosition()));
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class SetBpmMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            ctx.engine.setBPM(p.getDouble("bpm", 120.0));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"bpm", ParamSchema::Type::Double, false}};
            return s;
        }
    };

    class SetLoopRegionMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            ctx.engine.setLoopRegion(p.getInt64("start", 0), p.getInt64("end", 0));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"start", ParamSchema::Type::Int64, true},
                {"end",   ParamSchema::Type::Int64, true}
            };
            return s;
        }
    };

    class SetLoopEnabledMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            ctx.engine.setLoopEnabled(p.getBool("enabled", true));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"enabled", ParamSchema::Type::Bool, false}};
            return s;
        }
    };

    class GetLoopInfoMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("enabled", ctx.engine.isLoopEnabled());
            info->setProperty("start", static_cast<juce::int64>(ctx.engine.getLoopStart()));
            info->setProperty("end", static_cast<juce::int64>(ctx.engine.getLoopEnd()));
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class SetTimeSignatureMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            ctx.engine.setTimeSignature(p.getInt("num", 4), p.getInt("den", 4));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"num", ParamSchema::Type::Int, false},
                {"den", ParamSchema::Type::Int, false}
            };
            return s;
        }
    };

    class GetBpmMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            return ctx.engine.getBPM();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class GetTimeSignatureMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("num", ctx.engine.getTimeSignatureNum());
            info->setProperty("den", ctx.engine.getTimeSignatureDen());
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    // Aggregate read: one call returns the whole transport state instead of
    // three separate RPCs (getPosition / getLoopInfo / getBPM + project length).
    class GetTransportInfoMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("playing", ctx.engine.isPlaying());
            info->setProperty("position", static_cast<juce::int64>(ctx.engine.getPosition()));
            info->setProperty("bpm", ctx.engine.getBPM());

            juce::DynamicObject::Ptr timeSig(new juce::DynamicObject());
            timeSig->setProperty("num", ctx.engine.getTimeSignatureNum());
            timeSig->setProperty("den", ctx.engine.getTimeSignatureDen());
            info->setProperty("timeSig", timeSig.get());

            juce::DynamicObject::Ptr loop(new juce::DynamicObject());
            loop->setProperty("enabled", ctx.engine.isLoopEnabled());
            loop->setProperty("start", static_cast<juce::int64>(ctx.engine.getLoopStart()));
            loop->setProperty("end", static_cast<juce::int64>(ctx.engine.getLoopEnd()));
            info->setProperty("loop", loop.get());

            info->setProperty("projectLength", static_cast<juce::int64>(ctx.projectManager.getProjectLength()));
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };
}

void registerTransportMethods(MethodRegistry& registry)
{
    registry.add<PlayMethod>("transport.play");
    registry.add<StopMethod>("transport.stop");
    registry.add<PauseMethod>("transport.pause");
    registry.add<SetPositionMethod>("transport.setPosition");
    registry.add<GetPositionMethod>("transport.getPosition");
    registry.add<SetBpmMethod>("transport.setBPM");
    registry.add<GetBpmMethod>("transport.getBPM");
    registry.add<SetLoopRegionMethod>("transport.setLoopRegion");
    registry.add<SetLoopEnabledMethod>("transport.setLoopEnabled");
    registry.add<GetLoopInfoMethod>("transport.getLoopInfo");
    registry.add<SetTimeSignatureMethod>("transport.setTimeSignature");
    registry.add<GetTimeSignatureMethod>("transport.getTimeSignature");
    registry.add<GetTransportInfoMethod>("transport.getInfo");
}
