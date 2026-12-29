#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fizr {

// Mono readers for the insert chain and the matrix return. Storage belongs to the
// processor that owns the tap. Every grain latches its pitch, window and length.
class LiveGrains {
public:
    enum Mode { Grains=10, Pulsar, Weave };
    struct Settings {
        float length=0, interval=1, speed=1, mix=.5f, lookback=0, scatter=0;
        float drift=0, omit=0, skew=.5f, edge=.5f;
        int window=0, burst=0;
        bool hold=false;
    };
    static Settings settings(int kind,int rate,const float* p) {
        Settings s;
        if(kind==Grains) {
            s.length=rate*.001f*p[0]; s.interval=rate/std::max(1.f,p[1]);
            s.speed=std::exp2(p[2]/12.f); s.mix=p[3];
            s.lookback=rate*.001f*p[4]; s.scatter=p[5]*rate*.40f;
            s.window=int(p[6]); s.hold=p[7]>=.5f;
        } else if(kind==Pulsar) {
            s.interval=rate/(.5f*std::exp2(10.f*p[0]));
            s.length=std::min(rate/std::exp2(10.f*p[1]),rate*.001f*p[2]);
            s.mix=p[3]; s.burst=int(p[4]); s.omit=p[5]; s.window=int(p[6]);
            s.skew=std::clamp(p[7]*.01f,.05f,.95f); s.lookback=.016f*rate;
        } else {
            s.length=rate*.001f*p[0]; s.interval=s.length/std::max(1.f,p[1]);
            s.edge=.025f+.475f*p[2]; s.drift=p[3]; s.hold=p[4]>=.5f;
            s.lookback=.025f*rate; s.scatter=rate*1.3f*s.drift; s.window=3; s.mix=1;
        }
        // Keep density changes bounded even with all 24 inserts active.
        s.interval=std::max(2.f,s.interval);
        s.length=std::clamp(s.length,2.f,4.f*s.interval);
        return s;
    }
    void reset(uint32_t seed) {
        for(auto& g:voices_) g.left=0;
        held_=wasHold_=false; clock_=0; step_=0; write_=valid_=0; ringing_=false; random_=seed|1u;
    }
    void retime(float previous,float next) {
        if(previous>0) clock_=std::min(next,clock_*next/previous);
    }
    bool ringing() const { return ringing_; }
    float process(float input,std::vector<float>& buffer,const Settings& s,bool running) {
        const int cap=int(buffer.size());
        if(!s.hold) held_=false;
        else if((!wasHold_ && valid_>=8) || valid_>=std::min(cap-2,int(s.length)+4)) held_=true;
        wasHold_=s.hold;
        const bool writing=!held_;
        if(writing) {
            buffer[write_]=input;
            if(++write_==cap) write_=0;
            valid_=std::min(cap,valid_+1);
        }
        if(running && valid_>=8 && --clock_<=0) {
            clock_+=s.interval;
            if(emits(s.burst) && (s.omit<=0 || noise()>=s.omit)) launch(s,cap,writing);
            step_=(step_+1)%96;
        } else if(!running) clock_=0;
        float sum=0, weight=0;
        ringing_=false;
        for(auto& g:voices_) {
            if(!g.left) continue;
            ringing_=true;
            int i=int(g.pos);
            int age=write_-i;
            if(age<=0) age+=cap;
            if(age<=valid_ && age>=2) {
                const float fraction=g.pos-i;
                const float sample=buffer[i]+fraction*(buffer[i+1==cap?0:i+1]-buffer[i]);
                const float env=window(g);
                sum+=env*sample; weight+=env;
            }
            g.pos+=g.speed; if(g.pos>=cap) g.pos-=cap;
            --g.left;
        }
        return sum/std::max(1.f,weight);
    }
private:
    struct Voice {
        int left=0,total=0,shape=0;
        double pos=0;
        float speed=1,invPeak=1,invFall=1,edge=1;
    };
    // Raised polynomial windows use no transcendental functions in the audio loop.
    static float window(const Voice& g) {
        float elapsed=float(g.total-g.left);
        float ramp=std::clamp(std::min(elapsed*g.invPeak,(g.left-1)*g.invFall),0.f,1.f);
        if(g.shape==2) return ramp;
        if(g.shape==3) ramp=std::min(1.f,ramp*g.edge);
        float rounded=ramp*ramp*(3.f-2.f*ramp);
        return g.shape==1?rounded*rounded:rounded;
    }
    bool emits(int pattern) const {
        switch(pattern) {
            case 1: return step_%3<2;
            case 2: return step_%4<3;
            case 3: return step_%2==0;
            case 4: return step_%4<2;
            default: return true;
        }
    }
    float noise() {
        random_=1664525u*random_+1013904223u;
        return float(random_>>8)*(1.f/16777216.f);
    }
    void launch(const Settings& s,int cap,bool writing) {
        for(auto& g:voices_) {
            if(g.left) continue;
            const float speed=s.speed*(1.f+s.drift*(noise()-.5f)*.48f);
            const float advance=writing?1.f:0.f;
            // Leave room for the reader to outrun the writer, or the writer to overtake it.
            const float towardsHead=std::max(0.f,speed-advance);
            const float towardsTail=std::max(0.f,advance-speed);
            const int span=int(std::min({s.length,(valid_-4)/std::max(.001f,towardsHead),
                                         (cap-5)/std::max(.001f,towardsHead+towardsTail)}));
            if(span<4) return;
            float low=2+towardsHead*span, high=std::min(float(valid_-1),cap-2.f-towardsTail*span);
            float delay=std::clamp(s.lookback+(noise()*2.f-1.f)*s.scatter,low,high);
            g.pos=double(write_)-delay;
            if(g.pos<0) g.pos+=cap;
            g.left=g.total=span; g.speed=speed; g.shape=s.window;
            g.invPeak=1.f/(s.skew*(span-1)); g.invFall=1.f/((1.f-s.skew)*(span-1));
            g.edge=.5f/s.edge;
            break;
        }
    }
    std::array<Voice,4> voices_{};
    int write_=0,valid_=0,step_=0;
    float clock_=0;
    uint32_t random_=1;
    bool ringing_=false,held_=false,wasHold_=false;
};
}
