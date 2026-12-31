#pragma once
#include "spectrum.h"
#include <cstdint>

namespace desktop {
// Thor's stereo scope plots sample density over the three most recent analysis windows.
class StereoScope {
  public:
    static constexpr int Size = 193;
    using Image = std::array<uint8_t, Size * Size>;
    void clear() {
        for (auto &w : windows) {
            w.count = 0;
            w.peak = 0;
        }
        range = 1.f / 16;
        last = -1;
    }
    void add(const float *samples, int frames, int rate, double now) {
        if (now - last > 180)
            clear();
        current = (current + 1) % windows.size();
        auto &w = windows[current];
        w.count = 0;
        w.peak = 0;
        for (int i = 0; i < frames && i < Spectrum::MaxFrames; ++i) {
            float l = samples[2 * i], r = samples[2 * i + 1];
            if (!std::isfinite(l) || !std::isfinite(r))
                continue;
            float peak = std::max(std::abs(l), std::abs(r));
            if (peak < .0001f)
                continue;
            w.points[w.count++] = {(r - l) * .5f, -(l + r) * .5f};
            w.peak = std::max(w.peak, peak);
        }
        range = std::max(1.f / 16, range * std::exp(-frames / float(rate)));
        for (const auto &window : windows)
            range = std::max(range, window.peak);
        last = now;
    }
    bool recent(double now) const { return last >= 0 && now - last <= 180; }
    void rasterize(Image &image) const {
        image.fill(0);
        constexpr int center = Size / 2;
        float scale = (center - 1) / range;
        for (int age = 0; age < int(windows.size()); ++age) {
            const auto &w = windows[(current + windows.size() - age) % windows.size()];
            for (int i = 0; i < w.count; ++i) {
                const auto &point = w.points[i];
                int x = center + int(std::lround(point.x * scale));
                int y = center + int(std::lround(point.y * scale));
                auto &pixel = image[y * Size + x];
                pixel = uint8_t(std::min(255, int(pixel) + (84 >> age)));
            }
        }
    }

  private:
    struct Point {
        float x, y;
    };
    struct Window {
        std::array<Point, Spectrum::MaxFrames> points{};
        int count = 0;
        float peak = 0;
    };
    std::array<Window, 3> windows{};
    size_t current = 0;
    float range = 1.f / 16;
    double last = -1;
};
} // namespace desktop
