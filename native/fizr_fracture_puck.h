#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fizr {

struct PuckShape {
    int interval, reach;
    float slew, holeChance, holeFraction, inversion;
    int grainHop;
    float grainAmount, grainSlew, grainScatter, extraJitter, grainSpeed;

    static PuckShape make(int sampleRate, float rate, float hole, float edge, float space, float grain,
                          float window=.5f, float cutZ=0, float spliceZ=0, float grainZ=0) noexcept {
        // Two overlapping windows per node. SPACE stretches each grain; RATE shortens it.
        const float hopSeconds = std::clamp((.009f + .034f * space) * std::exp2(4.f*(window-.5f)) / (1.f + 1.6f * rate), .002f, .075f);
        return {int(sampleRate / (1.5f + 46.f * rate * rate)),
                std::max(2, int(sampleRate * (.004f + .135f * space) * (1.f+1.5f*spliceZ))),
                1.f / std::max(2, int(sampleRate * (.0004f + .005f * (1.f-edge)*(1.f-edge)))),
                hole, .08f + .85f * space, .15f + .6f * edge,
                std::max(2, int(sampleRate * hopSeconds)), grain, 1.f / (.006f * sampleRate), edge, .45f*cutZ, 1.f+grainZ};
    }
};

// Each node records the signal before its cut. Returning the result to the matrix
// lets a missing or inverted fragment change what circulates on the next sample.
class FractureCell {
public:
    void prepare(unsigned node) {
        history_.resize(Size);
        reset(node);
    }
    void reset(unsigned node) noexcept {
        seed_ = 0x85ebca6bu * (1 + node);
        write_ = available_ = clock_ = held_ = offset_ = pendingOffset_ = 0;
        sign_ = pendingSign_ = gain_ = 1.f;
        engaged_ = switching_ = false;
        grainSeed_ = seed_ ^ 0x6d2b79f5u;
        grainMix_ = 0.f;
        hop_ = hopFrame_ = 0;
    }
    float opening() const noexcept { return gain_; }

    float process(float input, bool active, const PuckShape& p) noexcept {
        const int current = write_;
        history_[current] = input;
        write_ = (write_ + 1) & (Size - 1);
        // Count previous frames only: an initial splice must never reach unfilled history.
        const int past = available_;
        available_ = std::min(Size - 1, available_ + 1);
        if (!active && !engaged_ && !switching_ && gain_ == 1.f && grainMix_ == 0.f) return input;
        if (active) {
            // A move from slow to fast takes effect within one new clock period.
            clock_ = std::min(clock_, p.interval + p.interval / 2);
            if (!engaged_ || --clock_ <= 0) {
                const float roll = random();
                clock_ = std::max(1, int(p.interval * (.60f + .80f*roll + p.extraJitter*(2.f*roll-1.f))));
                bool hole = random() < p.holeChance;
                int reach = std::min(past, p.reach);
                pendingOffset_ = hole || reach == 0 ? 0 : 1 + int(random() * reach);
                pendingSign_ = !hole && random() < p.inversion ? -1.f : 1.f;
                held_ = hole ? std::max(1, int(clock_ * p.holeFraction)) : 0;
                switching_ = true;
            }
        } else if (engaged_) {
            held_ = clock_ = pendingOffset_ = 0;
            pendingSign_ = 1.f;
            switching_ = offset_ != 0 || sign_ != 1.f;
        }
        engaged_ = active;
        if (switching_) {
            gain_ = std::max(0.f, gain_ - p.slew);
            if (gain_ == 0.f) {
                offset_ = pendingOffset_;
                sign_ = pendingSign_;
                switching_ = false;
            }
        } else if (held_ > 0) {
            --held_;
        } else if (gain_ < 1.f) {
            gain_ = std::min(1.f, gain_ + p.slew);
        }
        float sample = history_[(current - offset_) & (Size - 1)];
        const float target = active ? p.grainAmount : 0.f;
        if (target > 0.f || grainMix_ > 0.f) {
            grainMix_ += std::clamp(target - grainMix_, -p.grainSlew, p.grainSlew);
            if (grainMix_ > 0.f) {
                float grains = readGrains(current, past, p);
                sample += grainMix_ * (grains - sample);
            } else {
                hop_ = 0;
            }
        }
        // Gaps close the whole grain pair before the result returns to the matrix.
        return sample * sign_ * gain_;
    }

private:
    // Leave room for two overlapping reverse grains at 96 kHz.
    static constexpr int Size = 32768;
    struct Head {
        float age = 0.f, ageStep = 0.f;
    };
    Head fading_, rising_;
    int hop_ = 0, hopFrame_ = 0;
    float inverseHop_ = 0.f, grainMix_ = 0.f;
    uint32_t grainSeed_ = 1;

    Head launchGrain(int past, const PuckShape& p) noexcept {
        // An independent random stream keeps the cut rhythm identical at every blend.
        float speed = p.grainSpeed * (1.f + p.grainScatter * (2.f * nextRandom(grainSeed_) - 1.f) * .65f);
        if (nextRandom(grainSeed_) < .45f * p.grainScatter) speed = -speed;
        const float ageStep = 1.f - speed;
        // At a new scene the history may be shorter than a forward grain.
        const float reserve = std::max(0.f, -ageStep * (2*p.grainHop));
        if (past < reserve) return {float(past) * .5f, 0.f};
        float upper = float(std::min(past, p.reach));
        upper = std::min(upper, std::max(0.f, Size - 2.f - std::max(0.f, ageStep * (2*p.grainHop))));
        float lower = std::min(reserve, upper);
        return {lower + nextRandom(grainSeed_) * (upper - lower), ageStep};
    }

    float readHead(Head& head, int current, int past) const noexcept {
        const float age = std::clamp(head.age, 0.f, float(past));
        head.age = age + head.ageStep;
        const int whole = int(age);
        const float a = history_[(current - whole) & (Size-1)];
        const float b = history_[(current - whole - 1) & (Size-1)];
        return a + (age - whole) * (b - a);
    }

    float readGrains(int current, int past, const PuckShape& p) noexcept {
        if (hop_ == 0 || hopFrame_ == hop_) {
            fading_ = hop_ == 0 ? Head{float(offset_), 0.f} : rising_;
            rising_ = launchGrain(past, p);
            hop_ = p.grainHop;
            inverseHop_ = 1.f / hop_;
            hopFrame_ = 0;
        }
        const float phase = hopFrame_++ * inverseHop_;
        const float w = phase * phase * (3.f - 2.f * phase);
        const float a = readHead(fading_, current, past);
        const float b = readHead(rising_, current, past);
        return a + w * (b - a); // Complementary windows keep overlap at unity gain.
    }
    static float nextRandom(uint32_t& seed) noexcept {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return float(seed >> 8) * (1.f / 16777216.f);
    }
    float random() noexcept { return nextRandom(seed_); }
    std::vector<float> history_;
    uint32_t seed_ = 1;
    int write_ = 0, available_ = 0, clock_ = 0, held_ = 0, offset_ = 0, pendingOffset_ = 0;
    float sign_ = 1.f, pendingSign_ = 1.f, gain_ = 1.f;
    bool engaged_ = false, switching_ = false;
};
}
