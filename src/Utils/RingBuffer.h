#pragma once
#include <atomic>
#include <cstddef>
#include <algorithm>

// A lock-free single-producer / single-consumer ring buffer.
// The writer is the audio thread, the reader is the AI agent's thread.
// One slot is always kept empty so that full/empty states are unambiguous.
//
// Protocol: the writer publishes writePos with release ordering after writing
// data; the reader acquires it and may consume. The reader publishes readPos
// with release; the writer acquires it before writing new data. A producer
// may only touch slots the consumer has already released, and vice versa, so
// no other synchronisation is needed. Not safe for multiple producers or
// multiple consumers.
template <typename T>
class RingBuffer
{
public:
    explicit RingBuffer(size_t capacity)
        : capacity(capacity), buffer(new T[capacity])
    {
        writePos.store(0);
        readPos.store(0);
    }

    ~RingBuffer() { delete[] buffer; }

    RingBuffer(const RingBuffer&) = delete;
    RingBuffer& operator= (const RingBuffer&) = delete;

    size_t write(const T* data, size_t numItems)
    {
        size_t wp = writePos.load(std::memory_order_relaxed);
        size_t rp = readPos.load(std::memory_order_acquire);
        size_t available = capacity - ((wp - rp) % capacity);
        size_t toWrite = std::min(numItems, available - 1);

        for (size_t i = 0; i < toWrite; ++i)
            buffer[(wp + i) % capacity] = data[i];

        writePos.store((wp + toWrite) % capacity, std::memory_order_release);
        return toWrite;
    }

    size_t read(T* data, size_t maxItems)
    {
        size_t rp = readPos.load(std::memory_order_relaxed);
        size_t wp = writePos.load(std::memory_order_acquire);
        size_t available = (wp - rp + capacity) % capacity;
        size_t toRead = std::min(maxItems, available);

        for (size_t i = 0; i < toRead; ++i)
            data[i] = buffer[(rp + i) % capacity];

        readPos.store((rp + toRead) % capacity, std::memory_order_release);
        return toRead;
    }

    size_t getAvailableToRead() const
    {
        size_t rp = readPos.load(std::memory_order_acquire);
        size_t wp = writePos.load(std::memory_order_acquire);
        return (wp - rp + capacity) % capacity;
    }

    size_t getAvailableToWrite() const
    {
        size_t rp = readPos.load(std::memory_order_acquire);
        size_t wp = writePos.load(std::memory_order_acquire);
        return capacity - ((wp - rp) % capacity) - 1;
    }

    size_t getCapacity() const { return capacity; }

private:
    size_t capacity;
    T* buffer;
    std::atomic<size_t> writePos;
    std::atomic<size_t> readPos;
};
