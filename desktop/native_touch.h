#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace desktop {
enum class Phase { Down, Move, Up, Cancel };

struct Contact {
    Phase phase;
    int slot; // Zero belongs to the mouse. Native IDs may be arbitrarily large.
    double x, y;
    int64_t ms;
    float pressure; // Negative when no physical pen pressure is available.
    bool twice = false;
};

struct TouchSink {
    virtual void contact(const Contact &) = 0;
    virtual void cancelMouse() {}
protected:
    ~TouchSink() = default;
};

// One per editor, on its UI thread. Keep the same slot until lift, even if
// fingers cross, input is cancelled, or a different contact lifts first.
class TouchInput {
public:
    static constexpr int limit = 10;
    explicit TouchInput(TouchSink &sink) : sink(sink) {}
    TouchInput(const TouchInput &) = delete;
    void attach(void *child);
    void detach();
    double zoom = 1.;
    bool active() const {
        for (const auto &p : points) if (p.id) return true;
        return false;
    }
    // Losing the editor window also interrupts the ordinary mouse in slot 0.
    // Cancelling a single direct touch must leave that independent drag alone.
    void focusLost() {
        cancel();
        sink.cancelMouse();
    }
    void cancel() {
        for (auto &p : points) if (p.id) stop(p);
        tap = false;
    }
    void input(uint64_t id, Phase phase, double x, double y, int64_t ms, float pressure = -1) {
        if (!id) return;
        Point *p = nullptr, *free = nullptr;
        for (auto &item : points) {
            if (item.id == id) p = &item;
            if (!item.id && !free) free = &item;
        }
        if (phase == Phase::Cancel) {
            if (p) stop(*p);
            return;
        }
        x /= zoom;
        y /= zoom;
        bool twice = false;
        if (phase == Phase::Down) {
            if (p) stop(*p);
            else p = free;
            if (!p) return;
            bool solo = !active();
            twice = solo && tap && ms >= tapMs && ms - tapMs <= 350 &&
                    std::hypot(x - tapX, y - tapY) <= 10;
            tap = false;
            if (!solo) for (auto &item : points) item.mayTap = false;
            *p = {id, x, y, ms, solo && !twice, {}};
        } else if (!p) {
            return; // hover, extra finger or late events after cancellation
        }
        if (std::hypot(x - p->x, y - p->y) > 8 || ms - p->start > 350) p->mayTap = false;
        p->last = {phase, int(p - points.data()) + 1, x, y, ms,
                   pressure >= 0 ? std::min(pressure, 1.f) : -1.f, twice};
        if (phase == Phase::Up) {
            tap = p->mayTap;
            tapX = x;
            tapY = y;
            tapMs = ms;
            p->id = 0;
        }
        auto event = p->last;
        sink.contact(event);
    }

private:
    struct Point {
        uint64_t id;
        double x, y;
        int64_t start;
        bool mayTap;
        Contact last;
    };
    void stop(Point &p) {
        auto event = p.last;
        p.id = 0;
        event.phase = Phase::Cancel;
        sink.contact(event);
    }
    TouchSink &sink;
    std::array<Point, limit> points{};
    bool tap = false;
    double tapX = 0, tapY = 0;
    int64_t tapMs = 0;
    void *native = nullptr;
};
} // namespace desktop
