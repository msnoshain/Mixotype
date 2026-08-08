#include <JuceHeader.h>
#include "MixotypeApplication.h"
#include "../Utils/CrashHandler.h"

// Install the crash handler before any JUCE code runs (a static initializer
// is fine here: the handler uses only Win32 APIs).
namespace
{
    struct CrashHandlerInstaller
    {
        CrashHandlerInstaller()
        {
            installCrashHandler();
        }
    };
    CrashHandlerInstaller crashHandlerInstaller;
}

START_JUCE_APPLICATION(MixotypeApplication)
