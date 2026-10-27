#include "PluginScanner.h"
#include "../Utils/AppDirectory.h"
#include "../Utils/AppLogger.h"
#include "../Utils/AppSettings.h"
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

juce::StringArray PluginScanner::getDefaultScanPaths()
{
    // Windows / macOS standard VST3 locations (the only format this app
    // registers, so the scan paths are not per-format).
    juce::StringArray paths;

#if JUCE_MAC
    // macOS keeps VST3 bundles under the user's Library and the system
    // Library, not under Program Files / Application Support: the Windows
    // paths below resolve to /Applications and ~/Library/Application Support
    // on macOS and would scan nothing. These are the locations the VST3 host
    // defaults use as well (juce_audio_processors_headless, which this app
    // does not link, is where JUCE keeps them).
    paths.add(juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                  .getChildFile("Library/Audio/Plug-Ins/VST3").getFullPathName());
    paths.add("/Library/Audio/Plug-Ins/VST3");
#else
    paths.add(juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory)
                  .getChildFile("Common Files/VST3").getFullPathName());
    paths.add(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                  .getChildFile("VST3").getFullPathName());
#endif

    // First-party plugins (see plugins/AGENTS.md §3.1): <exe>/plugins is a
    // default scan path — always scanned and not removable in Preferences
    // (the defaults list in Preferences > Plugins has no Remove action).
    paths.add(AppDirectory::get().getChildFile("plugins").getFullPathName());
    return paths;
}

void PluginScanner::scanDefaultPaths()
{
    for (const auto& path : getDefaultScanPaths())
        scanDirectory(juce::File(path));

    // User-configured search directories (Preferences > Plugins; the scan
    // subprocess reads the same preferences.xml and scans the same paths).
    for (const auto& path : AppSettings::get().pluginScanPaths)
        scanDirectory(juce::File(path));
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
