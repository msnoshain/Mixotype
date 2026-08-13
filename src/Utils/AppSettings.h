#pragma once
#include <JuceHeader.h>
#include <functional>

// App preferences (portable app layout: preferences.xml lives next to the
// exe, see AppDirectory). Loaded lazily on first access; update() mutates
// the cached copy and rewrites the file. All access happens on the message
// thread, except the plugin-scan subprocess, which reads its own copy at
// startup (it scans the same custom directories as the host).
namespace AppSettings
{
    struct Values
    {
        // General — language switching is live (I18n installs the table at
        // startup and on switch); theme colour / dark mode remain control
        // values only (retheming not implemented yet). The English default
        // is overridden by the system language on first launch (no
        // preferences.xml yet, see AppSettings.cpp).
        juce::String language = "English";
        juce::String themeColour = "6C5CE7";
        bool darkMode = true;

        // Plugins — extra VST3 search directories, scanned alongside the
        // standard locations by PluginScanner::scanDefaultPaths.
        juce::StringArray pluginScanPaths;
    };

    // Cached copy of the persisted values (missing file = defaults).
    const Values& get();
    // Applies `mutate` to the values and persists the result (whole-file
    // rewrite; the file is small, so there is no incremental update).
    void update(const std::function<void(Values&)>& mutate);

    juce::File getFile();
}
