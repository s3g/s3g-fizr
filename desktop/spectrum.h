#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace desktop {
// Two real node channels share a Hann-windowed FFT, as in Thor's FizrSpectrum.
class Spectrum {
  public:
    static constexpr int Frames = 2048, MaxFrames = 4096, Bands = 144;
    using Row = std::array<float, Bands>;
    struct Peak {
        float hz = 0, db = -84;
    };
    using Peaks = std::array<Peak, 8>;

    void analyze(const float *input, int stride, int rate, Row &left, Row &right, bool mix,
                 int frames = Frames, Peaks *first = nullptr, Peaks *second = nullptr) {
        if (frames != 1024 && frames != 2048 && frames != 4096)
            return;
        if (frames != count || rate != sampleRate)
            configure(frames, rate);
        for (int i = 0; i < count; ++i) {
            const float *p = input + i * stride;
            bins[reverse[i]] = std::complex<float>{p[0], p[1]} * window[i];
        }
        for (int width = 2; width <= count; width *= 2) {
            int half = width / 2;
            for (int k = 0; k < count; k += width)
                for (int i = 0; i < half; ++i) {
                    const auto a = bins[k + i], b = bins[k + i + half] * roots[i * count / width];
                    bins[k + i] = a + b;
                    bins[k + i + half] = a - b;
                }
        }
        for (int k = 0; k <= count / 2; ++k) {
            auto x = bins[k], y = std::conj(bins[(count - k) % count]);
            float scale = norm * ((k == 0 || k == count / 2) ? .25f : 1.f);
            power[0][k] = std::norm(x + y) * scale;
            power[1][k] = std::norm(x - y) * scale;
            if (mix)
                power[0][k] = (power[0][k] + power[1][k]) * .5f;
        }
        for (int ch = 0; ch < 2; ++ch) {
            auto &row = ch ? right : left;
            auto &p = power[ch];
            for (int b = 0; b < Bands; ++b) {
                float center = .5f * (edges[b] + edges[b + 1]);
                int k = std::min(int(center), count / 2 - 1);
                float v = p[k] + (center - k) * (p[k + 1] - p[k]);
                for (int i = int(std::ceil(edges[b])); i <= edges[b + 1] && i <= count / 2; ++i)
                    v = std::max(v, p[i]);
                row[b] = std::clamp(1.f + 10.f / 84.f * std::log10(std::max(1.e-12f, v)), 0.f, 1.f);
            }
            if (auto *peaks = ch ? second : first) {
                peaks->fill({});
                for (int k = std::max(1, int(edges[0])); k < count / 2 && k <= std::ceil(edges[Bands]); ++k) {
                    if (p[k] < 4e-9f || p[k] <= p[k - 1] || p[k] < p[k + 1])
                        continue;
                    double a = std::log(std::max(1e-20f, p[k - 1])), b = std::log(p[k]),
                           c = std::log(std::max(1e-20f, p[k + 1]));
                    double offset = .5 * (a - c) / (a - 2 * b + c);
                    Peak peak{float((k + offset) * sampleRate / count),
                              float(10 / std::log(10.) * (b - .25 * (a - c) * offset))};
                    if (peak.hz < 32 || peak.hz > std::min(16000., sampleRate * .5))
                        continue;
                    auto at = std::find_if(peaks->begin(), peaks->end(),
                                           [&](Peak old) { return peak.db > old.db; });
                    if (at != peaks->end()) {
                        std::move_backward(at, peaks->end() - 1, peaks->end());
                        *at = peak;
                    }
                }
            }
        }
    }

  private:
    void configure(int frames, int rate) {
        count = frames;
        sampleRate = rate;
        constexpr double pi = 3.141592653589793;
        double total = 0;
        for (int i = 0; i < count; ++i) {
            window[i] = float(.5 - .5 * std::cos(2 * pi * i / (count - 1)));
            total += window[i];
            reverse[i] = ((i & 1) * count / 2) + (reverse[i / 2] >> 1);
        }
        norm = float(1 / (total * total));
        for (int i = 0; i < count / 2; ++i)
            roots[i] = std::polar(1.f, float(-2 * pi * i / count));
        for (int b = 0; b <= Bands; ++b)
            edges[b] =
                float(32. * std::pow(std::min(16000., rate * .5) / 32., double(b) / Bands) * count / rate);
    }
    int count = 0, sampleRate = 0;
    float norm = 1;
    std::array<float, Bands + 1> edges{};
    std::array<int, MaxFrames> reverse{};
    std::array<float, MaxFrames> window{};
    std::array<std::complex<float>, MaxFrames> bins{};
    std::array<std::complex<float>, MaxFrames / 2> roots{};
    std::array<std::array<float, MaxFrames / 2 + 1>, 2> power{};
};
} // namespace desktop
