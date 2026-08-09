#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <vector>

// A lock-free command queue carrying control-thread commands to the audio
// thread (spec S6 architecture: CommandDispatcher -> lock-free queue ->
// audio thread). Multi-producer / single-consumer:
//   - Producers (control/UI threads) serialize their appends with a small
//     mutex; they never block the consumer.
//   - The consumer (audio thread) drains without taking any lock, using an
//     SPSC ring-buffer handshake (writePos/readPos atomics).
// Commands are applied by the audio thread at the start of each block, so the
// shared state (e.g. the automation map) is mutated only on the audio thread.
struct AudioCommand
{
    enum class Type : juce::uint8
    {
        none,
        automationSetPoint,
        automationRemovePoint,
        automationClear,          // erase one curve (trackId + paramId)
        automationClearTrack,     // erase every curve of trackId
        automationRemovePluginCurves, // erase "plugin:<index>:" curves, renumber higher down
        automationRemovePostFaderPluginCurves, // erase "postfader:<index>:" curves, renumber higher down
        automationRemoveSendCurves,   // erase "send:<index>:" curves, renumber higher down
        automationSwapPluginCurves,   // swap the "plugin:<i>:" / "plugin:<j>:" segments
        automationSwapPostFaderPluginCurves // swap the "postfader:<i>:" / "postfader:<j>:" segments
    };

    Type type = Type::none;
    int trackId = -1;
    int index = 0;
    int index2 = 0;            // second index (swap commands)
    double time = 0.0;
    float value = 0.0f;
    juce::String paramId;   // moved, never copied, by the consumer
};

class AudioCommandQueue
{
public:
    explicit AudioCommandQueue(size_t capacity = 256)
        : capacity(capacity), slots(capacity)
    {
        writePos.store(0);
        readPos.store(0);
    }

    // Producer side. Returns false if the queue is full (command dropped).
    bool push(AudioCommand&& cmd)
    {
        const juce::ScopedLock lock(producerLock);

        const size_t wp = writePos.load(std::memory_order_relaxed);
        const size_t rp = readPos.load(std::memory_order_acquire);
        if (wp - rp >= capacity)
            return false;

        slots[wp % capacity] = std::move(cmd);
        writePos.store(wp + 1, std::memory_order_release);
        return true;
    }

    // Consumer side (audio thread). Lock-free. Returns false when empty.
    bool pop(AudioCommand& out)
    {
        const size_t rp = readPos.load(std::memory_order_relaxed);
        const size_t wp = writePos.load(std::memory_order_acquire);
        if (rp == wp)
            return false;

        out = std::move(slots[rp % capacity]);
        readPos.store(rp + 1, std::memory_order_release);
        return true;
    }

private:
    size_t capacity;
    std::vector<AudioCommand> slots;
    juce::CriticalSection producerLock; // serialises producers; never touched by the consumer
    std::atomic<size_t> writePos;
    std::atomic<size_t> readPos;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioCommandQueue)
};
