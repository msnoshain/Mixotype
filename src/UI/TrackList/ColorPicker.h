#pragma once
#include <JuceHeader.h>

// A small popup component showing the preset track colours. Clicking a swatch
// applies the colour through the callback and closes the picker.
class ColorPicker : public juce::Component
{
public:
    explicit ColorPicker(std::function<void(juce::Colour)> onPick);

    void resized() override;

private:
    juce::OwnedArray<juce::Component> swatches;
};
