#include "../MethodRegistry.h"
#include "../ExecutionContext.h"
#include "../Params.h"
#include "../../App/ProjectManager.h"

// project.* - project lifecycle (new/save/load/export). Heavy operations are
// delegated to ProjectManager, which requires the transport stopped; failures
// surface as -32603 with the manager's human-readable message.
namespace
{
    // Maps a ProjectManager Result to the response; throws on failure.
    juce::var checkResult(const juce::Result& result)
    {
        if (result.failed())
            throw RpcError(RpcErrorCode::internalError, result.getErrorMessage());
        return true;
    }

    class NewProjectMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            return checkResult(ctx.projectManager.newProject(
                p.getDouble("sampleRate", 0.0),
                static_cast<int>(p.getInt64("bitDepth", 32))));
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"sampleRate", ParamSchema::Type::Double, false},
                {"bitDepth",   ParamSchema::Type::Int64,  false}
            };
            return s;
        }
    };

    class SaveProjectMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const auto path = p.getString("path", {});
            if (path.isEmpty())
                throw RpcError(RpcErrorCode::invalidParams, "Missing path");
            return checkResult(ctx.projectManager.save(juce::File(path)));
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"path", ParamSchema::Type::String, true}};
            return s;
        }
    };

    class LoadProjectMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const auto path = p.getString("path", {});
            if (path.isEmpty())
                throw RpcError(RpcErrorCode::invalidParams, "Missing path");
            return checkResult(ctx.projectManager.load(juce::File(path)));
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"path", ParamSchema::Type::String, true}};
            return s;
        }
    };

    class ExportProjectMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const auto path = p.getString("path", {});
            if (path.isEmpty())
                throw RpcError(RpcErrorCode::invalidParams, "Missing path");

            ProjectManager::ExportOptions options;
            options.durationSamples = p.getInt64("duration", -1);
            const auto range = p.getString("range", "project");
            if (range == "loop")
                options.useLoopRange = true;
            else if (range != "project")
                throw RpcError(RpcErrorCode::invalidParams, "range must be \"project\" or \"loop\"");
            options.bitDepth = static_cast<int>(p.getInt64("bitDepth", 0));
            options.sampleRate = p.getDouble("sampleRate", 0.0);
            options.realTime = p.getBool("realTime", false);
            options.muteOutput = p.getBool("mute", false);
            return checkResult(ctx.projectManager.exportAudio(juce::File(path), options));
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"path",       ParamSchema::Type::String, true},
                {"duration",   ParamSchema::Type::Int64,  false},
                {"range",      ParamSchema::Type::String, false},
                {"bitDepth",   ParamSchema::Type::Int64,  false},
                {"sampleRate", ParamSchema::Type::Double, false},
                {"realTime",   ParamSchema::Type::Bool,   false},
                {"mute",       ParamSchema::Type::Bool,   false}
            };
            return s;
        }
    };

    class GetProjectInfoMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("name", ctx.projectManager.getProjectName());
            info->setProperty("path", ctx.projectManager.getCurrentFile().getFullPathName());
            info->setProperty("length", static_cast<juce::int64>(ctx.projectManager.getProjectLength()));
            info->setProperty("sampleRate", ctx.projectManager.getProjectSampleRate());
            info->setProperty("bitDepth", ctx.projectManager.getBitDepth());
            info->setProperty("trackCount", ctx.engine.getNumTracks());
            info->setProperty("dirty", ctx.projectManager.isDirty());
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class RenameProjectMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ctx.projectManager.setProjectName(p.getString("name", {}));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"name", ParamSchema::Type::String, true}};
            return s;
        }
    };

    class GetProjectLoadStatusMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            // AI workflow: project.load returns as soon as the UI is usable;
            // the clip audio keeps loading in the background. Poll this until
            // fullyLoaded before starting to mix.
            juce::DynamicObject::Ptr status(new juce::DynamicObject());
            const int pendingClips = ctx.projectManager.getPendingClipCount();
            const int pendingPlugins = ctx.projectManager.getPendingPluginCount();
            status->setProperty("fullyLoaded", pendingClips == 0 && pendingPlugins == 0);
            status->setProperty("pendingClips", pendingClips);
            status->setProperty("pendingPlugins", pendingPlugins);
            return status.get();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };
}

void registerProjectMethods(MethodRegistry& registry)
{
    registry.add<NewProjectMethod>("project.new");
    registry.add<SaveProjectMethod>("project.save");
    registry.add<LoadProjectMethod>("project.load");
    registry.add<ExportProjectMethod>("project.export");
    registry.add<GetProjectInfoMethod>("project.getInfo");
    registry.add<RenameProjectMethod>("project.rename");
    registry.add<GetProjectLoadStatusMethod>("project.getLoadStatus");
}
