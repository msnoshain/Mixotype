#pragma once
#include <JuceHeader.h>
#include "ChromeWindow.h"

// A floating window hosting a plugin's editor UI. Only one window per plugin
// instance is kept open (the JUCE editor is a singleton per processor).
// The window uses the custom chrome (ChromeWindow): slim title bar + "Mixotype"
// brand wordmark + close button.
class PluginWindow : public ChromeWindow
{
public:
    PluginWindow(juce::AudioProcessor& processor, std::function<void()> onClose);
    ~PluginWindow() override;

private:
    juce::AudioProcessor& processor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginWindow)
};
