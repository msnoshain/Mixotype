#include "ClipPeaks.h"
#include <cstring>

namespace
{
    // On-disk layout (all little-endian):
    //   char[8]   magic "MIXOPEAK"
    //   u32       version (= 2; v1 stored channel-aggregated min/max, v2
    //             stores PER CHANNEL, interleaved ch0..chN per block)
    //   u32       channelCount
    //   u64       sampleCount
    //   u64[3]    blockCount per level
    //   per level, per channel: float min[blockCount], float max[blockCount]
    // The block counts must match ceil(sampleCount / blockSize), which is
    // checked on read so truncation/corruption is detected and the cache is
    // recomputed (an old v1 file also fails the version check and is
    // recomputed in the new format). Floats are raw native bytes
    // (little-endian x86-64), the same byte-order assumption as the float32
    // SRC cache WAVs.
    constexpr char magic[] = "MIXOPEAK";
    constexpr int headerBytes = 8 + 4 + 4 + 8 + 8 * ClipPeaks::levelCount;

    juce::int64 expectedFileSize(int channelCount,
                                 const juce::int64 blockCounts[ClipPeaks::levelCount])
    {
        juce::int64 bytes = headerBytes;
        for (int level = 0; level < ClipPeaks::levelCount; ++level)
            bytes += channelCount * blockCounts[level] * 2 * (juce::int64) sizeof(float);
        return bytes;
    }
}

std::shared_ptr<ClipPeaks> ClipPeaks::fromBuffer(const juce::AudioBuffer<float>& samples)
{
    auto peaks = std::make_shared<ClipPeaks>();
    peaks->sampleCount = samples.getNumSamples();
    peaks->channelCount = samples.getNumChannels();
    if (peaks->sampleCount <= 0 || peaks->channelCount <= 0)
        return peaks; // empty buffer: valid object, nothing to draw

    const juce::int64 count = peaks->sampleCount;
    const int numChannels = peaks->channelCount;

    // Finest level: one pass over the raw samples, block by block (the
    // per-sample block index walk avoids a division per sample), keeping a
    // separate min/max per channel (interleaved: ch0 block0, ch1 block0,
    // ch0 block1, ... - see channelOffset).
    {
        const auto blockCount0 = (size_t) ((count + finestBlockSize - 1) / finestBlockSize);
        auto& mins = peaks->minValues[0];
        auto& maxs = peaks->maxValues[0];
        mins.assign((size_t) numChannels * blockCount0, 1.0f);
        maxs.assign(mins.size(), -1.0f);

        juce::int64 block = 0;
        for (juce::int64 start = 0; start < count; start += finestBlockSize)
        {
            const juce::int64 end = juce::jmin(start + finestBlockSize, count);
            for (int ch = 0; ch < numChannels; ++ch)
            {
                float mn = 1.0f, mx = -1.0f;
                const float* p = samples.getReadPointer(ch) + start;
                for (juce::int64 s = start; s < end; ++s)
                {
                    const float v = *p++;
                    mn = juce::jmin(mn, v);
                    mx = juce::jmax(mx, v);
                }
                // Channel-major interleaving (matching channelOffset): all of
                // ch0's blocks, then ch1's.
                const size_t out = (size_t) ch * blockCount0 + (size_t) block;
                mins[out] = mn;
                maxs[out] = mx;
            }
            ++block;
        }
    }

    // Coarser levels: min-of-mins / max-of-maxes over groups of 16 blocks,
    // per channel (the grouping never crosses a channel boundary).
    for (int level = 1; level < levelCount; ++level)
    {
        const int group = blockSize(level) / blockSize(level - 1);
        const auto prevBlocks = peaks->blockCount(level - 1);
        const auto blocks = peaks->blockCount(level);
        const auto& prevMins = peaks->minValues[level - 1];
        const auto& prevMaxs = peaks->maxValues[level - 1];
        auto& mins = peaks->minValues[level];
        auto& maxs = peaks->maxValues[level];
        mins.assign((size_t) numChannels * (size_t) blocks, 1.0f);
        maxs.assign(mins.size(), -1.0f);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const size_t inBase = (size_t) ch * (size_t) prevBlocks;
            const size_t outBase = (size_t) ch * (size_t) blocks;
            for (juce::int64 b = 0; b < prevBlocks; ++b)
            {
                const size_t out = outBase + (size_t) (b / group);
                mins[out] = juce::jmin(mins[out], prevMins[inBase + (size_t) b]);
                maxs[out] = juce::jmax(maxs[out], prevMaxs[inBase + (size_t) b]);
            }
        }
    }

    return peaks;
}

std::shared_ptr<ClipPeaks> ClipPeaks::readFile(const juce::File& file)
{
    juce::MemoryBlock data;
    if (!file.loadFileAsData(data) || data.getSize() < (size_t) headerBytes)
        return nullptr;

    juce::MemoryInputStream in(data, false);
    if (in.getData() == nullptr || std::memcmp(in.getData(), magic, 8) != 0)
        return nullptr;
    in.skipNextBytes(8);
    if (in.readInt() != 2)
        return nullptr; // unknown format version (v1 files recompute)

    auto peaks = std::make_shared<ClipPeaks>();
    peaks->channelCount = in.readInt();
    peaks->sampleCount = in.readInt64();
    if (peaks->channelCount <= 0 || peaks->sampleCount <= 0)
        return nullptr;

    juce::int64 blockCounts[levelCount];
    for (int level = 0; level < levelCount; ++level)
        blockCounts[level] = in.readInt64();

    // Validate the counts against the geometry and the total file size
    // (rejects corrupt headers, truncated files and files that grew by
    // appends). Per-channel interleaving multiplies every level by the
    // channel count.
    for (int level = 0; level < levelCount; ++level)
    {
        const juce::int64 expected = (peaks->sampleCount + blockSize(level) - 1) / blockSize(level);
        if (blockCounts[level] != expected)
            return nullptr;
    }
    if (data.getSize() != (size_t) expectedFileSize(peaks->channelCount, blockCounts))
        return nullptr;

    for (int level = 0; level < levelCount; ++level)
    {
        auto& mins = peaks->minValues[level];
        auto& maxs = peaks->maxValues[level];
        const size_t count = (size_t) blockCounts[level] * (size_t) peaks->channelCount;
        mins.resize(count);
        maxs.resize(count);
        if (count > 0)
        {
            in.read(mins.data(), count * sizeof(float));
            in.read(maxs.data(), count * sizeof(float));
        }
    }

    return peaks;
}

bool ClipPeaks::writeFile(const juce::File& file) const
{
    // Per-channel interleaving: every level's per-channel block count.
    juce::int64 blockCounts[levelCount];
    for (int level = 0; level < levelCount; ++level)
        blockCounts[level] = (juce::int64) minValues[level].size() / (juce::int64) channelCount;

    // JUCE 9's createOutputStream opens in append mode (OPEN_ALWAYS +
    // seek-to-end), so an existing file must be removed first - otherwise
    // every rewrite would concatenate another copy (see Agents.md §6.5).
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return false;

    stream->write(magic, 8);
    stream->writeInt(2);
    stream->writeInt(channelCount);
    stream->writeInt64(sampleCount);
    for (int level = 0; level < levelCount; ++level)
        stream->writeInt64(blockCounts[level]);
    for (int level = 0; level < levelCount; ++level)
    {
        const size_t bytes = (size_t) minValues[level].size() * sizeof(float);
        if (bytes > 0)
        {
            stream->write(minValues[level].data(), bytes);
            stream->write(maxValues[level].data(), bytes);
        }
    }
    return true;
}
