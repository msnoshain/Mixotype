#include "../MethodRegistry.h"
#include "../ExecutionContext.h"
#include "../Params.h"
#include "../JsonRpcServer.h"
#include "../../Audio/Engine.h"
#include "../../PluginHost/PluginFactory.h"

// system.* - environment: plugin list, audio devices, latency, rescan.
// Device operations require the audio device manager (optional dependency,
// wired by the application; -32014 while missing).
namespace
{
    // Returns the device manager or throws -32014.
    juce::AudioDeviceManager& requireDeviceManager(ExecutionContext& ctx)
    {
        auto* dm = ctx.getDeviceManager();
        if (dm == nullptr)
            throw RpcError(RpcErrorCode::deviceNotAvailable, "Audio device manager not available");
        return *dm;
    }

    class GetPluginListMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            juce::Array<juce::var> pluginList;
            for (const auto& desc : ctx.pluginFactory.getAvailablePluginTypes())
            {
                juce::DynamicObject::Ptr plugin(new juce::DynamicObject());
                plugin->setProperty("id", desc.createIdentifierString());
                plugin->setProperty("name", desc.name);
                plugin->setProperty("manufacturer", desc.manufacturerName);
                plugin->setProperty("category", desc.category);
                plugin->setProperty("format", desc.pluginFormatName);
                plugin->setProperty("numInputChannels", desc.numInputChannels);
                plugin->setProperty("numOutputChannels", desc.numOutputChannels);
                plugin->setProperty("path", desc.fileOrIdentifier);
                pluginList.add(plugin.get());
            }
            return pluginList;
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class RescanPluginsMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            // Kicks off a background scan (subprocess) and returns immediately;
            // the fresh cache is picked up when the scan finishes.
            ctx.pluginFactory.getScanner().startBackgroundScan();
            return true;
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class GetLatencyInfoMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("latencySamples", ctx.engine.getLatencySamples());
            if (auto* device = ctx.getDeviceManager() != nullptr
                                   ? ctx.getDeviceManager()->getCurrentAudioDevice()
                                   : nullptr)
            {
                info->setProperty("sampleRate", device->getCurrentSampleRate());
                info->setProperty("bufferSize", device->getCurrentBufferSizeSamples());
                info->setProperty("outputLatencySamples", device->getOutputLatencyInSamples());
                info->setProperty("inputLatencySamples", device->getInputLatencyInSamples());
            }
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class GetAudioDevicesMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            auto& dm = requireDeviceManager(ctx);

            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            juce::Array<juce::var> devices;
            for (auto* type : dm.getAvailableDeviceTypes())
            {
                for (const auto& name : type->getDeviceNames(true))
                {
                    juce::DynamicObject::Ptr d(new juce::DynamicObject());
                    d->setProperty("type", type->getTypeName());
                    d->setProperty("name", name);
                    devices.add(d.get());
                }
            }
            info->setProperty("devices", devices);

            if (auto* device = dm.getCurrentAudioDevice())
            {
                info->setProperty("currentDevice", device->getName());
                info->setProperty("sampleRate", device->getCurrentSampleRate());
                info->setProperty("bufferSize", device->getCurrentBufferSizeSamples());
            }
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    class SetAudioDeviceMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            auto& dm = requireDeviceManager(ctx);

            const auto deviceName = p.getString("deviceName", {});
            auto setup = dm.getAudioDeviceSetup();

            if (deviceName.isNotEmpty())
            {
                bool found = false;
                for (auto* type : dm.getAvailableDeviceTypes())
                {
                    if (type->getDeviceNames(true).contains(deviceName))
                    {
                        setup.outputDeviceName = deviceName;
                        found = true;
                        break;
                    }
                }
                if (!found)
                    throw RpcError(RpcErrorCode::deviceNotFound, "Device not found: " + deviceName);
            }

            // sampleRate/bufferSize are applied only when explicitly passed.
            if (p.has("sampleRate"))
                setup.sampleRate = p.getDouble("sampleRate", setup.sampleRate);
            if (p.has("bufferSize"))
                setup.bufferSize = p.getInt("bufferSize", setup.bufferSize);

            const auto error = dm.setAudioDeviceSetup(setup, true);
            if (error.isNotEmpty())
                throw RpcError(RpcErrorCode::internalError, "Failed to set device: " + error);
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {
                {"deviceName", ParamSchema::Type::String, false},
                {"sampleRate", ParamSchema::Type::Double, false},
                {"bufferSize", ParamSchema::Type::Int,    false}
            };
            return s;
        }
    };

    class SetSampleRateMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            auto& dm = requireDeviceManager(ctx);
            auto setup = dm.getAudioDeviceSetup();
            setup.sampleRate = p.getDouble("sampleRate", setup.sampleRate);
            const auto error = dm.setAudioDeviceSetup(setup, true);
            if (error.isNotEmpty())
                throw RpcError(RpcErrorCode::internalError, "Failed to set sample rate: " + error);
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"sampleRate", ParamSchema::Type::Double, false}};
            return s;
        }
    };

    class SetBufferSizeMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params& p) override
        {
            auto& dm = requireDeviceManager(ctx);
            auto setup = dm.getAudioDeviceSetup();
            setup.bufferSize = p.getInt("bufferSize", setup.bufferSize);
            const auto error = dm.setAudioDeviceSetup(setup, true);
            if (error.isNotEmpty())
                throw RpcError(RpcErrorCode::internalError, "Failed to set buffer size: " + error);
            return true;
        }
        const std::vector<ParamSchema>& schema() const override
        {
            static const std::vector<ParamSchema> s = {{"bufferSize", ParamSchema::Type::Int, false}};
            return s;
        }
    };

    class GetSystemInfoMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            juce::DynamicObject::Ptr info(new juce::DynamicObject());
            info->setProperty("name", ProjectInfo::projectName);
            info->setProperty("version", ProjectInfo::versionString);
            info->setProperty("port", JsonRpcServer::defaultPort);
            return info.get();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };

    // Introspection: every method name currently registered (the registry
    // itself, so this list is always in sync with the implementation).
    class ListMethodsMethod final : public RpcMethod
    {
        juce::var execute(ExecutionContext& ctx, const Params&) override
        {
            const auto* registry = ctx.getMethodRegistry();
            if (registry == nullptr)
                throw RpcError(RpcErrorCode::internalError, "Method registry not available");
            return registry->getMethodNames();
        }
        const std::vector<ParamSchema>& schema() const override { return emptySchema(); }
    };
}

void registerSystemMethods(MethodRegistry& registry)
{
    registry.add<GetPluginListMethod>("system.getPluginList");
    registry.add<RescanPluginsMethod>("system.rescanPlugins");
    registry.add<GetLatencyInfoMethod>("system.getLatencyInfo");
    registry.add<GetAudioDevicesMethod>("system.getAudioDevices");
    registry.add<SetAudioDeviceMethod>("system.setAudioDevice");
    registry.add<SetSampleRateMethod>("system.setSampleRate");
    registry.add<SetBufferSizeMethod>("system.setBufferSize");
    registry.add<GetSystemInfoMethod>("system.getInfo");
    registry.add<ListMethodsMethod>("system.listMethods");
}
