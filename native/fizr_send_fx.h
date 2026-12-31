#pragma once

#include "fizr_rout_reverb.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace fizr {

// Clearing a scene invalidates old samples without clearing long buffers on the audio thread.
class FxLine {
public:
    void prepare(int samples) {
        data_.assign(samples + 1, 0.f);
        reset();
    }
    void reset() noexcept { head_ = valid_ = 0; }
    float tap(int delay) const noexcept {
        if (delay > valid_) return 0.f;
        int pos = head_ - delay;
        return data_[pos < 0 ? pos + size() : pos];
    }
    void put(float value) noexcept {
        data_[head_] = std::abs(value) < 1.e-18f ? 0.f : value;
        if (++head_ == size()) head_ = 0;
        if (valid_ < size() - 1) ++valid_;
    }
private:
    int size() const noexcept { return static_cast<int>(data_.size()); }
    std::vector<float> data_;
    int head_ = 0, valid_ = 0;
};

// Stereo delay and returns ported from ROUT's RoutPercussionMix. FIZR supplies milliseconds.
class SendEffects {
public:
    void prepare(int rate) {
        rate_ = rate;
        for (auto& line : delay_) line.prepare(rate * 2);
        reverb_.prepare(rate);
        slew_ = 200.f / rate;
        fadeFrames_ = std::max(1, rate / 50);
        reset();
    }

    void reset() noexcept {
        for (auto& line : delay_) line.reset();
        reverb_.reset();
        tone_.fill(0);
        tail_ = fade_ = 0;
        oldTap_ = nextTap_ = wantedTap_;
    }

    void settings(float ms, float feedback, float delayReturn, float tone, float crossfeed,
                  int type, float decayMs, float preMs, float verbTone, float width,
                  float verbReturn, bool initial) noexcept {
        wantedTap_ = std::clamp(static_cast<int>(std::lround(ms * .001f * rate_)), 1, rate_ * 2);
        if (!tail_) { nextTap_ = wantedTap_; fade_ = 0; }
        else if (wantedTap_ != nextTap_) tail_ = std::max(tail_, wantedTap_ + fadeFrames_ + 1);
        feedback_ = feedback;
        cross_ = crossfeed;
        coefficient_ = .025f + .48f * tone;
        returnTargets_ = {delayReturn, verbReturn};
        if (initial) returns_ = returnTargets_;
        reverb_.configure(type, decayMs, preMs, verbTone * 100, width * 100);
    }

    bool ringing() const noexcept { return tail_ > 0 || reverb_.ringing(); }

    void process(float dl, float dr, float vl, float vr, float& left, float& right, float* fx = nullptr) noexcept {
        for (int i = 0; i < 2; ++i) returns_[i] += slew_ * (returnTargets_[i] - returns_[i]);
        // Wait at least one whole tap between decisions: an empty interval can
        // precede an audible repeat. Track the signal written back into the line.
        const int quietFrames = std::max(nextTap_, wantedTap_) + fadeFrames_ + 1;
        if (std::abs(dl) + std::abs(dr) > 1.e-9f) tail_ = quietFrames;
        if (tail_ > 0) {
            if (!fade_ && wantedTap_ != nextTap_) {
                oldTap_ = nextTap_;
                nextTap_ = wantedTap_;
                fade_ = fadeFrames_;
            }
            for (int i = 0; i < 2; ++i) {
                float value = delay_[i].tap(nextTap_);
                if (fade_) value += (delay_[i].tap(oldTap_) - value) * fade_ / (rate_ / 50.f);
                tone_[i] += coefficient_ * (value - tone_[i]);
            }
            const float loopL = feedback_ * (tone_[0] * (1 - cross_) + tone_[1] * cross_);
            const float loopR = feedback_ * (tone_[1] * (1 - cross_) + tone_[0] * cross_);
            delay_[0].put(dl + loopL);
            delay_[1].put(dr + loopR);
            if (std::max(std::abs(loopL), std::abs(loopR)) > 1.e-6f)
                tail_ = std::max(tail_, quietFrames);
            if (fx) {
                fx[0] = tone_[0] * returns_[0];
                fx[1] = tone_[1] * returns_[0];
            }
            left += tone_[0] * returns_[0];
            right += tone_[1] * returns_[0];
            if (fade_) --fade_;
            if (--tail_ == 0) {
                for (auto& line : delay_) line.reset();
                tone_.fill(0);
            }
        }
        reverb_.process(vl, vr);
        if (fx) {
            fx[2] = reverb_.left * returns_[1];
            fx[3] = reverb_.right * returns_[1];
        }
        left += reverb_.left * returns_[1];
        right += reverb_.right * returns_[1];
    }

private:
    int rate_ = 48000, wantedTap_ = 1, oldTap_ = 1, nextTap_ = 1, fade_ = 0, fadeFrames_ = 1, tail_ = 0;
    float slew_ = 1, coefficient_ = .25f, feedback_ = 0, cross_ = 0;
    std::array<float, 2> tone_{}, returns_{}, returnTargets_{};
    std::array<FxLine, 2> delay_;
    RoutReverb reverb_;
};
} // namespace fizr
