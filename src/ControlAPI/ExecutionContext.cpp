#include "ExecutionContext.h"
#include "../Audio/Engine.h"
#include "../Audio/Track.h"
#include "../PluginHost/PluginFactory.h"
#include "../App/ProjectManager.h"

ExecutionContext::ExecutionContext(Engine& e, PluginFactory& pf, ProjectManager& pm)
    : engine(e), pluginFactory(pf), projectManager(pm) {}

Track* ExecutionContext::requireTrack(int trackId)
{
    auto* track = engine.getTrack(trackId);
    if (track == nullptr)
        throw RpcError(RpcErrorCode::trackNotFound, "Track not found");
    return track;
}

juce::AudioProcessor* ExecutionContext::requirePlugin(int trackId, int pluginIndex, bool postFader)
{
    auto* track = requireTrack(trackId);
    auto* plugin = postFader ? track->getPostFaderPlugin(pluginIndex)
                             : track->getPlugin(pluginIndex);
    if (plugin == nullptr)
        throw RpcError(RpcErrorCode::pluginNotFound, "Plugin not found");
    return plugin;
}

juce::AudioProcessorParameter* ExecutionContext::requirePluginParam(int trackId, int pluginIndex,
                                                                    int paramIndex, bool postFader)
{
    auto* plugin = requirePlugin(trackId, pluginIndex, postFader);
    const auto& parameters = plugin->getParameters();
    if (paramIndex < 0 || paramIndex >= parameters.size())
        throw RpcError(RpcErrorCode::paramNotFound, "Parameter index out of range");
    return parameters[paramIndex];
}
