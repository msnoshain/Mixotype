#pragma once
#include <JuceHeader.h>
#include <memory>
#include <vector>

// Precomputed waveform min/max data, cached in the project's Peak/ folder so
// the arrangement view draws clip waveforms without rescanning the raw
// samples on every open and every paint. See AudioFileUtils::loadClipPeaks.
//
// Layout: a pyramid of per-block min/max pairs. Level i aggregates level i-1
// in groups of 16, so block sizes are finestBlockSize * 16^i; the drawing
// code picks the coarsest level whose blocks are at most one pixel wide at
// the current zoom, which bounds the per-column reads to 1-16 blocks.
struct ClipPeaks
{
    static constexpr int finestBlockSize = 256;
    static constexpr int levelCount = 3; // 256 / 4096 / 65536

    juce::int64 sampleCount = 0; // total samples (playback rate)
    int channelCount = 0;
    std::vector<float> minValues[levelCount];
    std::vector<float> maxValues[levelCount];

    ClipPeaks() = default;
    ClipPeaks(const ClipPeaks&) = delete;
    ClipPeaks& operator= (const ClipPeaks&) = delete;

    static int blockSize(int level) { return finestBlockSize << (4 * level); }

    // The coarsest level whose blocks are at most one pixel wide at this zoom
    // (samplesPerPixel); -1 when even the finest level is wider than a pixel,
    // meaning the caller should draw from the raw samples instead.
    int levelForZoom(double samplesPerPixel) const
    {
        for (int level = levelCount - 1; level >= 0; --level)
            if (blockSize(level) <= samplesPerPixel)
                return level;
        return -1;
    }

    // Computes the pyramid from a loaded buffer: one pass over the raw
    // samples for the finest level (min/max across channels, matching the
    // drawing code's aggregation), then cheap min-of-mins / max-of-maxes
    // downsampling passes. Returns a valid (possibly empty) object.
    static std::shared_ptr<ClipPeaks> fromBuffer(const juce::AudioBuffer<float>& samples);

    // Disk round-trip (little-endian, magic-versioned; layout in
    // ClipPeaks.cpp). readFile returns nullptr on any mismatch (missing /
    // corrupt / older format) so the caller recomputes and rewrites.
    static std::shared_ptr<ClipPeaks> readFile(const juce::File& file);
    bool writeFile(const juce::File& file) const;
};
