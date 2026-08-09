#include "ClipPeaks.h"
#include <cstring>

namespace
{
    // On-disk layout (all little-endian):
    //   char[8]   magic "MIXOPEAK"
    //   u32       version (= 1)
    //   u32       channelCount
    //   u64       sampleCount
    //   u64[3]    blockCount per level
    //   per level: float min[blockCount], float max[blockCount]
    // The block counts must match ceil(sampleCount / blockSize), which is
    // checked on read so truncation/corruption is detected and the cache is
    // recomputed. Floats are raw native bytes (little-endian x86-64), the
    // same byte-order assumption as the float32 SRC cache WAVs.
    constexpr char magic[] = "MIXOPEAK";
    constexpr int headerBytes = 8 + 4 + 4 + 8 + 8 * ClipPeaks::levelCount;

    juce::int64 expectedFileSize(const juce::int64 blockCounts[ClipPeaks::levelCount])
    {
        juce::int64 bytes = headerBytes;
        for (int level = 0; level < ClipPeaks::levelCount; ++level)
            bytes += blockCounts[level] * 2 * (juce::int64) sizeof(float);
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

    // Finest level: one pass over the raw samples, block by block (the
    // per-sample block index walk avoids a division per sample).
    {
        auto& mins = peaks->minValues[0];
        auto& maxs = peaks->maxValues[0];
        mins.assign((size_t) ((count + finestBlockSize - 1) / finestBlockSize), 1.0f);
        maxs.assign(mins.size(), -1.0f);

        juce::int64 block = 0;
        for (juce::int64 start = 0; start < count; start += finestBlockSize)
        {
            const juce::int64 end = juce::jmin(start + finestBlockSize, count);
            float mn = 1.0f, mx = -1.0f;
            for (int ch = 0; ch < peaks->channelCount; ++ch)
            {
                const float* p = samples.getReadPointer(ch) + start;
                for (juce::int64 s = start; s < end; ++s)
                {
                    const float v = *p++;
                    mn = juce::jmin(mn, v);
                    mx = juce::jmax(mx, v);
                }
            }
            mins[(size_t) block] = mn;
            maxs[(size_t) block] = mx;
            ++block;
        }
    }

    // Coarser levels: min-of-mins / max-of-maxes over groups of 16 blocks.
    for (int level = 1; level < levelCount; ++level)
    {
        const int group = blockSize(level) / blockSize(level - 1);
        const auto& prevMins = peaks->minValues[level - 1];
        const auto& prevMaxs = peaks->maxValues[level - 1];
        auto& mins = peaks->minValues[level];
        auto& maxs = peaks->maxValues[level];
        mins.assign((prevMins.size() + (size_t) group - 1) / (size_t) group, 1.0f);
        maxs.assign(mins.size(), -1.0f);

        for (size_t b = 0; b < prevMins.size(); ++b)
        {
            const size_t out = b / (size_t) group;
            mins[out] = juce::jmin(mins[out], prevMins[b]);
            maxs[out] = juce::jmax(maxs[out], prevMaxs[b]);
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
    if (in.readInt() != 1)
        return nullptr; // unknown format version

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
    // appends).
    for (int level = 0; level < levelCount; ++level)
    {
        const juce::int64 expected = (peaks->sampleCount + blockSize(level) - 1) / blockSize(level);
        if (blockCounts[level] != expected)
            return nullptr;
    }
    if (data.getSize() != (size_t) expectedFileSize(blockCounts))
        return nullptr;

    for (int level = 0; level < levelCount; ++level)
    {
        auto& mins = peaks->minValues[level];
        auto& maxs = peaks->maxValues[level];
        mins.resize((size_t) blockCounts[level]);
        maxs.resize((size_t) blockCounts[level]);
        if (blockCounts[level] > 0)
        {
            in.read(mins.data(), (size_t) blockCounts[level] * sizeof(float));
            in.read(maxs.data(), (size_t) blockCounts[level] * sizeof(float));
        }
    }

    return peaks;
}

bool ClipPeaks::writeFile(const juce::File& file) const
{
    juce::int64 blockCounts[levelCount];
    for (int level = 0; level < levelCount; ++level)
        blockCounts[level] = (juce::int64) minValues[level].size();

    // JUCE 9's createOutputStream opens in append mode (OPEN_ALWAYS +
    // seek-to-end), so an existing file must be removed first - otherwise
    // every rewrite would concatenate another copy (see Agents.md §6.5).
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return false;

    stream->write(magic, 8);
    stream->writeInt(1);
    stream->writeInt(channelCount);
    stream->writeInt64(sampleCount);
    for (int level = 0; level < levelCount; ++level)
        stream->writeInt64(blockCounts[level]);
    for (int level = 0; level < levelCount; ++level)
    {
        if (blockCounts[level] > 0)
        {
            const size_t bytes = (size_t) blockCounts[level] * sizeof(float);
            stream->write(minValues[level].data(), bytes);
            stream->write(maxValues[level].data(), bytes);
        }
    }
    return true;
}
