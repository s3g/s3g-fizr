#pragma once

#include "fizr_resonance_escape.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace fizr {

// Mono processors adapted from the s3g No Input Mixer. One instance belongs to
// one node on one scene deck. The dry signal is already DC-blocked by the voice.
class NodeInsert {
public:
    enum Type { Off, Wool, Relay, Phase, Throat, ReactivePhase };
    enum Field { Kind, Bypass, Trim, Macros };
    static constexpr int Stride = Macros + 3 * Throat;

    void reset(int rate) noexcept {
        rate_ = static_cast<float>(rate);
        escape_.prepare(rate_);
        fadeStep_ = 1.f / (.010f * rate_);
        controlSmooth_ = -std::expm1(-Interval / (.010f * rate_));
        dcPole_ = std::exp(-Tau * 18.f / rate_);
        woolRecovery_ = pole(5200.f);
        phaseSlew_=-std::expm1(-1.f/(.001f*rate_));
        maxOctaves_=std::log2(rate_*.22f/70.f);
        slowAttack_ = pole(25.f);
        slowRelease_ = pole(.7f);
        activate();
        wet_ = active_ == Off ? 0.f : 1.f;
    }

    float reactivePosition() const noexcept { return active_==ReactivePhase ? phasePosition_ : 0.f; }

    void set(const float* values, bool immediate, const float* reactive=nullptr) noexcept {
        const int kind = std::clamp(static_cast<int>(values[Kind]), int(Off), int(ReactivePhase));
        wanted_ = values[Bypass] >= .5f ? Off : kind;
        if (wanted_ == ReactivePhase) {
            constexpr std::array<float,4> defaults{.40f,.75f,.42f,.54f};
            const float* p = reactive ? reactive : defaults.data();
            next_ = {p[0], p[1], p[2], std::pow(10.f, values[Trim]/20.f)};
            attack_=-std::expm1(-1.f/(rate_*.004f*std::exp2(7.f*p[2])));
            release_=-std::expm1(-1.f/(rate_*.035f*std::exp2(7.f*p[3])));
        } else if (wanted_ != Off) {
            const float* macros = values + Macros + (kind - 1) * 3;
            next_ = {macros[0], macros[1], macros[2], std::pow(10.f, values[Trim] / 20.f)};
        }
        if (immediate) {
            activate();
            wet_ = active_ == Off ? 0.f : 1.f;
        } else if (wanted_ == active_) {
            target_ = next_;
        }
    }

    float process(float dry) noexcept {
        if (active_ != wanted_) {
            // Pass through dry at the swap so rapid reselection never drops
            // a sounding filter or gate at an arbitrary point in its waveform.
            wet_ = std::max(0.f, wet_ - fadeStep_);
            if (wet_ == 0.f) activate();
        } else if (active_ != Off) {
            wet_ = std::min(1.f, wet_ + fadeStep_);
        }
        if (active_ == Off) return dry;

        if (countdown_-- == 0) {
            update();
            countdown_ = Interval - 1;
        }
        float result = dry;
        switch (active_) {
            case Wool: {
                const float first = std::tanh(dry * drive_);
                memory_ += woolRecovery_ * (first - memory_);
                const float second = std::tanh(memory_ * secondDrive_);
                low_ += a_ * (second - low_);
                const float colored = std::tanh(1.05f * ((1.f - current_[1]) * 1.7f * low_
                                                   + current_[1] * 1.45f * (second - low_)));
                result += current_[2] * (colored - dry);
                break;
            }
            case Relay: {
                const float magnitude = std::abs(dry);
                low_ += (magnitude > low_ ? slowAttack_ : slowRelease_) * (magnitude - low_);
                envelope_ += (magnitude > envelope_ ? a_ : b_) * (magnitude - envelope_);
                const float threshold = std::max(1.e-5f, low_) * (.06f + 1.2f * current_[0]);
                if (envelope_ > threshold) gate_ = true;
                else if (envelope_ < .48f * threshold) gate_ = false;
                const float chatter = current_[2] * (.17f + .17f * std::sin(Tau * phase_));
                phase_ += increment_;
                if (phase_ >= 1.f) phase_ -= 1.f;
                const float gain = gate_ ? 1.f - chatter : 0.f;
                memory_ += c_ * (gain - memory_);
                result *= memory_;
                break;
            }
            case Phase: {
                coefficient_ += .16f * (a_ - coefficient_);
                const float phased = phaseCascade(dry);
                result += .5f * current_[0] * (phased - dry);
                break;
            }
            case ReactivePhase: {
                const float magnitude=std::abs(dry);
                envelope_+=(magnitude>envelope_ ? attack_ : release_)*(magnitude-envelope_);
                coefficient_+=phaseSlew_*(a_-coefficient_);
                result=phaseCascade(dry);
                if(current_[1]>.0001f) {
                    escape_.listen(dry);
                    result=escape_.process(result,current_[1],escapePole_);
                    listening_=true;
                } else if(listening_) {
                    escape_.clear();listening_=false;
                }
                break;
            }
            case Throat: {
                const float first = formant(dry, a_, poles_[0], poles_[1]);
                const float second = formant(dry, b_, poles_[2], poles_[3]);
                const float voiced = .75f * std::tanh((1.35f * first + second) * (1.2f + 3.8f * current_[0]));
                result += current_[0] * (voiced - dry);
                break;
            }
            default: break;
        }
        // Remove DC introduced by the processor before it can circulate.
        // Blocking only the difference leaves a zero mix and unity trim transparent.
        const float delta = result - dry;
        dc_ = clean(delta - lastDelta_ + dcPole_ * dc_);
        lastDelta_ = delta;
        trim_ += trimStep_;
        result = (dry + dc_) * trim_;
        if (!std::isfinite(result)) { activate(); wet_ = 0; return dry; }
        // A soft knee on added peaks protects outgoing wires without changing a dry peak.
        const float knee = std::max(.85f, std::abs(dry));
        if (std::abs(result) > knee) {
            const float excess = std::abs(result) - knee, room = 1.f - knee;
            result = std::copysign(knee + room * (excess / (room + excess)), result);
        }
        return dry + wet_ * (result - dry);
    }

private:
    static constexpr float Tau = 6.28318530718f;
    static constexpr int Interval = 16;
    static float clean(float v) noexcept { return std::abs(v) < 1.e-18f ? 0.f : v; }
    float pole(float hz) const noexcept { return -std::expm1(-Tau * std::min(hz, rate_ * .45f) / rate_); }

    float phaseCascade(float x) noexcept {
        for(float& z:poles_) {
            const float y=z-coefficient_*x;
            z=clean(x+coefficient_*y);
            x=y;
        }
        return x;
    }

    float formant(float x, float coef, float& low, float& band) noexcept {
        low = clean(std::clamp(low + coef * band, -8.f, 8.f));
        band = clean(std::clamp(band + coef * (x - low - c_ * band), -8.f, 8.f));
        return band;
    }

    void activate() noexcept {
        active_ = wanted_;
        current_ = target_ = next_;
        trim_ = current_[3];
        trimStep_ = 0;
        low_ = memory_ = envelope_ = lastDelta_ = dc_ = phase_ = 0;
        escape_.clear();listening_=false;
        poles_.fill(0);
        gate_ = false;
        countdown_ = 0;
        coefficient_ = 0;phasePosition_=0;
    }

    void update() noexcept {
        for (int i = 0; i < 4; ++i) current_[i] += controlSmooth_ * (target_[i] - current_[i]);
        trimStep_ = (current_[3] - trim_) / Interval;
        const float first = current_[0], second = current_[1], third = current_[2];
        switch (active_) {
            case Wool:
                drive_ = 1.f + first * first * 44.f;
                secondDrive_ = 2.2f + first * 6.f;
                a_ = pole(360.f + 1840.f * second);
                break;
            case Relay:
                a_ = pole(180.f + 4020.f * second);
                b_ = pole(3.f + 117.f * second);
                c_ = pole(90.f + 4710.f * second);
                increment_ = (80.f + 1700.f * third) / rate_;
                break;
            case Phase: {
                phase_ += Interval * .03f * std::pow(266.6667f, second) / rate_;
                phase_ -= std::floor(phase_);
                const float hz = 520.f * std::exp2(2.f * third + 1.75f * std::sin(Tau * phase_));
                const float tangent = std::tan(.5f * Tau * std::clamp(hz, 55.f, rate_ * .18f) / rate_);
                a_ = (1.f - tangent) / (1.f + tangent);
                break;
            }
            case ReactivePhase: {
                // The follower moves a pure all-pass path inside the feedback loop.
                // Map the quiet end generously so small strikes can dislodge a mode.
                const float response=envelope_/(.045f+envelope_);
                const float octaves=std::min(maxOctaves_,4.25f*first+2.75f*second*response);
                const float hz=70.f*std::exp2(octaves);
                phasePosition_=octaves/7.f;
                escapePole_=pole(std::clamp(5.f*hz,1600.f,9500.f));
                const float t=std::tan(.5f*Tau*hz/rate_);
                a_=(1.f-t)/(1.f+t);
                break;
            }
            case Throat: {
                const float shift = std::exp2(.72f * third);
                a_ = 2.f * std::sin(.5f * Tau * std::min((230.f + second * 690.f) * shift, rate_ * .18f) / rate_);
                b_ = 2.f * std::sin(.5f * Tau * std::min((2450.f - second * 1400.f) * shift, rate_ * .24f) / rate_);
                c_ = .10f + (1.f - first) * .18f;
                break;
            }
            default: break;
        }
        low_ = clean(low_);
        memory_ = clean(memory_);
        envelope_ = clean(envelope_);
    }

    int active_ = Off, wanted_ = Off, countdown_ = 0;
    std::array<float, 4> current_{}, target_{}, next_{}, poles_{};
    float rate_ = 48000.f, fadeStep_ = 0, controlSmooth_ = 0, dcPole_ = 0, wet_ = 0;
    float woolRecovery_ = 0, slowAttack_ = 0, slowRelease_ = 0;
    float a_ = 0, b_ = 0, c_ = 0, drive_ = 0, secondDrive_ = 0, increment_ = 0;
    float low_ = 0, memory_ = 0, envelope_ = 0, phase_ = 0, coefficient_ = 0;
    float trim_ = 1, trimStep_ = 0, lastDelta_ = 0, dc_ = 0;
    float escapePole_=1,maxOctaves_=7,attack_=0,release_=0,phaseSlew_=0,phasePosition_=0;
    ResonanceEscape escape_;
    bool listening_=false,gate_ = false;
};

} // namespace fizr
