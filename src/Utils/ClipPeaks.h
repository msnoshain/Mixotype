#pragma once
#include <JuceHeader.h>
#include <memory>
#include <vector>

// Precomputed waveform min/max data, cached in the project's Peak/ folder so
// the arrangement view draws clip waveforms without rescanning the raw
// samples on every open and every paint. See AudioFileUtils::loadClipPeaks.
//
// Layout: a pyramid of per-block min/max pairs, kept PER CHANNEL (the stereo
// split clip view draws L and R halves from separate data; the mono view
// aggregates the channels on the fly). Level i aggregates level i-1 in groups
// of 16, so block sizes are finestBlockSize * 16^i; the drawing code picks
// the coarsest level whose blocks are at most one pixel wide at the current
// zoom, which bounds the per-column reads to 1-16 blocks.
struct ClipPeaks
{
    static constexpr int finestBlockSize = 256;
    static constexpr int levelCount = 3; // 256 / 4096 / 65536

    juce::int64 sampleCount = 0; // total samples (playback rate)
    int channelCount = 0;
    // Per-level per-channel min/max, channel-interleaved:
    //   minValues[level][ch * blockCount(level) + block]
    // where blockCount(level) = ceil(sampleCount / blockSize(level)).
    std::vector<float> minValues[levelCount];
    std::vector<float> maxValues[levelCount];

    // Block count of one channel at `level` (all channels share it).
    juce::int64 blockCount(int level) const
    {
        return (sampleCount + blockSize(level) - 1) / blockSize(level);
    }
    int channelOffset(int level, int channel) const
    {
        return (int) (juce::jmin(juce::jmax(0, channel), channelCount - 1) * blockCount(level));
    }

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
    // samples for the finest level (per-channel min/max), then cheap
    // min-of-mins / max-of-maxes downsampling passes per channel. Returns a
    // valid (possibly empty) object.
    static std::shared_ptr<ClipPeaks> fromBuffer(const juce::AudioBuffer<float>& samples);

    // Disk round-trip (little-endian, magic-versioned; layout in
    // ClipPeaks.cpp). readFile returns nullptr on any mismatch (missing /
    // corrupt / older format) so the caller recomputes and rewrites.
    static std::shared_ptr<ClipPeaks> readFile(const juce::File& file);
    bool writeFile(const juce::File& file) const;
};
