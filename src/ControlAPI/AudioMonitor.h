#pragma once
#include <JuceHeader.h>
#include "../Utils/RingBuffer.h"
#include <atomic>

// Captures the master-bus output into a lock-free ring buffer so that an
// external AI process can read the mix in real time.
//
// Thread model: writeAudioBlock() is called from the audio thread every block
// (Engine::audioDeviceIOCallbackWithContext); readAudioBlock()/getStats() are
// called from the AI agent's thread. The interleave scratch buffer is
// pre-allocated in startMonitoring() so the audio thread never allocates; if
// the block size ever exceeds the scratch buffer the block is skipped instead
// of allocating.
//
// Data format: interleaved float32 PCM (sample-major, then channel), so a
// stereo block is written as [L,R,L,R,...]. Capacity defaults to one second
// of audio; when the consumer does not keep up, older data is overwritten and
// overflowCount is incremented.
class AudioMonitor
{
public:
    AudioMonitor();
    ~AudioMonitor();

    void startMonitoring(int numChannels = 2, int sampleRate = 44100);
    void stopMonitoring();
    bool isMonitoring() const { return monitoring.load(); }

    // Monitor configuration set by the last startMonitoring call (control
    // threads; read by the audio.getMonitorInfo RPC method).
    int getChannels() const { return channels.load(); }
    int getSampleRate() const { return sampleRate.load(); }
    // Ring-buffer capacity in samples (one second of audio at the configured
    // sample rate).
    size_t getCapacity() const { return capacity.load(); }

    // Called from the audio thread with the master-bus output.
    void writeAudioBlock(const float* const* channelData, int numChannels, int numSamples);

    // Called from the AI agent's side; returns interleaved float32 PCM.
    size_t readAudioBlock(float* interleavedData, size_t maxSamples);

    struct BufferStats
    {
        size_t availableToRead;
        size_t availableToWrite;
        size_t overflowCount;
    };
    BufferStats getStats() const;

private:
    std::atomic<bool> monitoring{false};
    std::atomic<int> channels{2};
    std::atomic<int> sampleRate{44100};
    std::atomic<size_t> capacity{44100};
    std::unique_ptr<RingBuffer<float>> ringBuffer;
    std::vector<float> interleaved;
    std::atomic<size_t> overflowCount{0};
    static constexpr size_t bufferSizeSeconds = 1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioMonitor)
};
