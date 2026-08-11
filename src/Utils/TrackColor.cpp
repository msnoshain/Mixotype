#include "TrackColor.h"

TrackColorSet TrackColor::deriveFromBase(juce::Colour baseColor)
{
    TrackColorSet set;
    set.base = baseColor;
    // The clip fill keeps the track's saturation and brightens it, while
    // the waveform line keeps the hue, slightly desaturates and darkens
    // heavily — the light fill / dark line contrast comes from the
    // lightness difference, not from desaturation.
    set.waveform = hslAdjust(baseColor, 0.0f, 1.0f, 0.2f);
    set.waveformLine = hslAdjust(baseColor, 0.0f, 0.9f, -0.2f);
    // The automation envelope and control points (UiDesign.md §8.1): the
    // same bright saturated variant as the clip fill, with the saturation
    // boosted a step further so the curve stands out against the ghosted
    // grey clips.
    set.automationLine = hslAdjust(baseColor, 0.0f, 1.25f, 0.2f);
    set.trackBackground = hslAdjust(baseColor, 0.0f, 0.7f, -0.6f);
    set.trackHeader = baseColor.withAlpha(0.8f);
    set.faderAccent = hslAdjust(baseColor, 0.0f, 1.0f, 0.1f);
    set.muted = hslAdjust(baseColor, 0.0f, 0.1f, 0.0f);
    return set;
}

juce::Array<juce::Colour> TrackColor::getPresetPalette()
{
    return {
        juce::Colour(0xFFFF6B6B), // Red
        juce::Colour(0xFFFF8A65), // Orange
        juce::Colour(0xFFFFD54F), // Yellow
        juce::Colour(0xFF81C784), // Green
        juce::Colour(0xFF4FC3F7), // Light Blue
        juce::Colour(0xFF7986CB), // Indigo
        juce::Colour(0xFFBA68C8), // Purple
        juce::Colour(0xFFF06292), // Pink
        juce::Colour(0xFF4DB6AC), // Teal
        juce::Colour(0xFFA1887F), // Brown
        juce::Colour(0xFF90A4AE), // Blue Grey
        juce::Colour(0xFFE57373), // Light Red
        juce::Colour(0xFFFFB74D), // Light Orange
        juce::Colour(0xFFAED581), // Light Green
        juce::Colour(0xFF64B5F6), // Blue
        juce::Colour(0xFF9575CD), // Deep Purple
    };
}

juce::Colour TrackColor::hslAdjust(juce::Colour c, float hShift, float sMult, float lShift)
{
    // Guard against the NaN hue that JUCE reports for achromatic colours
    float h = c.getHue();
    if (!std::isfinite(h))
        h = 0.0f;

    h += hShift;
    const float s = juce::jlimit(0.0f, 1.0f, c.getSaturation() * sMult);
    const float l = juce::jlimit(0.05f, 1.0f, c.getLightness() + lShift);
    return juce::Colour::fromHSL(h, s, l, c.getFloatAlpha());
}
