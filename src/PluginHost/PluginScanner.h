#pragma once
#include <JuceHeader.h>
#include <functional>

// Discovers installed plugins (VST3 by default) and caches the results.
//
// Scanning NEVER runs in this process: fragile plugins can crash (or corrupt
// the heap of) whatever process loads them, so the scan is performed by a
// child process (Mixotype.exe --scan-plugins) which writes an XML cache that
// is then loaded here. The child scan is additionally SEH-protected so even
// the child survives individual plugin crashes.
class PluginScanner
{
public:
    PluginScanner();
    ~PluginScanner();

    void scanDefaultPaths();
    void scanDirectory(const juce::File& directory);
    void scanCompleted();

    // The scan locations scanned by default (Windows/macOS standard VST3
    // folders plus <exe>/plugins for first-party plugins), shared by
    // scanDefaultPaths and the Preferences > Plugins UI.
    static juce::StringArray getDefaultScanPaths();

    // Loads the cached plugin list if it exists. Returns true if a cache was
    // loaded.
    bool loadCachedList();
    void saveListToXml(const juce::File& file);
    void loadListFromXml(const juce::File& file);

    // Spawns the scan subprocess if one is not already running.
    void startBackgroundScan();
    bool isScanning() const;

    // Invoked on the message thread when a background scan finishes (the
    // cache has already been reloaded by then). Set from the message thread
    // (e.g. the startup splash); the last-set callback wins. Used to gate
    // "enter the main window" on the scan completing.
    std::function<void()> onScanFinished;

    static juce::File getCacheFile();
    static juce::File getDeadMansPedalFile();

    juce::KnownPluginList& getPluginList() { return pluginList; }
    const juce::KnownPluginList& getPluginList() const { return pluginList; }

    juce::AudioPluginFormatManager& getFormatManager() { return formatManager; }

private:
    struct ScanState
    {
        PluginScanner* scanner = nullptr;
        juce::ChildProcess child;
        std::atomic<bool> running{false};
    };
    std::shared_ptr<ScanState> scanState;

    juce::KnownPluginList pluginList;
    juce::AudioPluginFormatManager formatManager;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginScanner)
};

// SEH-protected scan entry (see ScanProtector.cpp). Returns non-zero if a
// plugin crashed during the scan.
int MixotypeScanWithCrashProtection(PluginScanner& scanner);
