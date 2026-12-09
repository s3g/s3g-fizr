#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace fizr {

class CaptureQueue {
public:
    static constexpr int BlockFrames = 1024;

    struct Block {
        std::array<int16_t, BlockFrames * 2> samples{};
        int64_t timeUs = 0;
        int frames = 0, rate = 0;
    };

    void enable(bool enabled) noexcept {
        if (enabled) {
            read_.store(written_.load(std::memory_order_acquire), std::memory_order_release);
            drops_.store(0, std::memory_order_relaxed);
        }
        enabled_.store(enabled, std::memory_order_release);
    }

    bool enabled() const noexcept { return enabled_.load(std::memory_order_acquire); }
    int drops() const noexcept { return drops_.load(std::memory_order_relaxed); }

    void write(const float* stereo, int frames, int rate, int64_t timeUs) noexcept {
        for (int offset = 0; offset < frames; offset += BlockFrames) {
            const uint32_t index = written_.load(std::memory_order_relaxed);
            if (index - read_.load(std::memory_order_acquire) >= Capacity) {
                drops_.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            auto& block = blocks_[index % Capacity];
            block.frames = std::min(BlockFrames, frames - offset);
            block.rate = rate;
            block.timeUs = timeUs + static_cast<int64_t>(offset) * 1000000 / rate;
            for (int i = 0; i < block.frames * 2; ++i) {
                const float sample = std::clamp(stereo[offset * 2 + i], -1.f, 32767.f / 32768.f);
                block.samples[i] = static_cast<int16_t>(std::lrint(sample * 32768.f));
            }
            written_.store(index + 1, std::memory_order_release);
        }
    }

    bool read(Block& output) noexcept {
        const uint32_t index = read_.load(std::memory_order_relaxed);
        if (index == written_.load(std::memory_order_acquire)) return false;
        output = blocks_[index % Capacity];
        read_.store(index + 1, std::memory_order_release);
        return true;
    }

private:
    static constexpr uint32_t Capacity = 256;
    std::array<Block, Capacity> blocks_{};
    std::atomic<uint32_t> read_{0}, written_{0};
    std::atomic<bool> enabled_{false};
    std::atomic<int> drops_{0};
};

} // namespace fizr
