#pragma once
#include <JuceHeader.h>

// A set of colours derived from a single user-chosen base colour.
struct TrackColorSet
{
    juce::Colour base;
    juce::Colour waveform;     // clip fill (greyed-out base colour)
    juce::Colour waveformLine; // waveform drawn on top of the clip fill (saturated base colour)
    juce::Colour automationLine; // automation envelope / control points (waveform with extra saturation)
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
