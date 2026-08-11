#include "../MethodRegistry.h"
#include "../ExecutionContext.h"
#include "../Params.h"
#include "../../Audio/Engine.h"
#include "../../App/ProjectManager.h"
#include "../../PluginHost/PluginFactory.h"

// plugin.* - plugin parameters, bypass and chain order. Every method locates
// the plugin via trackId + pluginIndex (trackId is required; see
// docs/ControlApi.md §10 D6). For backward compatibility the legacy "pluginId"
// key is accepted as an alias of pluginIndex. The optional "chain" parameter
// ("pre" / "post", default "pre") selects the track's pre-fader or post-fader
// chain.
namespace
{
    // Resolves the plugin index, accepting the legacy "pluginId" alias; at
    // least one of the two keys must be present (contract checked here since
    // the schema declares both optional).
    int resolvePluginIndex(const Params& p)
    {
        if (p.has("pluginIndex"))
            return p.getInt("pluginIndex", 0);
        return p.getInt("pluginId", 0);
    }

    // "chain" -> post-fader selection: "post" selects the post-fader chain,
    // anything else (including absent) the pre-fader chain.
    bool isPostChain(const Params& p)
    {
        return p.getString("chain", "pre") == "post";
    }

    const ParamSchema chainSchema()
    {
        return {"chain", ParamSchema::Type::String, false};
    }

    class PluginGetParametersMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const int trackId = p.getInt("trackId", -1);
            auto* plugin = ctx.requirePlugin(trackId, resolvePluginIndex(p), isPostChain(p));

            juce::Array<juce::var> paramList;
            const auto& parameters = plugin->getParameters();
            for (int i = 0; i < parameters.size(); ++i)
            {
                auto* parameter = parameters[i];
                juce::DynamicObject::Ptr param(new juce::DynamicObject());
                param->setProperty("index", i);
                param->setProperty("name", parameter->getName(100));
                param->setProperty("value", parameter->getValue());
                param->setProperty("defaultValue", parameter->getDefaultValue());
                paramList.add(param.get());
            }
            return paramList;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",     ParamSchema::Type::Int, true},
                {"pluginIndex", ParamSchema::Type::Int, false},
                {"pluginId",    ParamSchema::Type::Int, false},
                chainSchema()
            };
            return s;
        }
    };

    class PluginSetParameterMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            const int pluginIndex = resolvePluginIndex(p);
            const bool postFader = isPostChain(p);
            const float value = static_cast<float>(p.getDouble("value", 0.0));

            auto* param = ctx.requirePluginParam(trackId, pluginIndex, p.getInt("paramIndex", 0),
                                                 postFader);
            param->setValue(value);
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",     ParamSchema::Type::Int,    true},
                {"pluginIndex", ParamSchema::Type::Int,    false},
                {"pluginId",    ParamSchema::Type::Int,    false},
                {"paramIndex",  ParamSchema::Type::Int,    true},
                {"value",       ParamSchema::Type::Double, true},
                chainSchema()
            };
            return s;
        }
    };

    class PluginBypassMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            const int pluginIndex = resolvePluginIndex(p);
            const bool postFader = isPostChain(p);
            ctx.requirePlugin(trackId, pluginIndex, postFader);
            if (postFader)
                ctx.engine.setPostFaderPluginBypass(trackId, pluginIndex, p.getBool("bypass", true));
            else
                ctx.engine.setPluginBypass(trackId, pluginIndex, p.getBool("bypass", true));
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",     ParamSchema::Type::Int,  true},
                {"pluginIndex", ParamSchema::Type::Int,  false},
                {"pluginId",    ParamSchema::Type::Int,  false},
                {"bypass",      ParamSchema::Type::Bool, false},
                chainSchema()
            };
            return s;
        }
    };

    class PluginUnbypassMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const int trackId = p.getInt("trackId", -1);
            const int pluginIndex = resolvePluginIndex(p);
            const bool postFader = isPostChain(p);
            ctx.requirePlugin(trackId, pluginIndex, postFader);
            if (postFader)
                ctx.engine.setPostFaderPluginBypass(trackId, pluginIndex, false);
            else
                ctx.engine.setPluginBypass(trackId, pluginIndex, false);
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",     ParamSchema::Type::Int, true},
                {"pluginIndex", ParamSchema::Type::Int, false},
                {"pluginId",    ParamSchema::Type::Int, false},
                chainSchema()
            };
            return s;
        }
    };

    class PluginListMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            const int trackId = p.getInt("trackId", -1);
            auto* track = ctx.requireTrack(trackId);

            // Both chains are returned in one list: the pre-fader chain first
            // ("pre"), then the post-fader chain ("post"). `index` is the
            // position WITHIN the chain - methods addressing a plugin take
            // the matching (chain, pluginIndex) pair.
            const auto& scanned = ctx.pluginFactory.getScanner().getPluginList();
            const auto appendPlugin = [&scanned](juce::Array<juce::var>& out,
                                                 Track& t, int i, const juce::String& chain)
            {
                juce::DynamicObject::Ptr plugin(new juce::DynamicObject());
                plugin->setProperty("index", i);
                plugin->setProperty("chain", chain);
                auto* instance = chain == "post" ? t.getPostFaderPlugin(i) : t.getPlugin(i);
                const auto pluginId = chain == "post" ? t.getPostFaderPluginId(i) : t.getPluginId(i);
                // Project-open skeletons have no instance until the deferred
                // instantiation finishes (name/params empty, loading true).
                plugin->setProperty("name", instance != nullptr ? instance->getName() : juce::String());
                plugin->setProperty("id", pluginId);
                plugin->setProperty("loading", chain == "post"
                                                    ? t.isPostFaderPluginLoading(i)
                                                    : t.isPluginLoading(i));
                plugin->setProperty("bypassed", chain == "post"
                                                    ? t.isPostFaderPluginBypassed(i)
                                                    : t.isPluginBypassed(i));

                // Manufacturer / channel counts come from the scanned
                // description (best effort - missing when the file is gone).
                const auto desc = scanned.getTypeForIdentifierString(pluginId);
                plugin->setProperty("manufacturer", desc != nullptr ? desc->manufacturerName : juce::String());
                plugin->setProperty("numInputChannels", desc != nullptr ? desc->numInputChannels : 0);
                plugin->setProperty("numOutputChannels", desc != nullptr ? desc->numOutputChannels : 0);
                out.add(plugin.get());
            };

            juce::Array<juce::var> pluginList;
            for (int i = 0; i < track->getNumPlugins(); ++i)
                appendPlugin(pluginList, *track, i, "pre");
            for (int i = 0; i < track->getNumPostFaderPlugins(); ++i)
                appendPlugin(pluginList, *track, i, "post");
            return pluginList;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"trackId", ParamSchema::Type::Int, true}};
            return s;
        }
    };

    class PluginSetIndexMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            ProjectManager::UndoScope scope(ctx.projectManager); // RPC edits enter the shared undo stack
            const int trackId = p.getInt("trackId", -1);
            const int pluginIndex = resolvePluginIndex(p);
            const bool postFader = isPostChain(p);
            ctx.requirePlugin(trackId, pluginIndex, postFader);
            // The client-facing contract is absolute: the plugin lands exactly
            // at newIndex (within the selected chain), bubbled in one topology
            // update. Out-of-range newIndex fails like an invalid pluginIndex.
            const int newIndex = p.getInt("newIndex", 0);
            const bool ok = postFader
                ? ctx.engine.reorderPostFaderPluginOnTrack(trackId, pluginIndex, newIndex)
                : ctx.engine.reorderPluginOnTrack(trackId, pluginIndex, newIndex);
            if (!ok)
                throw RpcError(RpcErrorCode::pluginNotFound, "Plugin not found or invalid index");
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"trackId",     ParamSchema::Type::Int, true},
                {"pluginIndex", ParamSchema::Type::Int, false},
                {"pluginId",    ParamSchema::Type::Int, false},
                {"newIndex",    ParamSchema::Type::Int, true},
                chainSchema()
            };
            return s;
        }
    };
}

void registerPluginMethods(MethodRegistry& registry)
{
    registry.add<PluginGetParametersMethod>("plugin.getParameters");
    registry.add<PluginSetParameterMethod>("plugin.setParameter");
    registry.add<PluginBypassMethod>("plugin.bypass");
    registry.add<PluginUnbypassMethod>("plugin.unbypass");
    registry.add<PluginListMethod>("plugin.list");
    registry.add<PluginSetIndexMethod>("plugin.setIndex");
}
