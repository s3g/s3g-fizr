#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace fizr {

enum ExtendedField { Reflex, Recover, Fatigue, Recovery, Debris, PacketLength, Word, Repeat,
    DivThreshold, Divide, Holdoff, PulseWidth, CaptureRange, Pull, TunerHold, Drift,
    Imprint, ImprintDecay, Spread, Erase };
enum NetworkKind { Divider = 9, Tuner, Remanence };

// Fixed-memory node processors. Configuration changes preserve counters, lock and imprint.
class NetworkVoice {
    struct Band {
        float g=0, normalization=1, z1=0, z2=0;
        void tune(float hz, float rate, float damping) {
            g=std::tan(3.14159265f*std::min(.39f,hz/rate));
            normalization=1.f/(1.f+g*(g+damping));
        }
        float filter(float input) {
            float bp=normalization*(z1+g*(input-z2));
            float lp=z2+g*bp;
            z1=2.f*bp-z1; z2=2.f*lp-z2;
            if(std::abs(z1)+std::abs(z2)<1.e-18f) z1=z2=0;
            return bp;
        }
    };
    struct Bin { Band filter; float power=0, phase=0, step=0; };
    Band receiver_;
    std::array<Bin,8> bins_{};
    float rate_=48000, base_=200, hz_=200, target_=200, phase_=0, wander_=0;
    float threshold_=0, oscillatorStep_=0, amplitude_=0, attack_=0, envelope_=0;
    float lowHz_=0, highHz_=0, pull_=0, drift_=0, searchSpeed_=0;
    float learn_=0, forget_=0, erase_=0, excitation_=0, excDecay_=0;
    int divide_=3, count_=0, inhibit_=0, holdoff_=0, width_=1, pulse_=0;
    int period_=0, lock_=0, hold_=0, kind_=0;
    bool high_=false, primed_=false, frozen_=false;

    static float wave(float& phase,float increment) {
        phase+=increment;
        if(phase>=1.f) phase-=1.f;
        const float x=1.f-4.f*std::abs(phase-.5f);
        return x*(1.5f-.5f*x*x);
    }
    void countPeak() {
        if(++count_>=divide_) { count_=0; pulse_=width_; }
    }
public:
    void reset() { *this=NetworkVoice{}; }
    void configure(int kind,float tune,const float* field,int rate) {
        const bool change=kind!=kind_;
        if(change) reset();
        kind_=kind; rate_=float(rate); base_=220.f*std::exp2(2.7f*tune);
        attack_=-std::expm1(-1.f/(.0008f*rate));
        if(kind==Divider) {
            threshold_=.002f+.5f*field[DivThreshold]*field[DivThreshold];
            divide_=std::clamp(int(std::lround(field[Divide])),1,16);
            count_%=divide_;
            holdoff_=int(field[Holdoff]*.001f*rate);
            width_=std::max(1,int(field[PulseWidth]*.001f*rate));
            oscillatorStep_=base_/rate;
        } else if(kind==Tuner) {
            float ratio=std::exp2(.04f+1.75f*field[CaptureRange]);
            lowHz_=base_/ratio; highHz_=base_*ratio;
            receiver_.tune(base_,rate,.18f+1.1f*field[CaptureRange]);
            pull_=-std::expm1(-1.f/(rate*(.004f+.68f*(1.f-field[Pull])*(1.f-field[Pull]))));
            searchSpeed_=-std::expm1(-1.f/(rate*.12f));
            hold_=int(field[TunerHold]*.001f*rate); drift_=field[Drift];
            if(change) hz_=target_=base_;
        } else {
            learn_=-std::expm1(-1.f/(rate*(.008f+.40f*(1.f-field[Imprint]))));
            forget_=std::exp(-1.f/(rate*(.035f+5.f*field[ImprintDecay]*field[ImprintDecay])));
            erase_=std::exp(-field[Erase]*field[Erase]/(.005f*rate));
            excDecay_=std::exp(-1.f/(rate*.35f));
            for(size_t i=0;i<bins_.size();i++) {
                float hz=base_*.48f*std::exp2(float(i)*(.27f+.47f*field[Spread]));
                hz=std::min(.38f*rate,hz);
                bins_[i].filter.tune(hz,rate,.19f);
                bins_[i].step=hz/rate;
            }
        }
    }
    void excite(bool fracture,float accent) {
        if(kind_==Divider) {
            if(fracture) { count_=divide_-1; inhibit_=0; }
            else countPeak();
        } else if(kind_==Tuner) {
            if(fracture) { primed_=false; lock_=period_=0; target_=base_; receiver_.z1=receiver_.z2=0; high_=false; }
            else excitation_=std::max(excitation_,accent);
        } else if(fracture) {
            frozen_=false;
        } else {
            float energy=0; for(const auto& band:bins_) energy+=band.power;
            if(energy>1.e-5f) frozen_=true;
            excitation_=std::max(excitation_,accent);
        }
    }
    float process(float input) {
        if(kind_==Divider) {
            if(inhibit_>0) --inhibit_;
            if(input>threshold_ && !high_) {
                high_=true;
                if(inhibit_==0) {countPeak(); inhibit_=holdoff_;}
            } else if(input<threshold_*.40f) high_=false;
            const float target=pulse_>0 ? .8f : 0.f;
            if(pulse_>0) --pulse_;
            amplitude_+=attack_*(target-amplitude_);
            if(amplitude_<1.e-10f && !pulse_) amplitude_=0;
            return amplitude_*wave(phase_,oscillatorStep_);
        }
        if(kind_==Tuner) {
            float bp=receiver_.filter(input);
            if(period_<int(rate_)) ++period_;
            if(lock_>0) --lock_;
            if(!high_ && bp>.008f) {
                high_=true;
                float candidate=rate_/std::max(1,period_);
                if(primed_ && candidate>=lowHz_ && candidate<=highHz_) { target_=candidate; lock_=hold_+int(rate_/candidate*2); }
                primed_=true; period_=0;
            } else if(bp<-.008f) high_=false;
            float drift=wave(wander_,.61f/rate_)*drift_*.14f;
            hz_+=(lock_?pull_:searchSpeed_)*((lock_?target_:base_*(1.f+drift))-hz_);
            excitation_*=1.f-searchSpeed_;
            if(excitation_<1.e-10f) excitation_=0;
            envelope_+=searchSpeed_*((lock_?.34f:.11f)-envelope_);
            return (envelope_+.15f*excitation_)*wave(phase_,hz_/rate_);
        }
        float sum=0;
        for(auto& band:bins_) {
            float probe=std::min(1.f,.19f*std::abs(band.filter.filter(input)));
            if(!frozen_) {
                if(probe>band.power) band.power+=learn_*(probe-band.power);
                else band.power=probe+forget_*(band.power-probe);
            }
            band.power*=erase_;
            if(band.power<1.e-10f) band.power=0;
            sum+=band.power*wave(band.phase,band.step);
        }
        excitation_*=excDecay_;
        if(excitation_<1.e-10f) excitation_=0;
        return sum*(.88f+excitation_);
    }

};
}
