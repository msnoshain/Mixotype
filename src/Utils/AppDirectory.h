#pragma once
#include <JuceHeader.h>

// Portable app layout: all persistent files (plugin cache, logs, crashes)
// live next to the executable. Shared by AppLogger and PluginScanner.
// CrashHandler implements its own Win32 equivalent because it must not
// depend on JUCE (it runs before the framework is initialised).
namespace AppDirectory
{
    inline juce::File get()
    {
        return juce::File::getSpecialLocation(juce::File::currentExecutableFile)
            .getParentDirectory();
    }
}
