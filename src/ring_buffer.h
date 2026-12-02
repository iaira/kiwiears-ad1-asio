#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>

namespace kiwiears {

// Lock-free Single-Producer Single-Consumer (SPSC) frame ring buffer for int32_t audio.
// Capacity is always rounded up to a power of two frames.
class AudioRingBuffer {
public:
    AudioRingBuffer() = default;

    void init(uint32_t minCapacityFrames, uint32_t channels) {
        uint32_t cap = 1;
        while (cap < minCapacityFrames) {
            cap <<= 1;
        }
        capacity_ = cap;
        mask_ = cap - 1;
        channels_ = channels;
        data_.assign(static_cast<size_t>(cap) * channels, 0);
        clear();
    }

    void clear() noexcept {
        readPos_.store(0, std::memory_order_relaxed);
        writePos_.store(0, std::memory_order_relaxed);
    }

    uint32_t capacity() const noexcept { return capacity_; }
    uint32_t channels() const noexcept { return channels_; }

    uint32_t availableRead() const noexcept {
        const uint32_t w = writePos_.load(std::memory_order_acquire);
        const uint32_t r = readPos_.load(std::memory_order_relaxed);
        return w - r;
    }

    uint32_t availableWrite() const noexcept {
        const uint32_t w = writePos_.load(std::memory_order_relaxed);
        const uint32_t r = readPos_.load(std::memory_order_acquire);
        return capacity_ - (w - r);
    }

    // Interleaved write: returns frames actually written.
    uint32_t writeInterleaved(const int32_t* src, uint32_t frames) noexcept {
        const uint32_t avail = availableWrite();
        const uint32_t toWrite = (frames < avail) ? frames : avail;
        if (toWrite == 0) return 0;

        const uint32_t w = writePos_.load(std::memory_order_relaxed);
        const uint32_t idx = w & mask_;
        const uint32_t first = (toWrite < (capacity_ - idx)) ? toWrite : (capacity_ - idx);
        const uint32_t second = toWrite - first;

        std::memcpy(&data_[static_cast<size_t>(idx) * channels_],
                    src,
                    static_cast<size_t>(first) * channels_ * sizeof(int32_t));
        if (second > 0) {
            std::memcpy(&data_[0],
                        src + static_cast<size_t>(first) * channels_,
                        static_cast<size_t>(second) * channels_ * sizeof(int32_t));
        }

        writePos_.store(w + toWrite, std::memory_order_release);
        return toWrite;
    }

    // Stereo de-interleaved write (for ASIO output double-buffers L, R).
    uint32_t writeStereoPlanar(const int32_t* left, const int32_t* right, uint32_t frames) noexcept {
        const uint32_t avail = availableWrite();
        const uint32_t toWrite = (frames < avail) ? frames : avail;
        if (toWrite == 0) return 0;

        const uint32_t w = writePos_.load(std::memory_order_relaxed);
        for (uint32_t i = 0; i < toWrite; ++i) {
            const size_t pos = static_cast<size_t>((w + i) & mask_) * 2;
            data_[pos]     = left  ? left[i]  : 0;
            data_[pos + 1] = right ? right[i] : 0;
        }
        writePos_.store(w + toWrite, std::memory_order_release);
        return toWrite;
    }

    // Interleaved read: returns frames actually read.
    uint32_t readInterleaved(int32_t* dst, uint32_t frames) noexcept {
        const uint32_t avail = availableRead();
        const uint32_t toRead = (frames < avail) ? frames : avail;
        if (toRead == 0) return 0;

        const uint32_t r = readPos_.load(std::memory_order_relaxed);
        const uint32_t idx = r & mask_;
        const uint32_t first = (toRead < (capacity_ - idx)) ? toRead : (capacity_ - idx);
        const uint32_t second = toRead - first;

        std::memcpy(dst,
                    &data_[static_cast<size_t>(idx) * channels_],
                    static_cast<size_t>(first) * channels_ * sizeof(int32_t));
        if (second > 0) {
            std::memcpy(dst + static_cast<size_t>(first) * channels_,
                        &data_[0],
                        static_cast<size_t>(second) * channels_ * sizeof(int32_t));
        }

        readPos_.store(r + toRead, std::memory_order_release);
        return toRead;
    }

    // Advance read pointer directly (drop oldest frames, e.g., to prevent capture drift).
    void drop(uint32_t frames) noexcept {
        const uint32_t avail = availableRead();
        const uint32_t toDrop = (frames < avail) ? frames : avail;
        const uint32_t r = readPos_.load(std::memory_order_relaxed);
        readPos_.store(r + toDrop, std::memory_order_release);
    }

private:
    std::vector<int32_t>  data_;
    uint32_t              capacity_ = 0;
    uint32_t              mask_     = 0;
    uint32_t              channels_ = 0;
    alignas(64) std::atomic<uint32_t> readPos_{ 0 };
    alignas(64) std::atomic<uint32_t> writePos_{ 0 };
};

} // namespace kiwiears
