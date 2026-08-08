#include "PluginScanner.h"
#include "../Utils/AppDirectory.h"
#include "../Utils/AppLogger.h"
#include <thread>

PluginScanner::PluginScanner()
{
    // JUCE 8/9: addDefaultFormats() was replaced by the free function
    // addDefaultFormatsToManager() (UI-capable variant from juce_audio_processors).
    juce::addDefaultFormatsToManager(formatManager);
}

PluginScanner::~PluginScanner()
{
    // Detach the scan subprocess wait: it must not touch a destroyed scanner.
    if (scanState != nullptr)
    {
        scanState->running = false;
        scanState->scanner = nullptr;
    }
}

void PluginScanner::scanDefaultPaths()
{
    for (auto* format : formatManager.getFormats())
    {
        juce::FileSearchPath paths;

        if (format->getName() == "VST3")
        {
            // Windows / macOS standard VST3 locations
            paths.add(juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory)
                          .getChildFile("Common Files/VST3"));
            paths.add(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                          .getChildFile("VST3"));
        }

        for (int i = 0; i < paths.getNumPaths(); ++i)
            scanDirectory(paths[i]);
    }
}

void PluginScanner::scanDirectory(const juce::File& directory)
{
    if (!directory.isDirectory())
        return;

    for (auto* format : formatManager.getFormats())
    {
        juce::PluginDirectoryScanner scanner(
            pluginList, *format,
            juce::FileSearchPath(directory.getFullPathName()),
            true, getDeadMansPedalFile(), true);

        juce::String name;
        while (scanner.scanNextFile(true, name))
        {
            // Scanning continues until scanNextFile returns false
        }
    }
}

void PluginScanner::scanCompleted()
{
    pluginList.sort(juce::KnownPluginList::SortMethod::sortAlphabetically, true);
}

//==============================================================================

bool PluginScanner::loadCachedList()
{
    const auto cache = getCacheFile();
    if (!cache.existsAsFile())
        return false;

    loadListFromXml(cache);
    return pluginList.getNumTypes() > 0;
}

void PluginScanner::startBackgroundScan()
{
    if (scanState != nullptr && scanState->running.load())
        return; // a scan is already running

    auto state = std::make_shared<ScanState>();
    state->scanner = this;

    const auto executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    if (!state->child.start(juce::StringArray{ executable.getFullPathName(), "--scan-plugins" }))
    {
        MIXO_LOG("plugins: failed to launch scan subprocess");
        return;
    }

    state->running = true;
    scanState = state;

    // Wait for the child, then reload the cache on the message thread.
    std::thread([state]
    {
        while (state->running.load() && !state->child.waitForProcessToFinish(100))
        {
        }
        state->running = false;

        if (auto* scanner = state->scanner)
        {
            juce::MessageManager::callAsync([scanner]
            {
                scanner->loadCachedList();
                MIXO_LOG("plugins: scan subprocess finished, "
                         << scanner->getPluginList().getNumTypes() << " plugins loaded");
                if (scanner->onScanFinished != nullptr)
                    scanner->onScanFinished();
            });
        }
    }).detach();
}

bool PluginScanner::isScanning() const
{
    return scanState != nullptr && scanState->running.load();
}

//==============================================================================

juce::File PluginScanner::getCacheFile()
{
    return AppDirectory::get().getChildFile("plugin-list.xml");
}

juce::File PluginScanner::getDeadMansPedalFile()
{
    return AppDirectory::get().getChildFile("plugin-scan-deadman.txt");
}

void PluginScanner::saveListToXml(const juce::File& file)
{
    auto xml = pluginList.createXml();
    if (xml != nullptr)
        xml->writeTo(file);
}

void PluginScanner::loadListFromXml(const juce::File& file)
{
    auto xml = juce::XmlDocument::parse(file);
    if (xml != nullptr)
        pluginList.recreateFromXml(*xml);
}
