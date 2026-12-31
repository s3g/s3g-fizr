#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace desktop {
// Thor's 1920 x 1080 and 1240 x 1080 displays share the same height.
// Keep the fractional width until the host asks for whole window pixels.
namespace thorLayout {
inline constexpr int aspectWidth = 79, aspectHeight = 27;
inline constexpr double widthPerHeight = double(aspectWidth) / aspectHeight;
inline constexpr int height = 450;
inline constexpr double upperWidth = height * 16. / 9.;
inline constexpr double width = height * widthPerHeight;
inline constexpr int defaultWidth = int(width + .5);

inline double zoom(uint32_t w, uint32_t h) {
    return std::min(w / width, double(h) / height);
}
inline bool fit(uint32_t *w, uint32_t *h) {
    if (!w || !h)
        return false;
    // A second adjustment of the same size should not lose another pixel.
    const auto rows = std::clamp(std::min(double(*h), std::floor((*w + .5) / widthPerHeight)),
                                 height * .7, height * 3.);
    *h = uint32_t(std::round(rows));
    *w = uint32_t(std::round(rows * widthPerHeight));
    return true;
}
} // namespace thorLayout
inline constexpr int W = thorLayout::defaultWidth, H = thorLayout::height;
} // namespace desktop
