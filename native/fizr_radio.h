#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fizr {

// Audio-frequency models of interference and natural emissions. The owning node supplies
// its seeded noise stream and the signal arriving through its matrix wires.
class RadioVoice {
public:
    enum Kind { Pickup = 4, Vlf, Bleed, Dawn, Hiss };

    void reset(int rate, int node) noexcept {
        tick_ = 1.f / rate;
        smooth_ = -std::expm1(-tick_ / .009f);
        clickDecay_ = std::exp(-tick_ / .0022f);
        pingDecay_ = std::exp(-tick_/.031f);
        strikeDecay_ = std::exp(-tick_ / .085f);
        for (int i = 0; i < 3; ++i) phase_[i] = std::fmod((node + 1) * (i + 1) * .1173f, 1.f);
        eventWait_ = .012f * (node + 1);
        sweep_ = click_ = burst_ = packet_ = bit_ = transient_ = 0.f;
        clearNature();
        wasHigh_ = false;
        lastClock_ = phase_[1];
        a_ = aTarget_; b_ = bTarget_; hz_ = hzTarget_;
    }

    void configure(int kind, float tune, const float* controls, const float* nature) noexcept {
        const bool changed = kind_ != kind;
        if (changed) {
            kind_ = kind;
            clearNature();
            sweep_ = click_ = burst_ = packet_ = bit_ = 0.f;
            wasHigh_ = false;
        }
        // The first three pairs retain their published clip/scene addresses.
        const bool original = kind <= Bleed;
        const float* knobs = original ? controls + 2 * (kind-Pickup) : nature + (kind == Dawn ? 3 : 7);
        aTarget_ = knobs[0];
        bTarget_ = knobs[1];
        cTarget_ = original ? nature[kind-Pickup] : knobs[2];
        dTarget_ = original ? 0.f : knobs[3];
        const float octave = std::clamp(tune, -1.f, 1.f);
        hzTarget_ = (kind == Pickup ? 960.f : kind == Vlf ? 1900.f : kind == Dawn ? 880.f : kind == Hiss ? 1450.f : 470.f) * std::exp2(octave * 2.f);
        sweepFall_ = std::exp(-tick_ / (.047f + 1.18f * bTarget_ * bTarget_));
        if (changed) {
            c_ = cTarget_; d_ = dTarget_;
            a_ = aTarget_; b_ = bTarget_; hz_ = hzTarget_;
        }
    }

    void packetSettings(float length,int word,float repeat) noexcept {
        packetDecay_=length==85.f ? strikeDecay_ : std::exp(-tick_/(.001f*std::max(1.f,length)));
        if(word!=word_) { word_=std::clamp(word,0,7); pattern_=words_[word_]; bitIndex_=0; }
        repeat_=repeat;
    }

    void excite(bool fracture, float accent) noexcept {
        const float level = std::clamp(accent, 0.f, 1.f);
        burst_ = std::max(burst_, level * (fracture ? 1.f : .38f));
        if (kind_ == Vlf) {
            click_ = std::max(click_, level);
            sweep_ = std::max(sweep_, level * (fracture ? 1.f : .67f));
        }
        if (kind_ == Dawn) launchChirp(fracture ? 1.f : .68f, accent-.5f);
        if (kind_ == Pickup) { packet_ = std::max(packet_, level); bitIndex_=0; }
    }

    float process(float input, float noise) noexcept {
        hz_ += smooth_ * (hzTarget_ - hz_);
        a_ += smooth_ * (aTarget_ - a_);
        b_ += smooth_ * (bTarget_ - b_);
        c_ += smooth_ * (cTarget_ - c_);
        d_ += smooth_ * (dTarget_ - d_);
        const float wire = std::clamp(input, -1.f, 1.f);
        const float magnitude = std::abs(wire);
        transient_ += (magnitude - transient_) * smooth_;
        const bool edge = !wasHigh_ && magnitude > .045f + 1.8f * transient_;
        if (edge) wasHigh_ = true;
        if (magnitude < .02f + transient_) wasHigh_ = false;
        decay(burst_, strikeDecay_);
        // Irregular arrivals in seconds keep density stable across sample rates.
        eventWait_ -= tick_;
        const bool arrival = eventWait_ <= 0.f;
        if (arrival) {
            const float density = kind_ == Pickup ? b_ : a_;
            eventWait_ = (.08f + .92f * (.5f + .5f * noise)) / (.25f + 9.f * density * density);
        }

        if (kind_ == Pickup) {
            if (arrival || edge) {
                packet_ = .45f + .55f * std::abs(noise);
                bitIndex_=0;
                if((word_ || repeat_>0) && .5f*(noise+1.f)>=repeat_) {
                    unsigned pick=static_cast<unsigned>((noise+1.f)*32767.f);
                    pattern_=word_ ? words_[word_] ^ (1u<<(pick%8)) : ((pick>>3)&255u);
                }
            }
            decay(packet_, packetDecay_);
            const float mains = advance(0, 55.f + 4.f * a_);
            const float clock = advance(1, hz_ * (1.f + .14f * wire));
            if (clock < lastClock_) {
                bit_=word_==0 && repeat_==0 ? (noise<0?-1.f:1.f) : ((pattern_>>bitIndex_)&1u ? 1.f : -1.f);
                bitIndex_=(bitIndex_+1)%8;
            }
            lastClock_ = clock;
            const float buzz = wave(mains) + .42f * wave(wrap(3.f * mains)) + .19f * wave(wrap(5.f * mains));
            if (arrival || edge) arc_ = .65f + .35f * std::abs(noise);
            decay(arc_,clickDecay_);
            const float discharge = c_ * (.36f * arc_ * noise + .10f * packet_ * bit_ * noise);
            return discharge + .22f * a_ * buzz + (.04f + .32f * b_) * packet_ * bit_
                    + .11f * burst_ * noise + .36f * wire;
        }
        if (kind_ == Vlf) {
            if ((arrival && a_ > .001f) || edge) {
                click_ = std::max(click_, edge ? std::min(1.f, .4f + magnitude) : a_ * (.3f + .7f * std::abs(noise)));
                if (edge || noise > -.25f) sweep_ = std::max(sweep_, .30f + .62f * click_);
            }
            decay(click_, clickDecay_);
            decay(sweep_, sweepFall_);
            const float whistle = wave(advance(0, hz_ * (.095f + 1.65f * sweep_ * sweep_) + 45.f * wire));
            if (click_ > ping_) ping_ = click_;
            decay(ping_,pingDecay_);
            const float ping = wave(advance(1, hz_ * (.86f + .55f * ping_*ping_)));
            return c_ * .44f * ping_ * ping + .47f * click_ * noise + .31f * sweep_ * whistle
                    + .008f * noise + .25f * wire;
        }
        if (kind_ == Dawn) {
            if (dawnWait_>0) dawnWait_-=tick_;
            if ((arrival && a_ > .001f) || (edge && dawnWait_<=0)) launchChirp(.55f + .35f * std::abs(noise), noise);
            float flock = 0;
            for (auto& bird : chirps_) {
                if (bird.age >= 1.f) continue;
                const float t = bird.age;
                bird.age += tick_ * (12.f - 10.f * b_);
                const float pitch = hz_ * bird.reg * (.52f + (.28f + 1.9f*b_) * t*t) * (1.f+.19f*wire);
                bird.phase = wrap(bird.phase + pitch*tick_);
                flock += wave(bird.phase) * (4.f*t*(1.f-t)) * bird.gain;
            }
            if (echoTime_ > 0 && (echoTime_ -= tick_) <= 0) {
                soundChirp(echoGain_, -echoColor_);
                if (--echoes_ > 0) echoTime_ = .073f+.14f*(1.f-c_);
            }
            return .22f * flock + .08f * burst_ * noise + .26f * wire;
        }
        if (kind_ == Hiss) {
            const float drift = wave(advance(0, .06f+.46f*d_));
            const float swell = wave(advance(1, .11f+.55f*b_));
            const float center = hz_*(1.f+.64f*d_*drift+.2f*wire);
            // Difference of two low-pass outputs gives a bounded moving noise band.
            const float lo = center*(.80f-.70f*a_);
            const float hi = center*(1.22f+2.8f*a_);
            const float drive = noise + .9f*wire;
            const float lowK = lo * tick_ * 6.2831853f, highK = hi * tick_ * 6.2831853f;
            bottom_ += (lowK/(1.f+lowK))*(drive-bottom_);
            top_ += (highK/(1.f+highK))*(drive-top_);
            const float grit = noise * std::max(0.f,(std::abs(noise)-.84f)*5.f);
            return (.60f*(top_-bottom_) + .29f*c_*grit) *
                    (1.f - .76f*b_*(.5f+.5f*swell)) + .34f*burst_*noise + .18f*wire;
        }
        const float fade = wave(advance(2, .09f + .68f * b_));
        const float mix = .5f + .48f * b_ * fade;
        const float spacing = 1.1f + 160.f * a_ * a_;
        const float carrier = wave(advance(0, hz_));
        const float adjacent = wave(advance(1, hz_ + spacing + wire * spacing * .3f));
        // A product detector makes the difference tone audible alongside carrier leakage.
        const float reception = .21f * (carrier * mix + adjacent * (1.f - mix))
                + .17f * (4.f * mix * (1.f-mix)) * carrier * adjacent;
        const float detector = carrier + adjacent + 1.5f * wire;
        const float overload = .24f*detector/(1.f+std::abs(detector)) - reception;
        return (reception + c_*overload) * (1.f - .8f * burst_) + .13f * burst_ * noise
                + wire * (.30f + .31f * adjacent);
    }

private:
    static constexpr unsigned words_[8]={0x69,0x55,0x33,0x0f,0x01,0x7f,0x19,0xb2};
    int word_=0, bitIndex_=0;
    unsigned pattern_=0x69;
    float packetDecay_=.999f, repeat_=0;
    struct Chirp { float age=1, phase=0, reg=1, gain=0; };
    Chirp chirps_[4]{};
    int birdIndex_=0, echoes_=0;
    float c_=0, d_=0, cTarget_=0, dTarget_=0;
    float ping_=0, pingDecay_=.999f, arc_=0, bottom_=0, top_=0;
    float echoTime_=0, echoGain_=0, echoColor_=0, dawnWait_=0;
    void clearNature() noexcept {
        for (auto& bird : chirps_) bird = {};
        pattern_=words_[word_]; bitIndex_=0;
        birdIndex_=echoes_=0; ping_=arc_=bottom_=top_=echoTime_=dawnWait_=0;
        c_=cTarget_; d_=dTarget_;
    }
    void soundChirp(float gain, float color) noexcept {
        // Let existing chirps finish their windows when all four voices are occupied.
        int choice=birdIndex_;
        for(int i=0;i<4;++i) if(chirps_[i].age>chirps_[choice].age) choice=i;
        auto& bird=chirps_[choice];
        if (bird.age<1.f) return;
        bird={0.f, bird.phase, 1.f + .55f*d_*color, gain};
        birdIndex_=(choice+1)%4;
    }
    void launchChirp(float gain,float color) noexcept {
        dawnWait_=.036f;
        soundChirp(gain,color);
        echoes_=int(3.99f*c_);
        echoGain_=gain*.63f; echoColor_=color;
        echoTime_=echoes_ ? .073f+.14f*(1.f-c_) : 0.f;
    }
    static void decay(float& envelope, float pole) noexcept {
        envelope = envelope > 1.e-12f ? envelope * pole : 0.f;
    }
    static float wrap(float phase) noexcept { return phase - std::floor(phase); }
    float advance(int i, float hz) noexcept {
        return phase_[i] = wrap(phase_[i] + tick_ * hz);
    }
    // Smooth periodic bipolar carrier with no expensive audio-rate trigonometry.
    static float wave(float phase) noexcept {
        const float triangle = 1.f - 4.f * std::abs(phase - .5f);
        return triangle * (1.5f - .5f * triangle * triangle);
    }

    float phase_[3]{}, tick_ = 1.f / 48000, smooth_ = .002f;
    float clickDecay_ = .99f, strikeDecay_ = .999f, sweepFall_ = .999f;
    float a_ = 0, b_ = 0, hz_ = 0, aTarget_ = 0, bTarget_ = 0, hzTarget_ = 0;
    float eventWait_ = 0, sweep_ = 0, click_ = 0, packet_ = 0, bit_ = 0;
    float lastClock_ = 0, transient_ = 0, burst_ = 0;
    int kind_ = -1;
    bool wasHigh_ = false;
};
}
