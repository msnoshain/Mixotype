#include "AudioMonitor.h"

AudioMonitor::AudioMonitor() = default;
AudioMonitor::~AudioMonitor() { stopMonitoring(); }

void AudioMonitor::startMonitoring(int channels, int sampleRate)
{
    stopMonitoring();

    this->channels.store(channels);
    this->sampleRate.store(sampleRate);
    this->capacity.store(static_cast<size_t>(sampleRate) * bufferSizeSeconds);

    const size_t bufferSize = static_cast<size_t>(sampleRate) * bufferSizeSeconds * static_cast<size_t>(channels);
    ringBuffer = std::make_unique<RingBuffer<float>>(bufferSize);
    // Pre-allocate the interleave scratch buffer so the audio thread never allocates.
    interleaved.resize(bufferSize);
    overflowCount.store(0);
    monitoring.store(true);
}

void AudioMonitor::stopMonitoring()
{
    monitoring.store(false);
    ringBuffer.reset();
    interleaved.clear();
}

void AudioMonitor::writeAudioBlock(const float* const* channelData, int channels, int numSamples)
{
    if (!monitoring.load() || ringBuffer == nullptr || channels <= 0 || numSamples <= 0)
        return;

    const size_t numFrames = static_cast<size_t>(numSamples) * static_cast<size_t>(channels);
    if (numFrames > interleaved.size())
        return; // buffer not sized for this channel layout; skip the block

    for (int s = 0; s < numSamples; ++s)
        for (int ch = 0; ch < channels; ++ch)
            interleaved[static_cast<size_t>(s) * static_cast<size_t>(channels) + static_cast<size_t>(ch)]
                = channelData[ch][s];

    const size_t written = ringBuffer->write(interleaved.data(), numFrames);
    if (written < numFrames)
        overflowCount.fetch_add(1, std::memory_order_relaxed);
}

size_t AudioMonitor::readAudioBlock(float* data, size_t maxSamples)
{
    if (!monitoring.load() || ringBuffer == nullptr) return 0;
    return ringBuffer->read(data, maxSamples);
}

AudioMonitor::BufferStats AudioMonitor::getStats() const
{
    BufferStats stats{};
    if (ringBuffer != nullptr)
    {
        stats.availableToRead = ringBuffer->getAvailableToRead();
        stats.availableToWrite = ringBuffer->getAvailableToWrite();
    }
    stats.overflowCount = overflowCount.load(std::memory_order_relaxed);
    return stats;
}
