#pragma once
#include <clap/clap.h>
#include <algorithm>
#include <cmath>

// Local to one instance. Use host musical time, including negative preroll,
// loop jumps and tempo ramps. In tempo-only hosts count from Play in 4/4.
namespace desktop {
struct DawClock {
    double sampleRate = 48000, bpm = 0, slope = 0;
    double beatLeft = 0, barLeft = 0, bar = 4;
    bool playing = false;
    bool ready() const { return playing && bpm > 0; }
    double distance(double p, double width) const {
        double phase = p - std::floor(p / width) * width;
        // If a boundary falls between blocks and is closer to the first
        // sample of this one, the previous block has not emitted it yet.
        const double halfFrame = bpm / (120. * sampleRate);
        return phase < halfFrame ? -phase : width - phase;
    }
    bool observe(const clap_event_transport_t &t) {
        const bool was = playing;
        playing = (t.flags & CLAP_TRANSPORT_IS_PLAYING) != 0;
        slope = 0;
        if ((t.flags & CLAP_TRANSPORT_HAS_TEMPO) && std::isfinite(t.tempo) && t.tempo > 0) {
            bpm = std::clamp(t.tempo, 1., 999.);
            if (std::isfinite(t.tempo_inc)) slope = t.tempo_inc;
        }
        if ((t.flags & CLAP_TRANSPORT_HAS_TIME_SIGNATURE) && t.tsig_num && t.tsig_denom)
            bar = std::clamp(4. * t.tsig_num / t.tsig_denom, .015625, 1024.);
        if (t.flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) {
            const double pos = double(t.song_pos_beats) / CLAP_BEATTIME_FACTOR;
            beatLeft = distance(pos, 1);
            barLeft = distance(pos - double(t.bar_start) / CLAP_BEATTIME_FACTOR, bar);
        } else if (!was) {
            beatLeft = barLeft = 0;
        }
        return !was && playing;
    }
    // Consume one frame. Bit 0 is a quarter-note boundary, bit 1 a bar.
    int tick() {
        if (!ready()) return 0;
        const double step = bpm / (60. * sampleRate);
        int flags = 0;
        if (beatLeft <= step * .5) { beatLeft += 1; flags |= 1; }
        if (barLeft <= step * .5) { barLeft += bar; flags |= 2; }
        beatLeft -= step;
        barLeft -= step;
        if (slope) bpm = std::clamp(bpm + slope, 1., 999.);
        return flags;
    }
};
} // namespace desktop
