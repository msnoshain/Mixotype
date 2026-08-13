#include "../MethodRegistry.h"
#include "../ExecutionContext.h"
#include "../Params.h"
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"
#include "../../PluginHost/PluginFactory.h"

// track.* - track lifecycle, parameters, routing, sends and plugin-chain
// attachment. Clip operations live in clip.* (see ClipMethods.cpp); plugin
// parameter/ordering operations in plugin.*.
namespace
{
    class CreateTrackMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const auto type = Track::typeFromString(p.getString("type", "audio"));
            auto* track = ctx.engine.addTrack(type);
            return track->getId();
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"type", ParamSchema::Type::String, false}};
            return s;
        }
    };

    class DeleteTrackMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            ctx.engine.removeTrack(p.getInt("trackId", -1));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"trackId", ParamSchema::Type::Int, true}};
            return s;
        }
    };

    class GetTrackInfoMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const int trackId = p.getInt("trackId", -1);
            auto* track = ctx.requireTrack(trackId);

            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("id", track->getId());
            info->setProperty("type", Track::typeToString(track->getType()));
            info->setProperty("mode", Track::modeToString(track->getWorkingMode()));
            info->setProperty("volume", track->getVolume());
            info->setProperty("pan", track->getPan());
            info->setProperty("muted", track->isMuted());
            info->setProperty("soloed", track->isSoloed());
            info->setProperty("color", static_cast<juce::int64>(track->getColors().base.getARGB()));
            info->setProperty("numPlugins", track->getNumPlugins());
            info->setProperty("outputTarget", ctx.engine.getTrackOutput(trackId));
            info->setProperty("numSends", track->getNumSends());
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"trackId", ParamSchema::Type::Int, true}};
            return s;
        }
    };

    // The four fader switches share the shape (track + one value); only the
    // parameter name differs. Each is its own class so the contract stays
    // explicit per method.
    class SetVolumeMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            auto* track = ctx.requireTrack(p.getInt("trackId", -1));
            track->setVolume(static_cast<float>(p.getDouble("volume", 1.0)));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId", ParamSchema::Type::Int,    true},
                {"volume",  ParamSchema::Type::Double, false}
            };
            return s;
        }
    };

    class SetPanMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            auto* track = ctx.requireTrack(p.getInt("trackId", -1));
            track->setPan(static_cast<float>(p.getDouble("pan", 0.0)));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId", ParamSchema::Type::Int,    true},
                {"pan",     ParamSchema::Type::Double, false}
            };
            return s;
        }
    };

    class SetMuteMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            auto* track = ctx.requireTrack(p.getInt("trackId", -1));
            track->setMute(p.getBool("muted", false));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId", ParamSchema::Type::Int,  true},
                {"muted",   ParamSchema::Type::Bool, false}
            };
            return s;
        }
    };

    class SetSoloMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            auto* track = ctx.requireTrack(p.getInt("trackId", -1));
            track->setSolo(p.getBool("solo", false));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId", ParamSchema::Type::Int,  true},
                {"solo",    ParamSchema::Type::Bool, false}
            };
            return s;
        }
    };

    class SetModeMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            auto* track = ctx.requireTrack(p.getInt("trackId", -1));
            // Only audio tracks carry a working mode: group / FX / MIDI tracks
            // are always-stereo buses fed by other tracks' stereo output.
            if (track->getType() != Track::Type::Audio)
                throw RpcError(RpcErrorCode::invalidMode,
                               "Only audio tracks have a working mode");
            const auto modeStr = p.getString("mode", {}).toLowerCase();
            if (modeStr != "mono" && modeStr != "stereo")
                throw RpcError(RpcErrorCode::invalidMode,
                               "mode must be \"mono\" or \"stereo\"");
            track->setWorkingMode(modeStr == "mono" ? Track::WorkingMode::Mono
                                                    : Track::WorkingMode::Stereo);
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId", ParamSchema::Type::Int,    true},
                {"mode",    ParamSchema::Type::String, true}
            };
            return s;
        }
    };

    class SetOutputMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId); // validate existence; engine re-checks the target
            ctx.engine.setTrackOutput(trackId, p.getInt("outputTargetId", -1));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",         ParamSchema::Type::Int, true},
                {"outputTargetId",  ParamSchema::Type::Int, false}
            };
            return s;
        }
    };

    class AddSendMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            const int index = ctx.engine.addSendToTrack(trackId, p.getInt("targetId", -1));
            if (index < 0)
                throw RpcError(RpcErrorCode::invalidSendTarget, "Invalid send destination");
            return index;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",  ParamSchema::Type::Int, true},
                {"targetId", ParamSchema::Type::Int, true}
            };
            return s;
        }
    };

    class RemoveSendMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.removeSendFromTrack(trackId, p.getInt("sendIndex", 0)))
                throw RpcError(RpcErrorCode::sendNotFound, "Send index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int, true},
                {"sendIndex", ParamSchema::Type::Int, true}
            };
            return s;
        }
    };

    class SetSendTargetMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            if (!ctx.engine.setSendTargetOnTrack(trackId, p.getInt("sendIndex", 0), p.getInt("targetId", -1)))
                throw RpcError(RpcErrorCode::invalidSendTarget, "Invalid send target or index");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int, true},
                {"sendIndex", ParamSchema::Type::Int, true},
                {"targetId",  ParamSchema::Type::Int, true}
            };
            return s;
        }
    };

    class GetSendsMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const int trackId = p.getInt("trackId", -1);
            auto* track = ctx.requireTrack(trackId);

            // SendEntryView is a lock-protected snapshot of the heap atomics;
            // volume/pan/muted are read here so clients see the current levels.
            juce::Array<juce::var> sendList;
            const auto views = track->getSendEntryViews();
            for (int i = 0; i < (int) views.size(); ++i)
            {
                juce::DynamicObject::Ptr s(new juce::DynamicObject());
                s->setProperty("index", i);
                s->setProperty("target", views[i].targetId);
                s->setProperty("volume", views[i].volume != nullptr
                                             ? views[i].volume->load(std::memory_order_relaxed)
                                             : 1.0);
                s->setProperty("pan", views[i].pan != nullptr
                                          ? views[i].pan->load(std::memory_order_relaxed)
                                          : 0.0);
                s->setProperty("muted", views[i].muted != nullptr
                                            ? views[i].muted->load(std::memory_order_relaxed)
                                            : false);
                sendList.add(s.get());
            }
            return sendList;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"trackId", ParamSchema::Type::Int, true}};
            return s;
        }
    };

    class SetSendVolumeMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            auto* track = ctx.requireTrack(trackId);
            if (!track->setSendVolume(p.getInt("sendIndex", 0),
                                      static_cast<float>(p.getDouble("volume", 1.0))))
                throw RpcError(RpcErrorCode::sendNotFound, "Send index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,    true},
                {"sendIndex", ParamSchema::Type::Int,    true},
                {"volume",    ParamSchema::Type::Double, false}
            };
            return s;
        }
    };

    class SetSendPanMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            auto* track = ctx.requireTrack(trackId);
            if (!track->setSendPan(p.getInt("sendIndex", 0),
                                   static_cast<float>(p.getDouble("pan", 0.0))))
                throw RpcError(RpcErrorCode::sendNotFound, "Send index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,    true},
                {"sendIndex", ParamSchema::Type::Int,    true},
                {"pan",       ParamSchema::Type::Double, false}
            };
            return s;
        }
    };

    class SetSendMuteMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            auto* track = ctx.requireTrack(trackId);
            if (!track->setSendMute(p.getInt("sendIndex", 0), p.getBool("muted", false)))
                throw RpcError(RpcErrorCode::sendNotFound, "Send index out of range");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",   ParamSchema::Type::Int,  true},
                {"sendIndex", ParamSchema::Type::Int,  true},
                {"muted",     ParamSchema::Type::Bool, false}
            };
            return s;
        }
    };

    class ListTracksMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            juce::Array<juce::var> trackList;
            for (auto* track : ctx.engine.getAllTracks())
            {
                juce::DynamicObject::Ptr info(new juce::DynamicObject());
                info->setProperty("id", track->getId());
                info->setProperty("name", track->getName());
                info->setProperty("type", Track::typeToString(track->getType()));
                info->setProperty("mode", Track::modeToString(track->getWorkingMode()));
                trackList.add(info.get());
            }
            return trackList;
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class GetTrackLevelsMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            auto* track = ctx.requireTrack(p.getInt("trackId", -1));
            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("outputPeak", track->getOutputPeak());
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"trackId", ParamSchema::Type::Int, true}};
            return s;
        }
    };

    class SetColorMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            auto* track = ctx.requireTrack(p.getInt("trackId", -1));
            const auto color = static_cast<juce::uint32>(p.getInt64("color", 0xFF4FC3F7));
            track->setColor(juce::Colour(color));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId", ParamSchema::Type::Int,   true},
                {"color",   ParamSchema::Type::Int64, false}
            };
            return s;
        }
    };

    class GetColorsMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            auto* track = ctx.requireTrack(p.getInt("trackId", -1));

            const auto& colors = track->getColors();
            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("base", static_cast<juce::int64>(colors.base.getARGB()));
            info->setProperty("waveform", static_cast<juce::int64>(colors.waveform.getARGB()));
            info->setProperty("waveformLine", static_cast<juce::int64>(colors.waveformLine.getARGB()));
            info->setProperty("trackBackground", static_cast<juce::int64>(colors.trackBackground.getARGB()));
            info->setProperty("trackHeader", static_cast<juce::int64>(colors.trackHeader.getARGB()));
            info->setProperty("faderAccent", static_cast<juce::int64>(colors.faderAccent.getARGB()));
            info->setProperty("muted", static_cast<juce::int64>(colors.muted.getARGB()));
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"trackId", ParamSchema::Type::Int, true}};
            return s;
        }
    };

    class AddPluginMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            const auto pluginPath = p.getString("pluginPath", {});
            // "chain": "pre" (default) appends to the pre-fader chain,
            // "post" to the post-fader chain.
            const bool postFader = p.getString("chain", "pre") == "post";

            auto plugin = ctx.pluginFactory.createPlugin(pluginPath);
            if (plugin == nullptr)
                throw RpcError(RpcErrorCode::pluginLoadFailed, "Failed to load plugin: " + pluginPath);

            const auto pluginId = ctx.pluginFactory.findPluginId(pluginPath);
            const int index = postFader
                ? ctx.engine.addPostFaderPluginToTrack(trackId, std::move(plugin), pluginId)
                : ctx.engine.addPluginInstanceToTrack(trackId, std::move(plugin), pluginId);
            if (index < 0)
                throw RpcError(RpcErrorCode::internalError, "Failed to attach plugin to track");
            return index;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",    ParamSchema::Type::Int,    true},
                {"pluginPath", ParamSchema::Type::String, true},
                {"chain",      ParamSchema::Type::String, false}
            };
            return s;
        }
    };

    class RemovePluginMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            ctx.requireTrack(trackId);
            const bool postFader = p.getString("chain", "pre") == "post";
            if (postFader)
                ctx.engine.removePostFaderPluginFromTrack(trackId, p.getInt("pluginIndex", 0));
            else
                ctx.engine.removePluginFromTrack(trackId, p.getInt("pluginIndex", 0));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",     ParamSchema::Type::Int, true},
                {"pluginIndex", ParamSchema::Type::Int, true},
                {"chain",       ParamSchema::Type::String, false}
            };
            return s;
        }
    };

    class RenameTrackMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            auto* track = ctx.requireTrack(p.getInt("trackId", -1));
            track->setName(p.getString("name", {}));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId", ParamSchema::Type::Int,    true},
                {"name",    ParamSchema::Type::String, true}
            };
            return s;
        }
    };
}

void registerTrackMethods(MethodRegistry& registry)
{
    registry.add<CreateTrackMethod>("track.create");
    registry.add<DeleteTrackMethod>("track.delete");
    registry.add<GetTrackInfoMethod>("track.getInfo");
    registry.add<SetVolumeMethod>("track.setVolume");
    registry.add<SetPanMethod>("track.setPan");
    registry.add<SetMuteMethod>("track.setMute");
    registry.add<SetSoloMethod>("track.setSolo");
    registry.add<SetModeMethod>("track.setMode");
    registry.add<SetOutputMethod>("track.setOutput");
    registry.add<AddSendMethod>("track.addSend");
    registry.add<RemoveSendMethod>("track.removeSend");
    registry.add<SetSendTargetMethod>("track.setSendTarget");
    registry.add<GetSendsMethod>("track.getSends");
    registry.add<SetSendVolumeMethod>("track.setSendVolume");
    registry.add<SetSendPanMethod>("track.setSendPan");
    registry.add<SetSendMuteMethod>("track.setSendMute");
    registry.add<SetColorMethod>("track.setColor");
    registry.add<GetColorsMethod>("track.getColors");
    registry.add<AddPluginMethod>("track.addPlugin");
    registry.add<RemovePluginMethod>("track.removePlugin");
    registry.add<RenameTrackMethod>("track.rename");
    registry.add<ListTracksMethod>("track.list");
    registry.add<GetTrackLevelsMethod>("track.getLevels");
}
