#pragma once

#include "fizr_engine.h"

namespace fizr {

inline constexpr int SceneSlots = 8, ClipTicks = 4096, ClipPoints = 2048, ClipPacketSize = 2 + ClipPoints * 3;
using ClipPacket = std::array<float, ClipPacketSize>;

class ControlClip {
public:
    void load(const ClipPacket& packet, unsigned version) noexcept {
        durationMs_ = static_cast<int>(packet[0]);
        version_ = version;
        laneCount_ = 0;
        int previous = -1;
        const int count = static_cast<int>(packet[1]);
        for (int i = 0; i < count; ++i) {
            const int offset = 2 + i * 3;
            const int parameter = static_cast<int>(packet[offset]);
            if (parameter != previous) {
                lanes_[laneCount_++] = {parameter, i, i};
                previous = parameter;
            }
            lanes_[laneCount_ - 1].end = i + 1;
            points_[i] = {static_cast<int>(packet[offset + 1]), packet[offset + 2]};
        }
    }

    bool active() const noexcept { return laneCount_ != 0; }
    unsigned version() const noexcept { return version_; }

    int frames(int rate) const noexcept {
        return std::max(1, static_cast<int>((static_cast<int64_t>(durationMs_) * rate + 500) / 1000));
    }

    static int tick(int frame, int period) noexcept {
        return static_cast<int>(static_cast<int64_t>(frame) * ClipTicks / period);
    }

    void apply(Patch& patch, int tick) const noexcept {
        for (int i = 0; i < laneCount_; ++i) {
            const auto& lane = lanes_[i];
            const auto* first = points_.data() + lane.first;
            const auto* end = points_.data() + lane.end;
            const auto* after = std::upper_bound(first, end, tick, [](int at, const Point& p) { return at < p.tick; });
            const auto& before = after == first ? *first : *(after - 1);
            float value = before.value;
            if (after != first && after != end && !discrete(lane.parameter)) {
                const float blend = static_cast<float>(tick - before.tick) / (after->tick - before.tick);
                float change = after->value - before.value;
                if (lane.parameter == PanRotation) change = std::remainder(change, 360.f);
                value += blend * change;
                if (lane.parameter == PanRotation) value -= 360.f * std::floor(value / 360.f);
            }
            patch[lane.parameter] = value;
        }
    }

private:
    static bool discrete(int param) noexcept {
        return (param >= NodeOffset && param < GlobalOffset && (param - NodeOffset) % NodeStride == 0)
            || (param >= Shape && param <= Filter && param != PanRotation);
    }

    struct Point { int tick; float value; };
    struct Lane { int parameter, first, end; };
    std::array<Point, ClipPoints> points_{};
    std::array<Lane, Parameters> lanes_{};
    int durationMs_ = 4000, laneCount_ = 0;
    unsigned version_ = 0;
};

using ClipBank = std::array<ControlClip, SceneSlots>;

} // namespace fizr
