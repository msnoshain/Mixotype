#pragma once
#include <JuceHeader.h>
#include <cmath>

// dB (logarithmic) scale conversions for the level meter, volume fader and
// volume automation curve (UiDesign.md §8.1/§8.2). The internal data model
// stays linear (Track::volume 0..2 multiplier, outputPeak linear magnitude);
// only the UI mapping layers apply dB scaling.
//
// Fader travel, piecewise linear in dB with the breakpoints below (positions
// measured from the top, 1.0 = top):
//
//   +6 dB  → 1.000 (top)
//    0 dB  → 0.850
//   -3 dB  → 0.720
//   -6 dB  → 0.600
//  -12 dB  → 0.400
//  -24 dB  → 0.200
//  -70 dB  → 0.000 (bottom; anything below is treated as -inf)
//
// The 0..-6 dB zone spans 25% of the travel and -6..-24 dB another 40%, so
// the scale is finest near 0 dB and compressed at the bottom — like a real
// console. gainToNormalized/normalizedToGain are exact inverses; this is
// critical: the mixer sync loop round-trips the value every 30 Hz
// (track->getVolume() -> gainToNormalized -> fader), and a non-inverse pair
// would make the thumb jump back to a wrong position on every tick while
// dragging (the "ghost fader" bug). The automation editor's yForValue /
// valueForY also rely on the same inverse pair.

// Linear gain [0..2] → normalized dB position [0..1].
inline float gainToNormalized(float linearGain)
{
    constexpr float zeroPos  = 0.85f;   // 0 dB position
    constexpr float neg3Pos  = 0.72f;   // -3 dB position
    constexpr float neg6Pos  = 0.60f;   // -6 dB position
    constexpr float neg12Pos = 0.40f;   // -12 dB position
    constexpr float neg24Pos = 0.20f;   // -24 dB position
    constexpr float dbFloor  = -70.0f;  // display floor, below = -inf

    if (linearGain <= 1e-6f)
        return 0.0f;

    const float db = 20.0f * std::log10(linearGain);

    if (db >= 0.0f)
        return juce::jmin(1.0f, zeroPos + (db / 6.0f) * (1.0f - zeroPos));
    if (db >= -3.0f)
        return neg3Pos + ((db + 3.0f) / 3.0f) * (zeroPos - neg3Pos);
    if (db >= -6.0f)
        return neg6Pos + ((db + 6.0f) / 3.0f) * (neg3Pos - neg6Pos);
    if (db >= -12.0f)
        return neg12Pos + ((db + 12.0f) / 6.0f) * (neg6Pos - neg12Pos);
    if (db >= -24.0f)
        return neg24Pos + ((db + 24.0f) / 12.0f) * (neg12Pos - neg24Pos);
    return (juce::jmax(db, dbFloor) - dbFloor) / (-24.0f - dbFloor) * neg24Pos;
}

// Normalized dB position [0..1] → linear gain [0..2]. Exact inverse of
// gainToNormalized.
inline float normalizedToGain(float normalized)
{
    constexpr float zeroPos  = 0.85f;
    constexpr float neg3Pos  = 0.72f;
    constexpr float neg6Pos  = 0.60f;
    constexpr float neg12Pos = 0.40f;
    constexpr float neg24Pos = 0.20f;
    constexpr float dbFloor  = -70.0f;

    normalized = juce::jlimit(0.0f, 1.0f, normalized);

    float db;
    if (normalized >= zeroPos)
        db = (normalized - zeroPos) / (1.0f - zeroPos) * 6.0f;
    else if (normalized >= neg3Pos)
        db = -3.0f + (normalized - neg3Pos) / (zeroPos - neg3Pos) * 3.0f;
    else if (normalized >= neg6Pos)
        db = -6.0f + (normalized - neg6Pos) / (neg3Pos - neg6Pos) * 3.0f;
    else if (normalized >= neg12Pos)
        db = -12.0f + (normalized - neg12Pos) / (neg6Pos - neg12Pos) * 6.0f;
    else if (normalized >= neg24Pos)
        db = -24.0f + (normalized - neg24Pos) / (neg12Pos - neg24Pos) * 12.0f;
    else
        db = dbFloor + (normalized / neg24Pos) * (-24.0f - dbFloor);

    if (db <= dbFloor)
        return 0.0f;
    return std::pow(10.0f, db / 20.0f);
}

// Linear peak magnitude → normalized meter level [0..1] on a dB scale with
// 0 dBFS (linear 1.0) pinned to the top and -60 dBFS at the bottom. The
// most-used range 0..-30 dBFS occupies the top 75% of the travel. The top
// 20% covers 0..-12 dBFS, so the windowed-RMS level of loud material (RMS
// sits ~8-10 dB below its peaks) still reaches into it (UiDesign.md §8.2):
//   linear 1.000 ( 0 dBFS)   → 1.00 (top)
//   linear 0.501 (-6 dBFS)   → 0.90
//   linear 0.251 (-12 dBFS)  → 0.80
//   linear 0.032 (-30 dBFS)  → 0.25
//   linear 0.001 (-60 dBFS)  → 0.00 (bottom)
// Below -60 dBFS the bar reads empty (bottom).
//
// Note: the middle segments used to interpolate with (lowerPos - upperPos)
// instead of (upperPos - lowerPos), which inverted them - every level between
// -6 and -24 dBFS lit the bar to 80-100% and the bands were misplaced. The
// segment formula below keeps (upperPos - lowerPos), matching the fader
// functions above.
inline float peakToMeterLevel(float linearPeak)
{
    constexpr float neg6Pos  = 0.90f;   // -6 dBFS position
    constexpr float neg12Pos = 0.80f;   // -12 dBFS position (top 20% covers 0..-12 dBFS)
    constexpr float neg30Pos = 0.25f;   // -30 dBFS position (0..-30 dB spans the top 75%)
    constexpr float floorDb  = -60.0f;  // display floor

    if (linearPeak <= 1e-6f)
        return 0.0f;

    const float dBfs = 20.0f * std::log10(juce::jmin(1.0f, linearPeak));

    if (dBfs >= -6.0f)
        return 1.0f + (dBfs / 6.0f) * (1.0f - neg6Pos);
    if (dBfs >= -12.0f)
        return neg6Pos + ((dBfs + 6.0f) / 6.0f) * (neg6Pos - neg12Pos);
    if (dBfs >= -30.0f)
        return neg12Pos + ((dBfs + 12.0f) / 18.0f) * (neg12Pos - neg30Pos);
    if (dBfs < floorDb)
        return 0.0f;
    return (dBfs - floorDb) / (-30.0f - floorDb) * neg30Pos;
}
