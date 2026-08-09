#pragma once
#include <JuceHeader.h>
#include "FloatingPanel.h"

// A floating panel hosting a plugin's editor UI. Only one panel per plugin
// instance is kept open (the JUCE editor is a singleton per processor).
// The panel is an OS child window of the main window (FloatingPanel::showPanel
// attaches it to the host's native handle), so it floats above the docked
// panels without ever leaving the app: no taskbar entry, no focus steal,
// non-modal, atomic drags (UiDesign.md §5.13b).
class PluginWindow : public FloatingPanel
{
public:
    PluginWindow(juce::AudioProcessor& processor, juce::Component& host,
                 std::function<void()> onClose);
    ~PluginWindow() override;

private:
    juce::AudioProcessor& processor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginWindow)
};
