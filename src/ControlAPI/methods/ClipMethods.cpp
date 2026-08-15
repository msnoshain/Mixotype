#include "../MethodRegistry.h"
#include "../ExecutionContext.h"
#include "../Params.h"
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"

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
                c->setProperty("muted", clip.muted);
                c->setProperty("reversed", clip.reversed);
                c->setProperty("fadeCurve", clip.fadeCurve);
                juce::Array<juce::var> env;
                for (const auto& pt : clip.gainEnvelope)
                {
                    juce::DynamicObject::Ptr e(new juce::DynamicObject());
                    e->setProperty("time", pt.time);
                    e->setProperty("gain", pt.gain);
                    env.add(e.get());
                }
                c->setProperty("envelope", env);
                c->setProperty("envelopeEnabled", clip.gainEnvelopeEnabled);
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

    class ClipSetMutedMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.setClipMutedOnTrack(trackId, p.getInt("clipIndex", 0),
                                                p.getBool("muted", true)))
                throw RpcError(RpcErrorCode::clipNotFound, "Clip index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,  true},
                {"clipIndex", ParamSchema::Type::Int,  true},
                {"muted",     ParamSchema::Type::Bool, false}
            };
            return s;
        }
    };

    class ClipSetReversedMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.setClipReversedOnTrack(trackId, p.getInt("clipIndex", 0),
                                                   p.getBool("reversed", true)))
                throw RpcError(RpcErrorCode::clipNotFound, "Clip index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,  true},
                {"clipIndex", ParamSchema::Type::Int,  true},
                {"reversed",  ParamSchema::Type::Bool, false}
            };
            return s;
        }
    };

    class ClipSetFadeCurveMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.setClipFadeCurveOnTrack(trackId, p.getInt("clipIndex", 0),
                                                    p.getInt("curve", 0)))
                throw RpcError(RpcErrorCode::clipNotFound, "Clip index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int, true},
                {"clipIndex", ParamSchema::Type::Int, true},
                {"curve",     ParamSchema::Type::Int, false}
            };
            return s;
        }
    };

    class ClipNormalizeMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.normalizeClipOnTrack(trackId, p.getInt("clipIndex", 0),
                                                 static_cast<float>(p.getDouble("targetDb", -1.0))))
                throw RpcError(RpcErrorCode::clipNotFound,
                               "Clip not found or has no loaded audio");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,    true},
                {"clipIndex", ParamSchema::Type::Int,    true},
                {"targetDb",  ParamSchema::Type::Double, false}
            };
            return s;
        }
    };

    class ClipCrossfadeMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.createCrossfadeOnTrack(trackId, p.getInt("clipIndexA", -1),
                                                   p.getInt("clipIndexB", -1)))
                throw RpcError(RpcErrorCode::clipNotFound,
                               "Clips must overlap to crossfade");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",    ParamSchema::Type::Int, true},
                {"clipIndexA", ParamSchema::Type::Int, true},
                {"clipIndexB", ParamSchema::Type::Int, true}
            };
            return s;
        }
    };

    class ClipSetEnvelopePointMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.setClipEnvelopePointOnTrack(trackId, p.getInt("clipIndex", -1),
                                                        p.getInt64("time", 0),
                                                        static_cast<float>(p.getDouble("gain", 1.0))))
                throw RpcError(RpcErrorCode::clipNotFound,
                               "Clip not found or point outside the clip");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,    true},
                {"clipIndex", ParamSchema::Type::Int,    true},
                {"time",      ParamSchema::Type::Int64,  true},
                {"gain",      ParamSchema::Type::Double, false}
            };
            return s;
        }
    };

    class ClipRemoveEnvelopePointMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.removeClipEnvelopePointOnTrack(trackId, p.getInt("clipIndex", -1),
                                                           p.getInt64("time", 0)))
                throw RpcError(RpcErrorCode::clipNotFound,
                               "Clip not found or no point at that time");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,   true},
                {"clipIndex", ParamSchema::Type::Int,   true},
                {"time",      ParamSchema::Type::Int64, true}
            };
            return s;
        }
    };

    class ClipClearEnvelopeMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.clearClipEnvelopeOnTrack(trackId, p.getInt("clipIndex", -1)))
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

    class ClipSetEnvelopeEnabledMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.setClipEnvelopeEnabledOnTrack(trackId, p.getInt("clipIndex", -1),
                                                          p.getBool("enabled", true)))
                throw RpcError(RpcErrorCode::clipNotFound, "Clip index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,  true},
                {"clipIndex", ParamSchema::Type::Int,  true},
                {"enabled",   ParamSchema::Type::Bool, false}
            };
            return s;
        }
    };

    class ClipStretchMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.stretchClipOnTrack(trackId, p.getInt("clipIndex", -1),
                                               p.getDouble("factor", 1.0)))
                throw RpcError(RpcErrorCode::clipNotFound,
                               "Clip not found, factor out of range (0.25-4) or no loaded audio");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,    true},
                {"clipIndex", ParamSchema::Type::Int,    true},
                {"factor",    ParamSchema::Type::Double, false}
            };
            return s;
        }
    };

    class ClipPitchShiftMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.pitchShiftClipOnTrack(trackId, p.getInt("clipIndex", -1),
                                                  p.getDouble("semitones", 0.0)))
                throw RpcError(RpcErrorCode::clipNotFound,
                               "Clip not found, semitones out of range (-12..12) or no loaded audio");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,    true},
                {"clipIndex", ParamSchema::Type::Int,    true},
                {"semitones", ParamSchema::Type::Double, false}
            };
            return s;
        }
    };

    class ClipSplitMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            const int clipIndex = p.getInt("clipIndex", -1);
            const auto splitTime = p.getInt64("splitTime", 0);
            const int newIndex = ctx.engine.splitClipOnTrack(trackId, clipIndex, splitTime);
            if (newIndex < 0)
                throw RpcError(RpcErrorCode::clipNotFound,
                               "Split position outside the clip");
            juce::DynamicObject::Ptr result(new juce::DynamicObject());
            result->setProperty("newClipIndex", newIndex);
            return result.get();
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,   true},
                {"clipIndex", ParamSchema::Type::Int,   true},
                {"splitTime", ParamSchema::Type::Int64, true}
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
    registry.add<ClipSetMutedMethod>("clip.setMuted");
    registry.add<ClipSetReversedMethod>("clip.setReversed");
    registry.add<ClipSetFadeCurveMethod>("clip.setFadeCurve");
    registry.add<ClipNormalizeMethod>("clip.normalize");
    registry.add<ClipCrossfadeMethod>("clip.crossfade");
    registry.add<ClipSetEnvelopePointMethod>("clip.setEnvelopePoint");
    registry.add<ClipRemoveEnvelopePointMethod>("clip.removeEnvelopePoint");
    registry.add<ClipClearEnvelopeMethod>("clip.clearEnvelope");
    registry.add<ClipSetEnvelopeEnabledMethod>("clip.setEnvelopeEnabled");
    registry.add<ClipStretchMethod>("clip.stretch");
    registry.add<ClipPitchShiftMethod>("clip.pitchShift");
    registry.add<ClipSplitMethod>("clip.split");
}
