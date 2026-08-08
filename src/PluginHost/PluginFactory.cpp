#include "PluginFactory.h"
#include "../Utils/AppLogger.h"
#include <chrono>
#include <condition_variable>
#include <mutex>

PluginFactory::PluginFactory(PluginScanner& s) : scanner(s) {}

std::unique_ptr<juce::AudioProcessor> PluginFactory::createPlugin(const juce::String& pluginIdOrPath)
{
    // VST3 instance initialisation is only valid on the message thread
    // (JUCE requirement - see juce_VST3PluginFormatImpl.h). When called from
    // an RPC thread, delegate to the message thread and wait. The wait state
    // lives on the heap so the message thread can finish the creation safely
    // even if we time out (same pattern as Engine::runTopologyUpdate).
    if (auto* mm = juce::MessageManager::getInstance();
        mm != nullptr && !mm->isThisTheMessageThread())
    {
        struct WaitState
        {
            std::unique_ptr<juce::AudioProcessor> result;
            std::mutex mutex;
            std::condition_variable cv;
            bool done = false;
        };
        auto state = std::make_shared<WaitState>();

        juce::MessageManager::callAsync([this, pluginIdOrPath, state]
        {
            auto result = createPluginImpl(pluginIdOrPath);
            {
                const std::lock_guard<std::mutex> guard(state->mutex);
                state->result = std::move(result);
                state->done = true;
            }
            state->cv.notify_one();
        });

        std::unique_lock<std::mutex> guard(state->mutex);
        if (!state->cv.wait_for(guard, std::chrono::seconds(30), [state] { return state->done; }))
            MIXO_LOG("plugins: WARNING plugin creation timed out - " << pluginIdOrPath);
        return std::move(state->result);
    }

    return createPluginImpl(pluginIdOrPath);
}

// The actual instantiation. MUST run on the message thread (VST3
// requirement); createPlugin() guarantees that before calling this.
std::unique_ptr<juce::AudioProcessor> PluginFactory::createPluginImpl(const juce::String& pluginIdOrPath)
{
    // Try as a file path first (getTypeForFile returns nullptr for paths
    // that do not exist, so one call covers the path and the id fallbacks).
    if (auto desc = scanner.getPluginList().getTypeForFile(pluginIdOrPath); desc != nullptr)
        return createPluginByDesc(*desc);

    // Otherwise match by identifier string
    for (auto& desc : scanner.getPluginList().getTypes())
    {
        if (desc.createIdentifierString() == pluginIdOrPath)
            return createPluginByDesc(desc);
    }

    return nullptr;
}

juce::String PluginFactory::findPluginId(const juce::String& pluginIdOrPath) const
{
    auto desc = scanner.getPluginList().getTypeForFile(pluginIdOrPath);
    if (desc != nullptr)
        return desc->createIdentifierString();

    for (const auto& d : scanner.getPluginList().getTypes())
    {
        if (d.createIdentifierString() == pluginIdOrPath)
            return d.createIdentifierString();
    }
    return {};
}

std::unique_ptr<juce::AudioProcessor> PluginFactory::createPluginByDesc(const juce::PluginDescription& desc)
{
    juce::String errorMessage;
    auto plugin = scanner.getFormatManager().createPluginInstance(
        desc, 44100.0, 512, errorMessage);
    return plugin; // unique_ptr<AudioPluginInstance> -> unique_ptr<AudioProcessor>
}
