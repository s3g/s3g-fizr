#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace fizr {

// One audio-thread writer and one UI reader. A reader owns a complete window
// until it returns, and a slow reader never makes the audio callback wait.
template <int Channels>
class AnalysisWindows {
public:
    static constexpr int MaxFrames = 4096, Capacity = 4;

    void prepare(int rate) noexcept {
        window_ = rate >= 64000 ? 4096 : rate >= 32000 ? 2048 : 1024;
        read_.store(written_.load(std::memory_order_relaxed), std::memory_order_relaxed);
        filled_ = 0;
    }

    bool enabled() const noexcept { return request_.load(std::memory_order_acquire) & 1u; }

    void enable(bool enabled) noexcept {
        const auto request = request_.load(std::memory_order_relaxed);
        if ((request & 1u) == enabled) return;
        read_.store(written_.load(std::memory_order_acquire), std::memory_order_release);
        request_.store(request + 1, std::memory_order_release);
    }

    void write(const float* samples, int frames) noexcept {
        const auto request = request_.load(std::memory_order_acquire);
        if (!(request & 1u)) return;
        if (generation_ != request) {
            generation_ = request;
            filled_ = 0;
        }
        while (frames > 0) {
            const auto index = written_.load(std::memory_order_relaxed);
            if (index - read_.load(std::memory_order_acquire) >= Capacity) return;
            auto& block = blocks_[index % Capacity];
            const int count = std::min(frames, window_ - filled_);
            std::copy_n(samples, count * Channels, block.samples.data() + filled_ * Channels);
            filled_ += count;
            frames -= count;
            samples += count * Channels;
            if (filled_ == window_) {
                block.generation = request;
                filled_ = 0;
                written_.store(index + 1, std::memory_order_release);
            }
        }
    }

    template <class Consumer>
    int read(Consumer consume) noexcept {
        const auto request = request_.load(std::memory_order_relaxed);
        if (!(request & 1u)) return 0;
        const auto written = written_.load(std::memory_order_acquire);
        for (auto index = read_.load(std::memory_order_relaxed); index != written; ++index) {
            const auto& block = blocks_[index % Capacity];
            const bool current = block.generation == request;
            if (current) consume(block.samples.data(), window_);
            read_.store(index + 1, std::memory_order_release);
            if (current) return window_;
        }
        return 0;
    }

private:
    struct Block {
        std::array<float, MaxFrames * Channels> samples{};
        uint32_t generation = 0;
    };

    std::array<Block, Capacity> blocks_{};
    std::atomic<uint32_t> read_{0}, written_{0}, request_{0};
    uint32_t generation_ = 0;
    int filled_ = 0, window_ = 2048;
};

using AnalysisTap = AnalysisWindows<2>;

} // namespace fizr
