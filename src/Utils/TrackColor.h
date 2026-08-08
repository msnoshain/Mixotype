#pragma once
#include <JuceHeader.h>

// A set of colours derived from a single user-chosen base colour.
struct TrackColorSet
{
    juce::Colour base;
    juce::Colour waveform;
    juce::Colour trackBackground;
    juce::Colour trackHeader;
    juce::Colour faderAccent;
    juce::Colour muted;
};

// Derives the full track colour palette from a base colour using HSL adjustments.
class TrackColor
{
public:
    static TrackColorSet deriveFromBase(juce::Colour baseColor);
    static juce::Array<juce::Colour> getPresetPalette();

private:
    static juce::Colour hslAdjust(juce::Colour c, float hShift, float sMult, float lShift);
};
