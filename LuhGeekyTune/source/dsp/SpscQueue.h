// LuhGeekyTune - lock-free single-producer / single-consumer queue (audio thread -> UI thread).
#pragma once

#include <atomic>
#include <cstddef>
#include <vector>

namespace yt::dsp
{
template <typename T>
class SpscQueue
{
public:
    explicit SpscQueue (size_t capacityPow2 = 4096) : buffer (capacityPow2), mask (capacityPow2 - 1) {}

    // Producer side. Returns false (and drops the item) when the consumer has fallen behind.
    bool push (const T& item) noexcept
    {
        const size_t w = writeIndex.load (std::memory_order_relaxed);
        const size_t r = readIndex.load (std::memory_order_acquire);
        if (w - r >= buffer.size())
            return false;
        buffer[w & mask] = item;
        writeIndex.store (w + 1, std::memory_order_release);
        return true;
    }

    // Consumer side.
    bool pop (T& item) noexcept
    {
        const size_t r = readIndex.load (std::memory_order_relaxed);
        const size_t w = writeIndex.load (std::memory_order_acquire);
        if (r == w)
            return false;
        item = buffer[r & mask];
        readIndex.store (r + 1, std::memory_order_release);
        return true;
    }

private:
    std::vector<T> buffer;
    size_t mask;
    std::atomic<size_t> writeIndex { 0 }, readIndex { 0 };
};

} // namespace yt::dsp
