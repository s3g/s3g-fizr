#pragma once
#include "fizr_node_insert.h"
#include "fizr_live_grains.h"
#include <vector>
#include <cstdint>

namespace fizr {

class BayModule {
public:
    enum { Echo=5, Comb, ModDelay, FrequencyShift, ReactivePhase };
    float reactivePosition() const { return active_==ReactivePhase ? legacy_.reactivePosition() : 0.f; }
    static constexpr int SlotHistorySeconds=2;
    void prepare(int rate,int seconds=SlotHistorySeconds,uint32_t seed=1) {
        rate_=rate; seed_=seed;
        buffer_.assign(rate*seconds+8,0.f); // Leave interpolation guards outside the usable history.
        slew_=1.f-std::exp(-1.f/(.012f*rate));
        fadeStep_=1.f/(.008f*rate);
        reset();
    }
    void reset() {
        active_=wanted_; applyControls(); fade_=1;
        legacy_.reset(rate_);
        if(usesNodeInsert()) legacy_.set(legacySettings_.data(),true,reactive_.data());
        clearHistory();
    }
    void set(const float* slot,const float* fx,bool immediate,const float* reactive=nullptr,const float* granular=nullptr) {
        if(reactive) std::copy_n(reactive,4,reactive_.begin());
        wanted_=slot[1]>.5f ? 0 : std::clamp(int(slot[0]),0,int(LiveGrains::Weave));
        // Preserve the original slot's processor-specific macros, trim and bypass.
        std::copy_n(slot,NodeInsert::Stride,legacySettings_.begin());
        if(wanted_>=Echo) legacySettings_[0]=wanted_==ReactivePhase?float(NodeInsert::ReactivePhase):0.f;
        if(wanted_>=LiveGrains::Grains && granular) {
            nextGrains_=LiveGrains::settings(wanted_,rate_,granular);
            pending_={0,0,1,nextGrains_.mix,0};
        } else if(wanted_==Echo) {
            pending_={fx[0]*.001f*rate_,fx[1]*.01f,1.f-.96f*fx[2],fx[3],0};
        } else if(wanted_==Comb) {
            const float period=rate_/std::max(25.f,fx[4]);
            pending_={period,std::min(.995f,std::pow(.001f,period/(rate_*.001f*std::max(15.f,fx[5])))),
                    1.f-.96f*fx[6],fx[7],0};
        } else if(wanted_==ModDelay) {
            pending_={fx[8]*.001f*rate_,fx[11]*.01f,1,fx[12],fx[10]*.8f};
            nextHz_=fx[9]*.01f;
        } else if(wanted_==FrequencyShift) {
            pending_={0,0,1,fx[15],0};
            nextHz_=fx[13]+fx[14]*.01f;
        }
        pendingTrim_=std::pow(10.f,slot[2]/20.f);
        if(active_==wanted_ || immediate) applyControls();
        if(immediate) { active_=wanted_; fade_=1; clearHistory(); }
        if(active_==wanted_ && usesNodeInsert()) legacy_.set(legacySettings_.data(),immediate,reactive_.data());
    }
    bool ringing() const { return tail_>0; }
    float process(float dry,bool running=true) {
        if(active_!=wanted_) {
            fade_=std::max(0.f,fade_-fadeStep_);
            if(fade_==0) {
                active_=wanted_; applyControls(); clearHistory();
                if(usesNodeInsert()) legacy_.set(legacySettings_.data(),true,reactive_.data());
            }
        } else if(fade_<1) fade_=std::min(1.f,fade_+fadeStep_);
        if(!active_) return dry;
        if(usesNodeInsert()) return dry+fade_*(legacy_.process(dry)-dry);
        for(int i=0;i<5;i++) current_[i]+=(target_[i]-current_[i])*slew_;
        trim_+=(targetTrim_-trim_)*slew_;
        float wet=0;
        if(active_>=LiveGrains::Grains) {
            wet=grains_.process(dry,buffer_,grainSettings_,running);
            tail_=grains_.ringing()?1:0;
        } else if(active_==FrequencyShift) {
            // Quadrature all-pass pair (two-sample sections), one branch delayed one sample.
            const float real=hilbert(dry,real_,{.6923878f,.9360654f,.9882295f,.9987488f});
            const float imag=hilbert(dry,imag_,{.4021921f,.8561711f,.9722910f,.9952885f});
            wet=delayed_*cosine_+imag*sine_;
            delayed_=real;
            rotate();
        } else {
            float lag=current_[0];
            if(active_==ModDelay) { lag*=1.f+current_[4]*sine_; rotate(); }
            lag=std::clamp(lag,1.f,float(buffer_.size()-2));
            const int whole=int(lag), cap=int(buffer_.size());
            int a=write_-whole;
            if(a<0) a+=cap;
            const float newer=whole<=valid_ ? buffer_[a] : 0;
            const float older=whole<valid_ ? buffer_[a==0?cap-1:a-1] : 0;
            wet=newer+(lag-whole)*(older-newer);
            damp_+=(wet-damp_)*current_[2];
            const float feedback=dry+current_[1]*damp_;
            buffer_[write_]=bounded(feedback);
            if(++write_==cap) write_=0;
            valid_=std::min(cap,valid_+1);
            if(std::abs(feedback)>.000025f) tail_=std::min(cap,int(std::ceil(std::max(current_[0],target_[0])*(active_==ModDelay?1.81f:1.f)))+8);
            else if(tail_>0) --tail_;
        }
        float out=bounded(trim_*(dry+current_[3]*(wet-dry)));
        return dry+fade_*(out-dry);
    }
    static float bounded(float x) {
        float excess=std::abs(x)-.90f;
        return excess>0 ? std::copysign(.90f+.10f*excess/(excess+.10f),x) : x;
    }
private:
    using History=std::array<std::array<float,2>,4>;
    float hilbert(float x,History& history,const std::array<float,4>& coefficients) {
        for(int i=0;i<4;i++) {
            float& z=history[i][parity_];
            const float a=coefficients[i]*coefficients[i];
            float y=a*x+z; z=a*y-x; x=y;
        }
        return x;
    }
    void applyControls() {
        target_=pending_; targetTrim_=pendingTrim_;
        if(wanted_>=LiveGrains::Grains) {
            grains_.retime(grainSettings_.interval,nextGrains_.interval);
            grainSettings_=nextGrains_;
        }
        if(wanted_==FrequencyShift || wanted_==ModDelay) oscillator(nextHz_);
    }
    void oscillator(float hz) {
        float angle=6.28318530718f*hz/rate_;
        sinStep_=std::sin(angle); cosStep_=std::cos(angle);
    }
    void rotate() {
        float x=cosine_*cosStep_-sine_*sinStep_;
        sine_=sine_*cosStep_+cosine_*sinStep_; cosine_=x; parity_^=1;
        if(++ticks_==256) {
            const float scale=1.f/std::max(.01f,std::hypot(cosine_,sine_));
            cosine_*=scale; sine_*=scale; ticks_=0;
        }
    }
    void clearHistory() {
        grains_.reset(seed_);
        write_=valid_=tail_=parity_=ticks_=0; damp_=sine_=delayed_=0; cosine_=1;
        real_={}; imag_={}; current_=target_; trim_=targetTrim_;
    }
    bool usesNodeInsert() const { return active_<Echo || active_==ReactivePhase; }
    std::array<float,4> reactive_{};
    NodeInsert legacy_;
    LiveGrains grains_;
    LiveGrains::Settings grainSettings_{},nextGrains_{};
    uint32_t seed_=1;
    std::array<float,NodeInsert::Stride> legacySettings_{};
    std::vector<float> buffer_;
    History real_{},imag_{};
    std::array<float,5> current_{},target_{},pending_{};
    int rate_=48000,active_=0,wanted_=0,write_=0,valid_=0,tail_=0,parity_=0,ticks_=0;
    float slew_=0,fadeStep_=1,fade_=1,damp_=0,targetTrim_=1,trim_=1,pendingTrim_=1,nextHz_=0;
    float sine_=0,cosine_=1,sinStep_=0,cosStep_=1,delayed_=0;
};

class InsertBay {
    struct Cable {
        int source=0,target=0;
        bool cycle=false,keepInput=false,tripped=false,initializeLocal=false;
        int stress=0;
        float dc=0,returnMix=1;
        void clearDetector() { stress=0; dc=0; tripped=false; }
        float amount=0,level=0,local=1,levelTarget=0,localTarget=1;
    };
public:
    void prepare(int rate) {
        ramp_=1.f/(.010f*rate); slew_=1.f-std::exp(-1.f/(.008f*rate));
        dcRate_=-std::expm1(-6.2831853f*12.f/rate);
        tripSamples_=std::max(1,rate/25); // 40 ms of overload; brief strikes drain the counter.
        returnStep_=1.f/(.005f*rate);
        uint32_t seed=23;
        for(auto& row:modules_) for(auto& m:row) { m.prepare(rate,BayModule::SlotHistorySeconds,seed); seed+=3929; }
        reset();
    }
    void reset() {
        previous_.fill(0); next_.fill(0); tail_.fill(false); tails_=drain_=0;
        for(auto& row:modules_) for(auto& m:row) m.reset();
        for(auto& c:cables_) {
            c.source=c.target; c.amount=c.target?1:0; c.local=c.keepInput?1:c.localTarget; c.level=c.levelTarget;
            c.clearDetector(); c.returnMix=1;
        }
    }
    float reactivePosition(int n,int s) const { return modules_[n][s].reactivePosition(); }
    void set(int node,int slot,const float* p,const float* fx,bool immediate,const float* reactive=nullptr,const float* granular=nullptr) { modules_[node][slot].set(p,fx,immediate,reactive,granular); }
    void wire(int jack,int source,float level,bool replace,bool immediate) {
        auto& c=cables_[jack];
        source=std::clamp(source,0,32);
        level=std::clamp(level,0.f,1.f);
        topologyDirty_|=immediate || c.target!=source || (c.localTarget==0)!=replace || (c.levelTarget==0)!=(level==0);
        if((level==0 && c.levelTarget>0) || immediate) c.clearDetector();
        c.target=source; c.levelTarget=level; c.localTarget=replace?0.f:1.f;
        if(immediate) {
            c.initializeLocal=true;
            c.source=c.target; c.amount=c.target?1:0; c.local=c.localTarget; c.level=c.levelTarget; c.returnMix=1;
        }
    }
    void updateTopology() {
        if(!topologyDirty_) return;
        topologyDirty_=false;
        // Find taps that can receive excitation from an engine, following the requested ADD/REPLACE wiring.
        uint32_t fed=0x11111111u; // The first tap in each node is its engine output.
        for(int pass=0;pass<32;pass++) {
            const uint32_t before=fed;
            for(int i=0;i<32;i++) if(i%4!=3) {
                const auto& c=cables_[i];
                if(((!c.target || c.localTarget!=0) && (fed&bit(i)))
                        || (c.target && c.levelTarget>0 && (fed&bit(c.target-1)))) fed|=bit(i+1);
            }
            if(before==fed) break;
        }
        auto reach=upstream(false);
        for(int i=0;i<32;i++) {
            auto& c=cables_[i];
            c.keepInput=c.localTarget==0 && closesCycle(reach,i) && !(fed&bit(i+1));
        }
        // The retained local feeds can themselves re-open a serial path.
        reach=upstream(true);
        for(int i=0;i<32;i++) {
            auto& c=cables_[i];
            c.cycle=closesCycle(reach,i);
            if(c.initializeLocal) {
                c.local=c.keepInput?1.f:c.localTarget;
                c.initializeLocal=false;
            }
            if(!c.cycle && c.source==c.target) c.clearDetector();
        }
    }
    // Four muted-return bits, then four retained-input bits, for this node's display.
    int guardStatus(int node) const {
        int bits=0;
        for(int j=0;j<4;j++) {
            const auto& c=cables_[node*4+j];
            if(c.tripped && c.source==c.target && c.target) bits|=1<<j;
            if(c.keepInput) bits|=16<<j;
        }
        return bits;
    }
    bool ringing() const { return tails_!=0 || drain_>0; }
    void advance() {
        previous_=next_;
        if(tails_) drain_=32;
        else if(drain_>0) --drain_;
    }
    void startPause() {
        previous_.fill(0); next_.fill(0);
        for(auto& c:cables_) { c.dc=0; c.stress=0; }
    }
    float process(int n,float dry,bool wired) {
        if(!std::isfinite(dry)) dry=0;
        bool tail=false;
        for(int j=0;j<4;j++) {
            int jack=n*4+j;
            next_[jack]=dry;
            auto& c=cables_[jack];
            if((wired || !c.cycle) && (c.target || c.source)) {
                if(c.target!=c.source) {
                    c.amount=std::max(0.f,c.amount-ramp_);
                    if(c.amount==0) {
                        c.source=c.target; c.clearDetector(); c.returnMix=1;
                    }
                } else c.amount=std::min(1.f,c.amount+ramp_);
                c.level+=(c.levelTarget-c.level)*slew_;
                const float localTarget=c.keepInput ? 1.f : c.localTarget;
                c.local+=(localTarget-c.local)*slew_;
                if(c.source && c.amount>0) {
                    float sample=previous_[c.source-1];
                    const bool guarded=c.cycle || c.source!=c.target;
                    if(!std::isfinite(sample)) { c.tripped=true; sample=0; }
                    float cross=sample*c.level;
                    if(guarded) {
                        // Strip DC and leave a little loss in every feedback return.
                        c.dc+=dcRate_*(cross-c.dc);
                        cross=.96f*(cross-c.dc);
                        // Measure the cable's contribution as well as the sum: a loud local hit
                        // by itself must never trip an otherwise quiet return.
                        if(!c.tripped && c.levelTarget>0) {
                            const float excursion=std::abs(c.local*dry+cross);
                            if(std::abs(cross)>.45f && (excursion>1.f || std::abs(cross)>.89f)) {
                                c.stress=std::min(tripSamples_,c.stress+1);
                            } else c.stress=std::max(0,c.stress-1);
                            if(c.stress==tripSamples_) c.tripped=true;
                        }
                    } else { c.dc=0; c.stress=0; }
                    if(c.tripped) c.returnMix=std::max(0.f,c.returnMix-returnStep_);
                    else if(c.returnMix<1) c.returnMix=std::min(1.f,c.returnMix+returnStep_);
                    const float local=c.local*dry;
                    const float linked=cross==0 ? local : BayModule::bounded(local+cross);
                    dry+=(c.amount*c.returnMix)*(linked-dry);
                }
            }
            if(j<3) { dry=modules_[n][j].process(dry,wired); tail|=modules_[n][j].ringing(); }
        }
        if(tail!=tail_[n]) { tails_+=tail?1:-1; tail_[n]=tail; }
        return dry;
    }
private:
    static uint32_t bit(int i) { return uint32_t(1)<<i; }
    using Reach=std::array<uint32_t,32>;
    Reach upstream(bool retainInput) const {
        Reach reach{};
        for(int i=0;i<32;i++) if(i%4!=3) {
            const auto& c=cables_[i];
            if(!c.target || c.localTarget!=0 || (retainInput && c.keepInput)) reach[i+1]|=bit(i);
            if(c.target) reach[i+1]|=bit(c.target-1);
        }
        for(int k=0;k<32;k++) for(int i=0;i<32;i++)
            if(reach[i]&bit(k)) reach[i]|=reach[k];
        return reach;
    }
    bool closesCycle(const Reach& reach,int i) const {
        int src=cables_[i].target-1;
        return src>=0 && i%4!=3 && (src==i+1 || (reach[src]&bit(i+1)));
    }
    std::array<std::array<BayModule,3>,8> modules_{};
    std::array<Cable,32> cables_{};
    std::array<float,32> previous_{},next_{};
    std::array<bool,8> tail_{};
    int tails_=0,drain_=0;
    bool topologyDirty_=true;
    int tripSamples_=1920;
    float dcRate_=0,returnStep_=1,ramp_=.01f,slew_=.01f;
};
} // namespace fizr
