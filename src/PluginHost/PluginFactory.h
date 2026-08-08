#pragma once
#include <JuceHeader.h>
#include "PluginScanner.h"

// Instantiates plugins from the scanned plugin list, either by file path
// or by a PluginDescription.
//
// The created instance is owned by the caller (the Engine attaches it to a
// Track; the Track manages its lifetime on control threads). Instances are
// created at 44100/512 initially; the graph re-prepares them at the real
// device settings when the topology is rebuilt.
class PluginFactory
{
public:
    explicit PluginFactory(PluginScanner& scanner);

    // Creates a plugin by scanner id (createIdentifierString) or file path.
    // Returns nullptr if the id/path cannot be resolved or loading fails.
    // When called from a non-message thread (RPC), the creation is delegated
    // to the message thread and this call blocks until it completes - VST3
    // initialisation is only valid there.
    std::unique_ptr<juce::AudioProcessor> createPlugin(const juce::String& pluginIdOrPath);
    std::unique_ptr<juce::AudioProcessor> createPluginByDesc(const juce::PluginDescription& desc);

    // Returns the scanner identifier for the given path/identifier, or an
    // empty string if it cannot be resolved.
    juce::String findPluginId(const juce::String& pluginIdOrPath) const;

    // The scanned plugin descriptions (for UI lists); UI code should use this
    // instead of reaching through getScanner() into the scanner internals.
    // Returned BY VALUE: KnownPluginList::getTypes() copies, and returning a
    // reference to it would dangle (the temporary dies at the call site).
    juce::Array<juce::PluginDescription> getAvailablePluginTypes() const
    {
        return scanner.getPluginList().getTypes();
    }

    PluginScanner& getScanner() { return scanner; }

private:
    // The actual instantiation; createPlugin() guarantees this runs on the
    // message thread (VST3 requirement).
    std::unique_ptr<juce::AudioProcessor> createPluginImpl(const juce::String& pluginIdOrPath);

    PluginScanner& scanner;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginFactory)
};
