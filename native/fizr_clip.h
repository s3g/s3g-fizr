#pragma once

#include "fizr_engine.h"

#include <map>
#include <memory>
#include <vector>

namespace fizr {

inline constexpr int ClipTicks = 4096, ClipPoints = 2048, ClipPacketSize = 2 + ClipPoints * 3;
using ClipPacket = std::array<float, ClipPacketSize>;

static_assert(Parameters<StrikeEvent);
class ControlClip {
public:
    void load(const ClipPacket& packet, unsigned version, int variant=0) {
        durationMs_ = static_cast<int>(packet[0]);
        version_ = version;
        variant_ = variant;
        lanes_.clear();
        int previous = -1;
        const int count = static_cast<int>(packet[1]);
        events_.clear(); points_.clear();
        points_.reserve(count);
        for (int i = 0; i < count; ++i) {
            const int offset = 2 + i * 3;
            const int parameter = static_cast<int>(packet[offset]);
            if (clipEvent(parameter)) {
                events_.push_back({static_cast<int>(packet[offset+1]),parameter,static_cast<unsigned>(packet[offset+2])});
                continue;
            }
            const int point=static_cast<int>(points_.size());
            if (parameter != previous) {
                lanes_.push_back({parameter, point, point});
                previous = parameter;
            }
            lanes_.back().end = point + 1;
            points_.push_back({static_cast<int>(packet[offset + 1]), packet[offset + 2]});
        }
        std::sort(events_.begin(),events_.end(),[](const Event& a,const Event& b){return a.tick<b.tick;});
    }

    // Dispatch once at its sample boundary. Chunking, wrap and pause use the deck's own cursor.
    int playEvents(Engine& engine,int frame,int period,int count, unsigned heldOrigins=0) const noexcept {
        const auto at=[period](int tick){return int(int64_t(tick)*period/ClipTicks);};
        auto e=std::lower_bound(events_.begin(),events_.end(),frame,[&](const Event& x,int f){return at(x.tick)<f;});
        for (;e!=events_.end() && at(e->tick)==frame;++e) {
            engine.gesture(e->kind, relayEvent(e->kind) ? e->mask & ~heldOrigins : e->mask);
        }
        return e==events_.end()?count:std::min(count,at(e->tick)-frame);
    }

    bool active() const noexcept { return !lanes_.empty() || !events_.empty(); }
    int variant() const noexcept { return variant_; }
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
        if (param >= WeaveReturn) return param==WeaveReturn+1 || param==WeaveReturn+4;
        if (param >= GrainSlots) {
            int field=(param-GrainSlots)%GrainStride;
            return field==6 || field==7 || field==12 || field==14;
        }
        if (param >= ReactiveBus) return false;
        if (param >= BayWires) return (param-BayWires)%3!=1;
        if (param >= BayFx) return false;
        if (param >= BayOffset) return (param-BayOffset)%NodeInsert::Stride<=NodeInsert::Bypass;
        if (param >= ExtraOffset) { int field=(param-ExtraOffset)%ExtraStride; return field==Word || field==Divide; }
        if (param >= RadioOffset) return false;
        if (param >= RelayMode) return param != RelayDelay;
        if (param >= PuckRate) return param == PuckMask || param == PuckTouch;
        if(param>=BusInsert) return discrete(InsertOffset+param-BusInsert);
        if(param>=React) {
            if(param>=Detail && param<BusSend) {
                int f=(param-Detail)%DetailStride;
                return f==FissureFree || f==BodyType || f==ShiftFree || f==Armed;
            }
            return param==React || param==BusDest;
        }
        if (param >= InsertOffset) {
            const int field = (param - InsertOffset) % NodeInsert::Stride;
            return field == NodeInsert::Kind || field == NodeInsert::Bypass;
        }
        return param == VerbType || (param >= NodeOffset && param < GlobalOffset && (param - NodeOffset) % NodeStride == 0)
            || (param >= Shape && param <= Filter && param != PanRotation);
    }

    struct Event { int tick,kind; unsigned mask; };
    std::vector<Event> events_;
    struct Point { int tick; float value; };
    struct Lane { int parameter, first, end; };
    std::vector<Point> points_;
    std::vector<Lane> lanes_;
    int durationMs_ = 4000;
    int variant_ = 0;
    unsigned version_ = 0;
};

using ClipBank = std::map<int, std::shared_ptr<const ControlClip>>;

// One UI producer and one audio consumer. Only the UI copies maps and releases clips.
// The audio callback holds one immutable bank until it takes the next publication.
class ClipLibrary {
public:
    void clear() { library_.clear(); }

    void edit(int slot, const ClipPacket& data, int variant=0) {
        if (variant == 0 && data[1] == 0 && data[0] == 4000) {
            library_.erase(slot);
            return;
        }
        auto clip = std::make_shared<ControlClip>();
        clip->load(data, ++version_, variant);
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
