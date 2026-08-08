#pragma once
#include <JuceHeader.h>
#include <cmath>

// dB (logarithmic) scale conversions for the level meter, volume fader and
// volume automation curve (UI_DESIGN.md §8.1/§8.2). The internal data model
// stays linear (Track::volume 0..2 multiplier, outputPeak linear magnitude);
// only the UI mapping layers apply dB scaling.
//
// Fader travel (four segments, 25% of the travel each, so 0 dB sits at 3/4
// of the travel = 1/4 from the top):
//
//   +6 dB  → 1.000 (top)
//    0 dB  → 0.750 (zero line, 3/4 of the travel)
//  -12 dB  → 0.500
//  -24 dB  → 0.250
//  -70 dB  → 0.000 (bottom; anything below is treated as -inf)
//
// The topmost segment spans only 6 dB while the bottom spans 46 dB, so the
// scale is finest near 0 dB and compressed at the bottom — like a real
// console. gainToNormalized/normalizedToGain are exact inverses; this is
// critical: the mixer sync loop round-trips the value every 30 Hz
// (track->getVolume() -> gainToNormalized -> fader), and a non-inverse pair
// would make the thumb jump back to a wrong position on every tick while
// dragging (the "ghost fader" bug). The automation editor's yForValue /
// valueForY also rely on the same inverse pair.

// Linear gain [0..2] → normalized dB position [0..1].
inline float gainToNormalized(float linearGain)
{
    constexpr float zeroLinePos = 0.75f;   // 0 dB position (3/4 of the travel)
    constexpr float neg12Pos    = 0.50f;   // -12 dB position
    constexpr float neg24Pos    = 0.25f;   // -24 dB position
    constexpr float dbFloor     = -70.0f;  // display floor, below = -inf

    if (linearGain <= 1e-6f)
        return 0.0f;

    const float db = 20.0f * std::log10(linearGain);

    if (db >= 0.0f)
        return juce::jmin(1.0f, zeroLinePos + (db / 6.0f) * (1.0f - zeroLinePos));
    if (db >= -12.0f)
        return neg12Pos + ((db + 12.0f) / 12.0f) * (zeroLinePos - neg12Pos);
    if (db >= -24.0f)
        return neg24Pos + ((db + 24.0f) / 12.0f) * (neg12Pos - neg24Pos);
    return (juce::jmax(db, dbFloor) - dbFloor) / (-24.0f - dbFloor) * neg24Pos;
}

// Normalized dB position [0..1] → linear gain [0..2]. Exact inverse of
// gainToNormalized.
inline float normalizedToGain(float normalized)
{
    constexpr float zeroLinePos = 0.75f;
    constexpr float neg12Pos    = 0.50f;
    constexpr float neg24Pos    = 0.25f;
    constexpr float dbFloor     = -70.0f;

    normalized = juce::jlimit(0.0f, 1.0f, normalized);

    float db;
    if (normalized >= zeroLinePos)
        db = (normalized - zeroLinePos) / (1.0f - zeroLinePos) * 6.0f;
    else if (normalized >= neg12Pos)
        db = -12.0f + (normalized - neg12Pos) / (zeroLinePos - neg12Pos) * 12.0f;
    else if (normalized >= neg24Pos)
        db = -24.0f + (normalized - neg24Pos) / (neg12Pos - neg24Pos) * 12.0f;
    else
        db = dbFloor + (normalized / neg24Pos) * (-24.0f - dbFloor);

    if (db <= dbFloor)
        return 0.0f;
    return std::pow(10.0f, db / 20.0f);
}

// Linear peak magnitude → normalized meter level [0..1] on a dB scale with
// 0 dBFS (linear 1.0) pinned to the top and -60 dBFS at the bottom. Four
// segments get progressively finer towards the top, so a mastered song
// peaking at -2..-3 dBFS reads high on the bar (~88-93%):
//   linear 1.000 ( 0 dBFS)   → 1.00 (top)
//   linear 0.707 (-3 dBFS)   → 0.90
//   linear 0.500 (-6 dBFS)   → 0.80
//   linear 0.250 (-12 dBFS)  → 0.60
//   linear 0.063 (-24 dBFS)  → 0.33
//   linear 0.001 (-60 dBFS)  → 0.00 (bottom)
// Below -60 dBFS the bar reads empty (bottom).
inline float peakToMeterLevel(float linearPeak)
{
    constexpr float neg6Pos  = 0.80f;   // -6 dBFS position
    constexpr float neg12Pos = 0.60f;   // -12 dBFS position
    constexpr float neg24Pos = 0.33f;   // -24 dBFS position
    constexpr float floorDb  = -60.0f;  // display floor

    if (linearPeak <= 1e-6f)
        return 0.0f;

    const float dBfs = 20.0f * std::log10(juce::jmin(1.0f, linearPeak));

    if (dBfs >= -6.0f)
        return 1.0f + (dBfs / 6.0f) * (1.0f - neg6Pos);
    if (dBfs >= -12.0f)
        return neg6Pos + ((dBfs + 6.0f) / 6.0f) * (neg12Pos - neg6Pos);
    if (dBfs >= -24.0f)
        return neg12Pos + ((dBfs + 12.0f) / 12.0f) * (neg24Pos - neg12Pos);
    if (dBfs < floorDb)
        return 0.0f;
    return (dBfs - floorDb) / (-24.0f - floorDb) * neg24Pos;
}
