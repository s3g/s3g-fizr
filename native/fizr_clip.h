#pragma once

#include "fizr_engine.h"

#include <map>
#include <memory>
#include <vector>

namespace fizr {

inline constexpr int ClipTicks = 4096, ClipPoints = 2048, ClipPacketSize = 2 + ClipPoints * 3;
using ClipPacket = std::array<float, ClipPacketSize>;

class ControlClip {
public:
    void load(const ClipPacket& packet, unsigned version) {
        durationMs_ = static_cast<int>(packet[0]);
        version_ = version;
        lanes_.clear();
        int previous = -1;
        const int count = static_cast<int>(packet[1]);
        points_.resize(count);
        for (int i = 0; i < count; ++i) {
            const int offset = 2 + i * 3;
            const int parameter = static_cast<int>(packet[offset]);
            if (parameter != previous) {
                lanes_.push_back({parameter, i, i});
                previous = parameter;
            }
            lanes_.back().end = i + 1;
            points_[i] = {static_cast<int>(packet[offset + 1]), packet[offset + 2]};
        }
    }

    bool active() const noexcept { return !lanes_.empty(); }
    unsigned version() const noexcept { return version_; }

    int frames(int rate) const noexcept {
        return std::max(1, static_cast<int>((static_cast<int64_t>(durationMs_) * rate + 500) / 1000));
    }

    static int tick(int frame, int period) noexcept {
        return static_cast<int>(static_cast<int64_t>(frame) * ClipTicks / period);
    }

    void apply(Patch& patch, int tick) const noexcept {
        for (const auto& lane : lanes_) {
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
        if (param >= InsertOffset) {
            const int field = (param - InsertOffset) % NodeInsert::Stride;
            return field == NodeInsert::Kind || field == NodeInsert::Bypass;
        }
        return param == VerbType || (param >= NodeOffset && param < GlobalOffset && (param - NodeOffset) % NodeStride == 0)
            || (param >= Shape && param <= Filter && param != PanRotation);
    }

    struct Point { int tick; float value; };
    struct Lane { int parameter, first, end; };
    std::vector<Point> points_;
    std::vector<Lane> lanes_;
    int durationMs_ = 4000;
    unsigned version_ = 0;
};

using ClipBank = std::map<int, std::shared_ptr<const ControlClip>>;

// One UI producer and one audio consumer. Only the UI copies maps and releases clips.
// The audio callback holds one immutable bank until it takes the next publication.
class ClipLibrary {
public:
    void clear() { library_.clear(); }

    void edit(int slot, const ClipPacket& data) {
        if (data[1] == 0 && data[0] == 4000) {
            library_.erase(slot);
            return;
        }
        auto clip = std::make_shared<ControlClip>();
        clip->load(data, ++version_);
        library_[slot] = std::move(clip);
    }

    void publish() {
        banks_[write_] = library_;
        write_ = middle_.exchange(write_ | Ready, std::memory_order_acq_rel) & Index;
    }

    const ClipBank& read() noexcept {
        if (middle_.load(std::memory_order_acquire) & Ready)
            read_ = middle_.exchange(read_, std::memory_order_acq_rel) & Index;
        return banks_[read_];
    }

private:
    static constexpr int Ready = 4, Index = 3;
    ClipBank library_;
    std::array<ClipBank, 3> banks_;
    unsigned version_ = 0;
    int write_ = 0, read_ = 1;
    std::atomic<int> middle_{2};
};

} // namespace fizr
