#pragma once
#include <JuceHeader.h>
#include "../UiHelpers.h"

// Welcome page shown while no project is open (fills the main area below the
// menu bar; the DAW panels are hidden in that state). Top-left corner holds
// the product icon (the embedded logo, as tall as the headline) with a large
// headline greeting next to it; below, the New/Open project actions are
// stacked as two centred rows. The callbacks are wired by MainContent to the
// corresponding file actions.
class WelcomePage : public juce::Component, public TextRefreshable
{
public:
    WelcomePage();
    ~WelcomePage() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void refreshTexts() override;

    std::function<void()> onNewProject;
    std::function<void()> onOpenProject;

private:
    // Layout geometry shared by paint() and resized(): the top-left logo +
    // headline row and the two stacked, horizontally centred buttons.
    struct Layout
    {
        juce::Rectangle<int> logoBox;
        juce::Rectangle<int> greetingArea;
        juce::Rectangle<int> newButtonBounds;
        juce::Rectangle<int> openButtonBounds;
    };
    Layout computeLayout() const;

    // Time-of-day greeting, e.g. "Good afternoon, <full user name>"
    // (5-12 Good morning / 12-18 Good afternoon / else Good evening).
    static juce::String getGreeting();

    juce::TextButton newProjectButton;
    juce::TextButton openProjectButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WelcomePage)
};
