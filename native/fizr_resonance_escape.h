#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace fizr {

// Listen upstream of the phase network. A recurring period must stay near the
// same pitch for a full dwell before a narrow cut enters the feedback path.
class ResonanceEscape {
    static constexpr float KeepSeconds=2.f;
    struct Cut {
        float period=0, g=0, norm=1, z1=0, z2=0, mix=0;
        int hold=0;
        void tune(float samples,float rate) {
            period=samples;
            g=std::tan(3.14159265f/samples);
            norm=1.f/(1.f+g*(g+Damping));
            hold=int(KeepSeconds*rate);
            z1=z2=mix=0;
        }
        float process(float x,float depth,float slew) {
            if(period==0) return x;
            if(hold>0) --hold;
            const float target=hold>0?depth:0;
            mix+=slew*(target-mix);
            if(hold==0 && mix<.0001f) { *this=Cut{}; return x; }
            const float bp=norm*(z1+g*(x-z2));
            const float lp=z2+g*bp;
            z1=2.f*bp-z1; z2=2.f*lp-z2;
            if(std::abs(z1)+std::abs(z2)<1.e-18f) z1=z2=0;
            return x-Damping*mix*bp;
        }
        static constexpr float Damping=.28f;
    };

    std::array<Cut,2> cuts_{};
    float rate_=48000, slew_=0, peakDecay_=1;
    float low_=0, peak_=0, startLevel_=0, previous_=0, fraction_=0, anchor_=0,period_=0;
    int elapsed_=0, stable_=0, dwell_=0, maxPeriod_=0;
    bool armed_=false, primed_=false;

    void confirm(float period) {
        Cut* available=nullptr;
        for(auto& cut:cuts_) {
            if(cut.period>0 && std::abs(period-cut.period)<.045f*period) {
                cut.hold=int(KeepSeconds*rate_);
                return;
            }
            if(cut.period==0) available=&cut;
        }
        // Leave a sounding filter at its current tuning until it has faded.
        if(available) available->tune(period,rate_);
        else {
            auto& older=cuts_[0].hold<cuts_[1].hold ? cuts_[0] : cuts_[1];
            older.hold=0;
        }
    }

public:
    void prepare(float rate) {
        rate_=rate;
        dwell_=int(.65f*rate);
        maxPeriod_=int(rate/35.f);
        peakDecay_=std::exp(-1.f/(rate*.035f));
        slew_=-std::expm1(-1.f/(rate*.018f));
        clear();
    }
    void clear() {
        cuts_={};
        low_=peak_=startLevel_=previous_=fraction_=anchor_=period_=0;
        elapsed_=stable_=0; armed_=primed_=false;
    }
    void listen(float x) {
        peak_=std::max(std::abs(x),peak_*peakDecay_);
        if(peak_<1.e-18f) peak_=0;
        if(elapsed_<=maxPeriod_) ++elapsed_;
        else { primed_=false;stable_=0; }
        if(x < -std::max(.00035f,.16f*peak_)) armed_=true;
        if(armed_ && x>=0 && previous_<0) {
            const float fraction=x/(x-previous_);
            const float period=elapsed_+fraction_-fraction;
            if(primed_ && period>=2.7f && period<=maxPeriod_) {
                if(std::abs(period-anchor_)>.035f*period || peak_<.67f*startLevel_) {
                    anchor_=period_=period;startLevel_=peak_;stable_=0;
                } else {
                    period_+=.12f*(period-period_);
                    stable_+=elapsed_;
                    if(stable_>=dwell_) {
                        confirm(period_);
                        stable_=dwell_-int(.08f*rate_);
                    }
                }
            } else { anchor_=period_=0;stable_=0; }
            primed_=true;armed_=false;elapsed_=0;fraction_=fraction;
        }
        previous_=x;
    }
    float process(float phased,float depth,float dampingPole) {
        float active=0;
        for(auto& cut:cuts_) {
            phased=cut.process(phased,depth,slew_);
            active=std::max(active,cut.mix);
        }
        low_+=dampingPole*(phased-low_);
        if(std::abs(low_)<1.e-18f) low_=0;
        // When a mode is displaced, discourage ultrasonic replacement modes.
        return phased+.80f*active*(low_-phased);
    }
};

}
