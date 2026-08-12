#include "../MethodRegistry.h"
#include "../ExecutionContext.h"
#include "../Params.h"
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"
#include "../../Utils/AudioFileUtils.h"

// clip.* - audio clips. Clips are timeline objects hosted by a track (their
// immutable snapshots live on the track), so every method locates one via
// trackId + clipIndex - the same positioning scheme as automation.*. The
// audio data is loaded on the control thread (never on the audio thread).
namespace
{
    // Bounds-checks a clip index against the track; throws -32003.
    void requireClipIndex(ExecutionContext& ctx, Track* track, int clipIndex)
    {
        if (clipIndex < 0 || clipIndex >= track->getClipCount())
            throw RpcError(RpcErrorCode::clipNotFound, "Clip index out of range");
    }

    class ClipListMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const int trackId = p.getInt("trackId", -1);
            auto* track = ctx.requireTrack(trackId);

            juce::Array<juce::var> clipList;
            const auto clips = track->getClips();
            for (int i = 0; i < (int) clips.size(); ++i)
            {
                const auto& clip = clips[i];
                juce::DynamicObject::Ptr c(new juce::DynamicObject());
                c->setProperty("index", i);
                c->setProperty("filePath", clip.filePath);
                c->setProperty("start", clip.startTime);
                c->setProperty("length", clip.length);
                c->setProperty("level", clip.level);
                c->setProperty("fadeIn", static_cast<juce::int64>(clip.fadeInSamples));
                c->setProperty("fadeOut", static_cast<juce::int64>(clip.fadeOutSamples));
                clipList.add(c.get());
            }
            return clipList;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"trackId", ParamSchema::Type::Int, true}};
            return s;
        }
    };

    class ClipImportMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            auto* track = ctx.requireTrack(trackId);
            if (track->getType() == Track::Type::Group || track->getType() == Track::Type::FX)
                throw RpcError(RpcErrorCode::trackCannotHoldClips,
                               "Group and FX tracks cannot hold clips");

            const auto filePath = p.getString("filePath", {});
            if (filePath.isEmpty())
                throw RpcError(RpcErrorCode::invalidParams, "Missing filePath");
            // Shared import path: copies the original into the project Audio/
            // folder and resamples to the playback sample rate (SRC cache).
            const int clipIndex = ctx.projectManager.importClip(
                trackId, juce::File(filePath), p.getInt64("startTime", 0),
                static_cast<float>(p.getDouble("level", 1.0)));
            if (clipIndex < 0)
                throw RpcError(RpcErrorCode::audioFileLoadFailed, "Cannot load audio file: " + filePath);
            return static_cast<juce::int64>(clipIndex);
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,    true},
                {"filePath",  ParamSchema::Type::String, true},
                {"startTime", ParamSchema::Type::Int64,  false},
                {"level",     ParamSchema::Type::Double, false}
            };
            return s;
        }
    };

    class ClipRemoveMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.removeClipFromTrack(trackId, p.getInt("clipIndex", 0)))
                throw RpcError(RpcErrorCode::clipNotFound, "Clip index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int, true},
                {"clipIndex", ParamSchema::Type::Int, true}
            };
            return s;
        }
    };

    class ClipMoveMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            auto* track = ctx.requireTrack(trackId);
            const int clipIndex = p.getInt("clipIndex", -1);
            const auto startTime = p.getInt64("startTime", 0);

            const auto clips = track->getClips();
            requireClipIndex(ctx, track, clipIndex);
            // Move is a resize keeping the length (start+length swapped in one
            // atomic update, so the audio thread never sees an intermediate).
            if (!ctx.engine.resizeClipOnTrack(trackId, clipIndex, startTime, clips[clipIndex].length))
                throw RpcError(RpcErrorCode::clipNotFound, "Clip index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,   true},
                {"clipIndex", ParamSchema::Type::Int,   true},
                {"startTime", ParamSchema::Type::Int64, true}
            };
            return s;
        }
    };

    class ClipResizeMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.resizeClipOnTrack(trackId, p.getInt("clipIndex", -1),
                                              p.getInt64("startTime", 0), p.getInt64("length", -1)))
                throw RpcError(RpcErrorCode::clipNotFound, "Clip index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,   true},
                {"clipIndex", ParamSchema::Type::Int,   true},
                {"startTime", ParamSchema::Type::Int64, true},
                {"length",    ParamSchema::Type::Int64, true}
            };
            return s;
        }
    };

    class ClipSetLevelMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.setClipLevelOnTrack(trackId, p.getInt("clipIndex", 0),
                                                static_cast<float>(p.getDouble("level", 1.0))))
                throw RpcError(RpcErrorCode::clipNotFound, "Clip index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,    true},
                {"clipIndex", ParamSchema::Type::Int,    true},
                {"level",     ParamSchema::Type::Double, false}
            };
            return s;
        }
    };

    class ClipSetFadesMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.setClipFadesOnTrack(trackId, p.getInt("clipIndex", 0),
                                                static_cast<int>(p.getInt64("fadeIn", 0)),
                                                static_cast<int>(p.getInt64("fadeOut", 0))))
                throw RpcError(RpcErrorCode::clipNotFound, "Clip index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,   true},
                {"clipIndex", ParamSchema::Type::Int,   true},
                {"fadeIn",    ParamSchema::Type::Int64, false},
                {"fadeOut",   ParamSchema::Type::Int64, false}
            };
            return s;
        }
    };
}

void registerClipMethods(MethodRegistry& registry)
{
    registry.add<ClipListMethod>("clip.list");
    registry.add<ClipImportMethod>("clip.import");
    registry.add<ClipRemoveMethod>("clip.remove");
    registry.add<ClipMoveMethod>("clip.move");
    registry.add<ClipResizeMethod>("clip.resize");
    registry.add<ClipSetLevelMethod>("clip.setLevel");
    registry.add<ClipSetFadesMethod>("clip.setFades");
}
