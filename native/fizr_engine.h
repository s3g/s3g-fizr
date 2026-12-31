#pragma once

#include "fizr_send_fx.h"
#include "fizr_node_insert.h"
#include "fizr_insert_bay.h"
#include "fizr_fracture_puck.h"
#include "fizr_relay.h"
#include "fizr_radio.h"
#include "fizr_network_voices.h"
#include "s3g/s3g_matrix_flow_shapes.h"
#include "s3g/s3g_structural_failure.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace fizr {

inline constexpr int Nodes = 8, Routes = Nodes * Nodes;
inline constexpr int MotionOffset = Routes, NodeOffset = Routes * 2, NodeStride = 5;
inline constexpr int GlobalOffset = NodeOffset + Nodes * NodeStride;
inline constexpr int Level = GlobalOffset, Regen = Level + 1, Depth = Level + 2, Rate = Level + 3;
inline constexpr int Shape = Level + 4, Hold = Level + 5, Response = Level + 6, Fast = Level + 7;
inline constexpr int PanRotation = Level + 8, PanMode = Level + 9, PanSlot = Level + 10;
inline constexpr int Mute = PanSlot + Nodes, Solo = Mute + Nodes;
inline constexpr int Filter = Solo + Nodes, Cutoff = Filter + 1, Wet = Filter + 2, DelaySend = Wet + 1;
inline constexpr int VerbSend = DelaySend + Nodes, DelayMs = VerbSend + Nodes, Feedback = DelayMs + 1;
inline constexpr int DelayReturn = Feedback + 1, Decay = DelayReturn + 1, VerbTone = Decay + 1;
inline constexpr int VerbReturn = VerbTone + 1, DelayTone = VerbReturn + 1, Crossfeed = DelayTone + 1;
inline constexpr int VerbType = Crossfeed + 1, PreMs = VerbType + 1, VerbWidth = PreMs + 1;
inline constexpr int InsertOffset = VerbWidth + 1, React = InsertOffset + Nodes * NodeInsert::Stride;
inline constexpr int ReactDepth=React+1, Threshold=React+2, AttackMs=React+3, ReleaseMs=React+4;
inline constexpr int Detail=ReleaseMs+1, DetailStride=14;
enum DetailField { FissureFree, BodyType, RingTime, Hardness, Sensitivity, ShiftFree, ShiftHz, ShiftBody, ShiftRegen, Armed, Lookback, CutLength, CutMix, Overdub };
inline constexpr int BusSend=Detail+Nodes*DetailStride, BusDest=BusSend+Nodes, BusReturn=BusDest+1,
        BusInsert=BusReturn+1, PuckRate=BusInsert+NodeInsert::Stride, PuckVoid=PuckRate+1,
        PuckEdge=PuckRate+2, PuckSpace=PuckRate+3, PuckMask=PuckRate+4, PuckTouch=PuckRate+5, PuckGrain=PuckTouch+1, PuckWindow=PuckGrain+1,
        PuckCutZ=PuckWindow+1, PuckSpliceZ=PuckWindow+2, PuckGrainZ=PuckWindow+3, RelayMode=PuckGrainZ+1, RelayHold=RelayMode+Nodes, RelayHops=RelayHold+Nodes,
        RelayDelay=RelayHops+1, RadioOffset=RelayDelay+1, RadioStride=6, NatureOffset=RadioOffset+RadioStride*Nodes,
        NatureStride=11, ExtraOffset=NatureOffset+NatureStride*Nodes, ExtraStride=20, BayOffset=ExtraOffset+ExtraStride*Nodes, BayFx=BayOffset+16*NodeInsert::Stride,
        BayWires=BayFx+24*16, ReactiveBus=BayWires+32*3, ReactiveSlots=ReactiveBus+4, GrainSlots=ReactiveSlots+Nodes*3*4, GrainStride=16,
        WeaveReturn=GrainSlots+Nodes*3*GrainStride, Parameters=WeaveReturn+5;
inline constexpr int extraControl(int node,int field) { return ExtraOffset+node*ExtraStride+field; }
inline constexpr int natureControl(int node, int field) { return NatureOffset+node*NatureStride+field; }
inline constexpr int radioControl(int node, int field) { return RadioOffset+node*RadioStride+field; }
inline constexpr int detail(int n,int field) { return Detail+n*DetailStride+field; }
inline constexpr int MeterOffset = Routes + 1, AudioMeters = MeterOffset + Nodes, RelayLights = AudioMeters + 2, BayGuardMeters = RelayLights + Nodes, ReactiveMeter = BayGuardMeters + Nodes, Readout = ReactiveMeter + 1 + Nodes*3;
inline constexpr float Tau = 6.28318530718f;
using Patch = std::array<float, Parameters>;

struct StereoPan { float left, right; };

inline StereoPan nodePan(const Patch& patch, int node) noexcept {
    if (patch[PanMode] < .5f) {
        const float right = .22f + .56f * node / (Nodes - 1);
        return {1.f - right, right};
    }
    const float turn = patch[PanRotation] / 360.f + patch[PanSlot + node] / Nodes;
    const float right = std::clamp(.5f + .5f * std::sin(Tau * turn), 0.f, 1.f);
    // Match the old center level while keeping power constant across the stereo field.
    return {std::sqrt(.5f * (1.f - right)), std::sqrt(.5f * right)};
}

inline float saturate(float input) noexcept { return input / (1.f + std::abs(input)); }
inline float flush(float input) noexcept { return std::abs(input) < 1.e-17f ? 0.f : input; }
inline float turn(float phase) noexcept { return phase - std::floor(phase); }

inline constexpr int ScopeSamples = 96;
using ScopeFrame = std::array<float, Routes * ScopeSamples>;

class WireScope {
public:
    void prepare(int rate) noexcept {
        stride_ = std::max(1, (rate + 12000) / 24000);
        reset();
    }

    void reset() noexcept {
        frames_ = 0;
        remaining_ = 0;
        published_.store(0, std::memory_order_release);
    }

    void capture(const std::array<float, Nodes>& sources, const std::array<float, Routes>& gains) noexcept {
        if (remaining_ > 0) {
            --remaining_;
            return;
        }
        remaining_ = stride_ - 1;
        auto& frame = history_[frames_ % History];
        for (int route = 0; route < Routes; ++route) {
            frame[route].store(sources[route % Nodes] * gains[route], std::memory_order_relaxed);
        }
        published_.store(++frames_, std::memory_order_release);
    }

    bool read(ScopeFrame& output) const noexcept {
        const uint64_t end = published_.load(std::memory_order_acquire);
        const int count = static_cast<int>(std::min<uint64_t>(end, ScopeSamples));
        const int padding = ScopeSamples - count;
        if (padding != 0) output.fill(0.f);
        for (int i = 0; i < count; ++i) {
            const auto& frame = history_[(end - count + i) % History];
            for (int route = 0; route < Routes; ++route) {
                output[route * ScopeSamples + padding + i] = frame[route].load(std::memory_order_relaxed);
            }
        }
        // Discard a snapshot if the audio thread began overwriting its window during the read.
        const uint64_t after = published_.load(std::memory_order_acquire);
        return after >= end && after - end < History - ScopeSamples;
    }

private:
    static constexpr unsigned History = 512;
    std::array<std::array<std::atomic<float>, Routes>, History> history_{};
    std::atomic<uint64_t> published_{0};
    uint64_t frames_ = 0;
    int stride_ = 2, remaining_ = 0;
};

// Event IDs also travel through the float clip packet. Keep this encoding in
// sync with the legacy FizrClip event range; every supported ID is exactly representable.
inline constexpr int StrikeEvent = 4096, FractureEvent = 4097, CutEvent = 4098;
inline constexpr int BurstBase = 8192, BurstGapMin = 12, BurstGaps = 114;
inline constexpr int BurstEnd = BurstBase + 96 * BurstGaps * 7 * 3;
// Offset encodes 8..240 ms. The event mask is always the original source node(s).
inline constexpr int RelayEventBase=4200, RelayMinMs=8, RelayMaxMs=240;
inline bool relayEvent(int id) noexcept { return id>=RelayEventBase+RelayMinMs && id<=RelayEventBase+RelayMaxMs; }
inline bool clipEvent(int id) {
    return relayEvent(id) || (id >= StrikeEvent && id <= CutEvent) || (id >= BurstBase && id < BurstEnd);
}
struct Gesture {
    int kind, hits, gapMs, fall;
    static Gesture decode(int id) noexcept {
        if (relayEvent(id)) return {3, 1, id-RelayEventBase, 0};
        if (id < BurstBase) return {id - StrikeEvent, 1, 0, 0};
        const int shape = id - BurstBase;
        return {shape % 3, 2 + shape / 3 % 7, BurstGapMin + shape / 21 % BurstGaps,
                shape / (21 * BurstGaps)};
    }
};

class Engine {
public:
    void prepare(int rate) noexcept {
        rate_ = rate;
        smooth_ = 1.f - std::exp(-1.f / (rate * .012f));
        gateSlew_ = 1.f - std::exp(-1.f / (rate * .002f));
        energySlew_ = 1.f - std::exp(-1.f / (rate * .050f));
        bay_.prepare(rate);
        busInsert_.prepare(rate,4,917);
        for (int n=0; n<Nodes; ++n) { fracture_[n].prepare(n); relay_[n].prepare(rate); }
        sendFx_.prepare(rate);
        dc_ = std::exp(-Tau * 22.f / rate);
        phase_ = 0;
        gains_.fill(0);
        outputLevel_ = 0;
        limiter_ = 1;
        resetSignal();
        motionCounter_ = 0;
        configured_ = false;
    }

    void setPatch(const Patch& patch, int routeFadeFrames = -1, bool fadeChangedRoutes = false) noexcept {
        if (routeFadeFrames >= 0) {
            for (int route = 0; route < Routes; ++route) {
                const bool wasConnected = patch_[route] != 0.f, willConnect = patch[route] != 0.f;
                const bool changed = patch_[route] != patch[route] || patch_[MotionOffset + route] != patch[MotionOffset + route];
                if (wasConnected == willConnect && !(fadeChangedRoutes && willConnect && changed)) continue;
                routeFades_[route] = {routeValue(route, false), routeValue(route, true),
                    renderFrame_, renderFrame_ + static_cast<uint64_t>(routeFadeFrames)};
            }
        }
        applyPatch(patch);
    }

    void startScene(const Patch& patch) noexcept {
        resetSignal();
        phase_ = 0;
        motionCounter_ = 0;
        limiter_ = 1;
        configured_ = false;
        applyPatch(patch);
        gains_ = wanted_;
        regeneration_ = targetRegen_;
        outputLevel_ = masterLevel_;
        runGain_ = 1;
        for (auto& voice : voices_) {
            voice.level = voice.targetLevel;
            voice.delay = voice.targetDelay;
        }
        reseed();
    }

    void setOutput(float output) noexcept {
        patch_[Level] = output;
        masterLevel_ = output * output * 1.2f;
    }

    const Patch& controls() const noexcept { return patch_; }

    void reseed() noexcept {
        for (auto& voice : voices_) if (voice.kind < Divider) voice.excite(false);
    }

    void strike(unsigned mask, bool fracture) noexcept {
        gesture(fracture ? FractureEvent : StrikeEvent, mask);
    }

    void cut(unsigned mask) noexcept { gesture(CutEvent, mask); }

    void gesture(int id, unsigned mask) noexcept {
        if (!clipEvent(id) || !mask) return;
        const Gesture shape = Gesture::decode(id);
        if (shape.kind == 2) return; // Retired memory cuts keep their event IDs in old clips.
        mask = newEventNodes(mask, shape.kind);
        if (relayEvent(id)) {
            startedRelay_ |= mask;
            for (int n=0; n<Nodes; ++n) if (mask & (1u<<n)) {
                auto& path = paths_[n];
                path = {Never, n, unsigned(1u<<n), int(std::clamp(patch_[RelayHops],0.f,3.f)),
                        shape.gapMs, relayInterval()};
                fireRelay(n, shape.gapMs, true);
                if (path.left) {
                    path.next=renderFrame_+path.delay;
                    nextRelay_=std::min(nextRelay_,path.next);
                }
            }
            return;
        }
        const int gap = (rate_ * shape.gapMs + 500) / 1000;
        for (int n = 0; n < Nodes; ++n) {
            if (!(mask & (1u << n))) continue;
            auto& train = trains_[shape.kind][n];
            train.next = Never;
            performHit(n, shape.kind, 1.f);
            if (shape.hits > 1) {
                train = {renderFrame_ + gap, gap, shape.hits - 1,
                         .01f * shape.fall / (shape.hits - 1), 1.f};
                nextHit_ = std::min(nextHit_, train.next);
            }
        }
    }

    void cancelBursts() noexcept {
        if (nextHit_ == Never) return;
        for (auto& kind : trains_) for (auto& train : kind) train.next = Never;
        nextHit_ = Never;
    }

    unsigned heldOrigins(const Patch& live) const noexcept {
        unsigned held=0;
        for (int n=0; n<Nodes; ++n)
            if ((startedRelay_ & (1u<<n)) && live[RelayHold+n]>=.5f) held |= 1u<<n;
        return held;
    }
    void cancelRelay() noexcept {
        startedRelay_=0;
        nextRelay_=Never;
        for (auto& path : paths_) path.next=Never;
        for (auto& cell : relay_) cell.release();
        lightUntil_.fill(0);
    }

    void resetSignal() noexcept {
        cancelRelay();
        for (auto& cell : relay_) cell.reset();
        cancelBursts();
        for (int n=0; n<Nodes; ++n) fracture_[n].reset(n);
        busInsert_.reset();
        busActive_=false; busSignal_=0;
        busGains_.fill(0); busTaps_.fill(0);
        bay_.reset();
        blockPeaks_.fill(0);
        detector_.fill(0); edge_.fill(0); above_.fill(false);
        routeFades_.fill({});
        renderFrame_ = 0;
        eventFrame_ = 0;
        eventMasks_.fill(0);
        sendFx_.reset();
        lastDryL_ = lastDryR_ = 0;
        filterMemory_.fill(0);
        returns_.fill(0);
        peak_.fill(0);
        masterPeak_ = runGain_ = leftDc_ = rightDc_ = previousL_ = previousR_ = 0;
        for (int i = 0; i < Nodes; ++i) {
            voices_[i].reset(rate_, i);
            if (configured_ && voices_[i].kind>=Divider)
                voices_[i].network.configure(voices_[i].kind,voices_[i].tune,patch_.data()+extraControl(i,0),rate_);

        }
    }

    bool pendingAudio() const noexcept { return runGain_ >= .000025f || sendFx_.ringing() || bay_.ringing(); }

    void render(float* output, int frames, bool running, WireScope* scope = nullptr, float* nodeSamples = nullptr,
                float* returns = nullptr) noexcept {
        if (returns) std::fill_n(returns, 4 * frames, 0.f);
        if (!running) { cancelBursts(); cancelRelay(); if(bayRunning_) bay_.startPause(); }
        if (!running && bayRunning_) {
            for (int n=0; n<Nodes; ++n) heldMonitor_[n] = next_[n] * voices_[n].level * .48f;
        }
        bayRunning_=running;
        const float targetRun = running ? 1.f : 0.f;
        const bool filterActive = targetLow_ > 0 || targetHigh_ > 0 || lowMix_ > .000001f || highMix_ > .000001f;
        if (!filterActive) lowMix_ = highMix_ = 0.f;
        for (int frame = 0; frame < frames; ++frame) {
            runGain_ += (targetRun - runGain_) * smooth_;
            if (!running && !pendingAudio()) {
                if (nodeSamples) std::fill_n(nodeSamples + frame * Nodes, (frames - frame) * Nodes, 0.f);
                masterPeak_ = 0;
                std::fill_n(output + frame * 2, (frames - frame) * 2, 0.f);
                return;
            }
            float* monitor = nodeSamples ? nodeSamples + frame * Nodes : nullptr;
            float left = 0, right = 0, dl = 0, dr = 0, vl = 0, vr = 0;
            const bool processSends = (running && sendsOpen_) || sendFx_.ringing();
            float wetOpening = running ? 0.f : 1.f;
            if (running) {
                if (renderFrame_ == nextHit_) playRepeats();
                if (renderFrame_ == nextRelay_) travel();
                ++renderFrame_;
                if (--motionCounter_ <= 0) {
                    motionCounter_ = 32;
                    if (patch_[Hold] < .5f) phase_ = turn(phase_ + 32.f * motionHz_ / rate_);
                    if(patch_[React]>0) observe();
                    updateMotion();
                }
                regeneration_ += (targetRegen_ - regeneration_) * smooth_;
                const float routeSlew = patch_[Response] == 2.f && patch_[Shape] != 0.f ? gateSlew_ : smooth_;
                float busInput=0;
                for (int dst = 0; dst < Nodes; ++dst) {
                    const float destination=dst==static_cast<int>(patch_[BusDest]) ? patch_[BusReturn] : 0.f;
                    float input=0;
                    if(busActive_) {
                        busGains_[dst]+=(destination-busGains_[dst])*smooth_;
                        input=busSignal_*busGains_[dst];
                    }
                    for (int src = 0; src < Nodes; ++src) {
                        const int index = dst * Nodes + src;
                        gains_[index] += (wanted_[index] - gains_[index]) * routeSlew;
                        input += gains_[index] * returns_[src];
                    }
                    auto& voice = voices_[dst];
                    const float guard = 1.f / (1.f + voice.envelope * .72f);
                    const float dry = voice.process(input * regeneration_ * guard, smooth_);
                    float node = bay_.process(dst,dry,true);
                    node = fracture_[dst].process(node, (puckTargets_ & (1 << dst)) != 0, puckShape_);
                    wetOpening = std::max(wetOpening, fracture_[dst].opening());
                    node = relay_[dst].process(node, patch_[RelayHold+dst] >= .5f);
                    if(busActive_) {
                        busTaps_[dst]+=(patch_[BusSend+dst]-busTaps_[dst])*smooth_;
                        busInput+=node*busTaps_[dst];
                    }
                    if (patch_[React]>0) blockPeaks_[dst]=std::max(blockPeaks_[dst],std::abs(node));
                    voice.envelope += (std::abs(node) - voice.envelope) * energySlew_;
                    next_[dst] = node;
                    const float heard = node * voice.level * .48f;
                    if (monitor) monitor[dst] = heard * runGain_;
                    auto& pan = pans_[dst];
                    const auto& target = targetPans_[dst];
                    pan.left += (target.left - pan.left) * smooth_;
                    pan.right += (target.right - pan.right) * smooth_;
                    const float nodeL = heard * pan.left, nodeR = heard * pan.right;
                    left += nodeL;
                    right += nodeR;
                    if (processSends) {
                        auto& d = delaySends_[dst];
                        auto& v = verbSends_[dst];
                        d += smooth_ * (patch_[DelaySend + dst] - d);
                        v += smooth_ * (patch_[VerbSend + dst] - v);
                        dl += d * nodeL; dr += d * nodeR;
                        vl += v * nodeL; vr += v * nodeR;
                    }
                    peak_[dst] = std::max(std::abs(heard), peak_[dst] * .9997f);
                }
                if (scope != nullptr) scope->capture(returns_, gains_);
                // The bus uses the preceding sample on re-entry. Mixer mute and pan are downstream.
                if(busActive_) busSignal_=saturate(busInsert_.process(saturate(busInput)));
                bay_.advance();
                returns_ = next_;
                lastDryL_ = left;
                lastDryR_ = right;
            }
            if (!running && monitor) {
                for (int n=0; n<Nodes; ++n) monitor[n] = heldMonitor_[n] * runGain_;
            }
            left = lastDryL_ * runGain_;
            right = lastDryR_ * runGain_;
            if (!running && bay_.ringing()) {
                // Drain local time effects in series without exciting engines or reopening feedback cables.
                for(int n=0;n<Nodes;n++) {
                    auto& voice=voices_[n];
                    voice.level+=(voice.targetLevel-voice.level)*smooth_;
                    const float tail=bay_.process(n,0,false)*voice.level*.48f*(1.f-runGain_);
                    if (monitor) monitor[n] += tail;
                    left+=tail*pans_[n].left;
                    right+=tail*pans_[n].right;
                }
                bay_.advance();
            }
            if (processSends) {
                const float dryL = left, dryR = right;
                sendFx_.process(dl * runGain_, dr * runGain_, vl * runGain_, vr * runGain_, left, right,
                                returns ? returns + frame * 4 : nullptr);
                if (returns && wetOpening < 1.f)
                    for (int c=0;c<4;++c) returns[frame*4+c] *= wetOpening;
                // Close the shared returns only when every node closes together. Keep their tails running.
                if (wetOpening < 1.f) {
                    left = dryL + (left - dryL) * wetOpening;
                    right = dryR + (right - dryR) * wetOpening;
                }
            }
            const float dcL = left - previousL_ + dc_ * leftDc_;
            const float dcR = right - previousR_ + dc_ * rightDc_;
            leftDc_ = flush(dcL);
            rightDc_ = flush(dcR);
            previousL_ = left;
            previousR_ = right;
            outputLevel_ += (masterLevel_ - outputLevel_) * smooth_;
            float fxL = leftDc_, fxR = rightDc_;
            if (filterActive) {
                filterPole_ += (targetPole_ - filterPole_) * smooth_;
                lowMix_ += (targetLow_ - lowMix_) * smooth_;
                highMix_ += (targetHigh_ - highMix_) * smooth_;
                fxL = filter(fxL, filterMemory_[0]);
                fxR = filter(fxR, filterMemory_[1]);
            }
            const float l = outputLevel_ * fxL;
            const float r = outputLevel_ * fxR;
            const float limit = .88f / std::max(.88f, std::max(std::abs(l), std::abs(r)));
            limiter_ = std::min(limit, limiter_ + (1.f - limiter_) * energySlew_);
            output[2 * frame] = l * limiter_;
            output[2 * frame + 1] = r * limiter_;
            masterPeak_ = std::max(std::max(std::abs(l), std::abs(r)) * limiter_, masterPeak_ * .9997f);
        }
    }

    std::array<float, Readout> readout() const noexcept {
        std::array<float, Readout> data{};
        std::copy(gains_.begin(), gains_.end(), data.begin());
        data[Routes] = phase_;
        for (int i = 0; i < Nodes; ++i) data[MeterOffset + i] = runGain_ * peak_[i];
        for (int n=0; n<Nodes; ++n) {
            if (renderFrame_<lightUntil_[n]) data[RelayLights+n]=lightMs_[n];
            else if (patch_[RelayHold+n]>=.5f && (startedRelay_ & (1u<<n)))
                data[RelayLights+n]=paths_[n].ms;
        }
        for(int n=0;n<Nodes;n++) data[BayGuardMeters+n]=float(bay_.guardStatus(n));
        data[ReactiveMeter]=busActive_?busInsert_.reactivePosition():0.f;
        for(int n=0;n<Nodes;n++) for(int s=0;s<3;s++) data[ReactiveMeter+1+n*3+s]=bay_.reactivePosition(n,s);
        data[AudioMeters] = masterPeak_;
        data[AudioMeters + 1] = limiter_;
        return data;
    }

private:
    std::array<float, Nodes> heldMonitor_{};
    struct Voice {
        static constexpr int History = 2048, Mask = History - 1;
        std::array<float, History> delayBuffer{};
        std::array<float, 4> inPhase{}, quadrature{};
        std::array<float, 3> modeX{}, modeY{}, cosine{}, sine{};
        s3g::StructuralFailureModel failure;
        s3g::StructuralFailureParams material;
        RadioVoice radio;
        NetworkVoice network;
        float reflex=0, recoil=0, recoilRelease=0, recoilAttack=0, debris=1, crackGain=1;
        float switchFrom = 0, switchTail = 0, lastSample = 0;
        uint32_t seed = 1;
        int write = 0, valid = 0, kind = 0;
        float level = 0, targetLevel = 0, drive = .5f, tune = 0, tone = .5f;
        float delay = 100, targetDelay = 100, seedEnvelope = 0, seedDecay = .999f;
        float phase = 0, low = 0, envelope = 0, skew = .001f, trail = 0;
        float dcPole = .995f, dcOutput = 0, dcInput = 0;

        void reset(int sampleRate, int node) noexcept {
            seed = 0x6247eaf3u ^ (0x9e3779b9u * (node + 1u));
            failure.prepare(sampleRate, seed);
            radio.reset(sampleRate, node); network.reset(); recoil=0;
            switchFrom = switchTail = lastSample = 0;
            inPhase.fill(0);
            quadrature.fill(0);
            modeX.fill(0);
            modeY.fill(0);
            write = valid = 0;
            phase = low = envelope = trail = seedEnvelope = dcOutput = dcInput = 0;
            dcPole = std::exp(-Tau * 25.f / sampleRate);
        }

        float feedback=.4f, sensitivity=1.f, shiftStep=0;
        bool independentShift=false;
        void configure(const float* values, const float* details, const float* radioSettings, const float* natureSettings, const float* extra, int sampleRate) noexcept {
            const int nextKind = static_cast<int>(std::clamp(values[0], 0.f, float(Remanence)));
            if (kind != nextKind) {
                if (kind >= RadioVoice::Pickup || nextKind >= RadioVoice::Pickup) {
                    switchFrom = lastSample;
                    switchTail = 1.f;
                }
                inPhase.fill(0);
                quadrature.fill(0);
                modeX.fill(0);
                modeY.fill(0);
                network.reset(); recoil=0;
                kind = nextKind;
            }
            targetLevel = values[1];
            drive = values[2];
            tune = values[3];
            tone = values[4];
            if (kind >= Divider) network.configure(kind,tune,extra,sampleRate);
            else if (kind >= RadioVoice::Pickup) {
                radio.configure(kind,tune,radioSettings,natureSettings);
                if(kind==RadioVoice::Pickup) radio.packetSettings(extra[PacketLength],int(extra[Word]),extra[Repeat]);
            }
            const float root = 185.f * std::exp2(tune * 2.35f);
            targetDelay = std::clamp(sampleRate / root, 2.f, static_cast<float>(History - 3));
            seedDecay = std::exp(-1.f / (sampleRate * (.017f + .053f * tone)));
            skew = (1.2f + std::abs(tune) * std::abs(tune) * 720.f) / sampleRate;
            feedback=.30f+tone*.25f; sensitivity=1.f;
            if (kind >= RadioVoice::Pickup) return;
            if(kind==2) {
                reflex=extra[Reflex]*360.f/sampleRate;
                recoilAttack=-std::expm1(-1.f/(sampleRate*.028f));
                recoilRelease=-std::expm1(-1.f/(sampleRate*(.012f+2.f*extra[Recover]*extra[Recover])));
            }
            material.fatigueGain=1.f+12.f*extra[Fatigue];
            material.recoveryRate=std::exp2(6.f*(extra[Recovery]-.5f));
            debris=2.f*extra[Debris]; crackGain=2.f-debris;
            independentShift=(kind==2 || kind==3) && details[ShiftFree]>.5f;
            if (independentShift) {
                const float dial=details[ShiftHz];
                skew=std::copysign(6000.f*std::expm1(std::abs(dial)*.022f)/std::expm1(6.6f),dial)/sampleRate;
                targetDelay=std::clamp(sampleRate*(.0001f+.030f*details[ShiftBody]*details[ShiftBody]),2.f,float(History-3));
                feedback=.94f*details[ShiftRegen];
            } else if(tune<0) skew=-skew;
            const bool independent=kind==1 && details[FissureFree]>.5f;
            constexpr std::array<float, 3> body{1.f, 2.37f, 5.41f};
            for (int i = 0; i < 3; ++i) {
                const float rotation = Tau * root * body[i] / sampleRate;
                const float decay=independent ? .001f*std::max(20.f,details[RingTime])/(1.f+.18f*i) : .052f + tone * .68f - .018f * i;
                const float damping = std::exp(-1.f / (sampleRate * decay));
                cosine[i] = damping * std::cos(rotation);
                sine[i] = damping * std::sin(rotation);
            }
            material.highDetail = .22f + .72f * tone;
            material.mass = .57f - .34f * tune;
            material.stiffness = .3f + .55f * drive;
            material.toughness = .27f + tone * .45f;
            material.consequence = .24f + .56f * drive;
            material.mode = tune > -.05f ? s3g::StructuralConsequence::PlateRupture : s3g::StructuralConsequence::HingeFall;
            if(independent) {
                material.mode=details[BodyType]>.5f ? s3g::StructuralConsequence::PlateRupture : s3g::StructuralConsequence::HingeFall;
                material.mass=.57f;
                material.stiffness=.12f+.83f*details[Hardness];
                material.highDetail=.08f+.88f*details[Hardness];
                sensitivity=.1f+1.9f*details[Sensitivity];
            }
        }

        void excite(bool fracture, float accent = 1.f) noexcept {
            if (kind>=Divider) { network.excite(fracture,accent); return; }
            if (kind >= RadioVoice::Pickup) radio.excite(fracture, accent);
            seedEnvelope = std::max(seedEnvelope, accent * (fracture ? .58f : .33f));
            if (!fracture) {
                modeX[0] += .32f * accent;
                return;
            }
            if (kind == 1) failure.excite(accent, true);
            modeX[0] += .66f * accent;
            modeX[1] -= .43f * accent;
        }

        float white() noexcept {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            return static_cast<float>(seed >> 8) * (1.f / 8388608.f) - 1.f;
        }

        // Four-stage phase splitter from s3g Feedback Shift.
        static float cascade(float input, std::array<float, 4>& state,
                             const std::array<float, 4>& coefficients) noexcept {
            for (size_t i = 0; i < state.size(); ++i) {
                const float output = coefficients[i] * input + state[i];
                state[i] = flush(input - coefficients[i] * output);
                input = output;
            }
            return input;
        }

        float process(float input, float smooth) noexcept {
            level += (targetLevel - level) * smooth;
            delay += (targetDelay - delay) * smooth;
            const int age = static_cast<int>(delay);
            const float blend = delay - age;
            float old = 0;
            if (valid > age) {
                const unsigned index = (write - age) & Mask;
                old = delayBuffer[index] + blend * (delayBuffer[(index - 1) & Mask] - delayBuffer[index]);
            }
            seedEnvelope = flush(seedEnvelope * seedDecay);
            const float noise = white();
            const float seedNoise = seedEnvelope * noise;
            const float pressure = std::min(1.f, (std::abs(input) * .85f + seedEnvelope)*sensitivity);
            float source = seedNoise + input + feedback * old;

            if (kind>=Divider) {
                source=network.process(input);
            } else if (kind >= RadioVoice::Pickup) {
                source = radio.process(input, noise) + .25f * feedback * old;
            } else if (kind == 1) {
                material.drive = std::min(1.f, .14f * drive * drive + pressure * (.45f + .5f * drive));
                material.motion = std::min(1.f, .1f + pressure * .8f);
                material.damage = std::min(1.f, drive * .64f + pressure * .35f);
                const auto crack = failure.process(material);
                const float impulse = .038f * saturate(source * .8f)
                        + .028f * (crack.snap + crack.rupture + crack.flex);
                float modal = 0;
                for (int i = 0; i < 3; ++i) {
                    const float x = cosine[i] * modeX[i] - sine[i] * modeY[i] + impulse * (1.f - i * .23f);
                    modeY[i] = flush(sine[i] * modeX[i] + cosine[i] * modeY[i]);
                    modeX[i] = flush(x);
                    modal += modeY[i] * (.47f - i * .10f);
                }
                source = .38f * source + modal + (.77f * crack.crack)*crackGain + (.62f * crack.snap)*crackGain
                        + .46f * crack.rupture + (.55f * crack.impact)*debris + (.38f * crack.fall)*debris;
            } else if (kind >= 2) {
                shiftStep=independentShift ? shiftStep+(skew-shiftStep)*smooth : skew;
                float bend=0;
                if(kind==2 && reflex>0) {
                    const float energy=std::min(1.f,std::abs(input)+.4f*std::abs(old));
                    recoil+=(energy>recoil?recoilAttack:recoilRelease)*(energy-recoil);
                    bend=std::copysign(reflex*recoil,skew);
                }
                phase = turn(phase + shiftStep + bend);
                const float sinePhase = std::sin(Tau * phase);
                if (kind == 2) {
                    constexpr std::array<float, 4> branchA{.161758f, .733029f, .945350f, .990598f};
                    constexpr std::array<float, 4> branchB{.479401f, .876218f, .976599f, .997500f};
                    const float a = cascade(source, inPhase, branchA);
                    const float b = cascade(trail, quadrature, branchB);
                    trail = source;
                    source = .37f * source + 1.02f * (a * std::cos(Tau * phase) - b * sinePhase);
                } else {
                    source *= .40f + 1.28f * sinePhase;
                }
            }

            low = flush(low + (.085f + .20f * tone) * (source - low));
            const float colored = low + (source - low) * (.27f + 1.11f * tone);
            const float shaped = saturate(colored * (.87f + 1.57f * drive));
            dcOutput = flush(shaped - dcInput + dcPole * dcOutput);
            dcInput = shaped;
            const float result = std::clamp(dcOutput, -1.f, 1.f);
            delayBuffer[write] = result;
            write = (write + 1) & Mask;
            valid = std::min(History, valid + 1);
            lastSample = result;
            if (switchTail > 0) {
                lastSample += (switchFrom - result) * switchTail;
                switchTail = std::max(0.f, switchTail - 3.f * smooth);
            }
            return lastSample;
        }
    };

    float filter(float input, float& memory) noexcept {
        memory = flush(memory + filterPole_ * (input - memory));
        return input + lowMix_ * (memory - input) - highMix_ * memory;
    }

    void applyPatch(const Patch& next) noexcept {
        const bool anySolo = std::any_of(next.begin() + Solo, next.begin() + Filter,
                                         [](float value) { return value >= .5f; });
        if (!configured_ || next[Cutoff] != patch_[Cutoff]) {
            const float hz = std::min(rate_ * .45f, 35.f * std::exp2(9.f * next[Cutoff]));
            targetPole_ = 1.f - std::exp(-Tau * hz / rate_);
        }
        sendsOpen_ = std::any_of(next.begin() + DelaySend, next.begin() + DelayMs,
                                [](float v) { return v > 0.f; });
        if (!configured_ || !std::equal(next.begin() + DelayMs, next.begin() + InsertOffset, patch_.begin() + DelayMs))
            sendFx_.settings(next[DelayMs], next[Feedback] * .01f, next[DelayReturn], next[DelayTone],
                             next[Crossfeed], next[VerbType] >= .5f, std::max(120.f, next[Decay]),
                             next[PreMs] * 100, next[VerbTone], next[VerbWidth], next[VerbReturn], !configured_);
        if (!configured_) {
            std::copy_n(next.begin() + DelaySend, Nodes, delaySends_.begin());
            std::copy_n(next.begin() + VerbSend, Nodes, verbSends_.begin());
        }
        targetLow_ = next[Filter] == 1.f ? next[Wet] : 0.f;
        targetHigh_ = next[Filter] == 2.f ? next[Wet] : 0.f;
        if (!configured_) {
            lowMix_ = targetLow_;
            highMix_ = targetHigh_;
            filterPole_ = targetPole_;
        }
        for (int dst = 0; dst < Nodes; ++dst) {
            const int node = NodeOffset + dst * NodeStride;
            targetPans_[dst] = nodePan(next, dst);
            if (!configured_) pans_[dst] = targetPans_[dst];
            const auto* values = next.data() + node;
            const auto* radioSettings = next.data() + radioControl(dst, 0);
            const auto* natureSettings = next.data() + natureControl(dst, 0);
            const auto* extra=next.data()+extraControl(dst,0);
            if (!configured_ || !std::equal(extra,extra+ExtraStride,patch_.data()+extraControl(dst,0))
                    || !std::equal(natureSettings, natureSettings + NatureStride, patch_.data() + natureControl(dst, 0))
                    || !std::equal(radioSettings, radioSettings + RadioStride, patch_.data() + radioControl(dst, 0))
                    || !std::equal(values, values + NodeStride, patch_.data() + node)
                    || !std::equal(next.data()+detail(dst,0),next.data()+detail(dst,Armed),patch_.data()+detail(dst,0))) {
                voices_[dst].configure(values, next.data()+detail(dst,0), radioSettings, natureSettings, extra, rate_);
                if (!configured_) voices_[dst].shiftStep=voices_[dst].skew;
            }
            for (int s=0; s<3; ++s) {
                const int slot=s==0 ? InsertOffset+dst*NodeInsert::Stride : BayOffset+(2*dst+s-1)*NodeInsert::Stride;
                const int fx=BayFx+(dst*3+s)*16;
                const int reactive=ReactiveSlots+4*(dst*3+s);
                int grain=GrainSlots+GrainStride*(dst*3+s);
                if (!configured_ || !std::equal(next.data()+grain,next.data()+grain+GrainStride,patch_.data()+grain)
                        || !std::equal(next.data()+reactive,next.data()+reactive+4,patch_.data()+reactive)
                        || !std::equal(next.data()+slot,next.data()+slot+NodeInsert::Stride,patch_.data()+slot)
                        || !std::equal(next.data()+fx,next.data()+fx+16,patch_.data()+fx))
                    bay_.set(dst,s,next.data()+slot,next.data()+fx,!configured_,next.data()+reactive,
                            next.data()+grain+(int(next[slot])==LiveGrains::Pulsar?8:0));
            }
            for(int j=0;j<4;j++) {
                const int id=BayWires+3*(dst*4+j);
                bay_.wire(dst*4+j,int(next[id]),next[id+1],next[id+2]>=.5f,!configured_);
            }
            const bool audible = next[Mute + dst] < .5f && (!anySolo || next[Solo + dst] >= .5f);
            voices_[dst].targetLevel = audible ? values[1] : 0.f;
        }
        bay_.updateTopology();
        const int touches = int(next[PuckTouch]);
        puckShape_ = PuckShape::make(rate_, next[PuckRate], next[PuckVoid], next[PuckEdge], next[PuckSpace], next[PuckGrain],
                                     next[PuckWindow], (touches & 1) ? next[PuckCutZ] : 0.f,
                                     (touches & 2) ? next[PuckSpliceZ] : 0.f, (touches & 4) ? next[PuckGrainZ] : 0.f);
        puckTargets_ = touches ? int(next[PuckMask]) : 0;
        if (!configured_ || !std::equal(next.begin()+BusInsert,next.begin()+PuckRate,patch_.begin()+BusInsert)
                || !std::equal(next.data()+ReactiveBus,next.data()+ReactiveSlots,patch_.data()+ReactiveBus)
                || !std::equal(next.begin()+WeaveReturn,next.end(),patch_.begin()+WeaveReturn)) {
            std::array<float,NodeInsert::Stride> slot{};
            std::copy_n(next.data()+BusInsert,slot.size(),slot.begin());
            slot[0]=std::clamp(slot[0],0.f,6.f);
            if(int(slot[0])==6) slot[0]=LiveGrains::Weave;
            else if(int(slot[0])==NodeInsert::ReactivePhase) slot[0]=BayModule::ReactivePhase;
            busInsert_.set(slot.data(),nullptr,!configured_,next.data()+ReactiveBus,next.data()+WeaveReturn);
        }
        if(!configured_ || patch_[React]!=next[React]) {
            blockPeaks_.fill(0); above_.fill(false); detector_.fill(0); edge_.fill(0);
        }
        if(next[BusReturn]!=0) busActive_=true;
        attack_= -std::expm1(-32000.f/(rate_*std::max(1.f,next[AttackMs])));
        release_= -std::expm1(-32000.f/(rate_*std::max(1.f,next[ReleaseMs])));
        configured_ = true;
        patch_ = next;
        updateMotion();
    }

    float routeValue(int route, bool modulation) const noexcept {
        const auto& fade = routeFades_[route];
        const float target = patch_[(modulation ? MotionOffset : 0) + route];
        if (renderFrame_ >= fade.end) return target;
        const float from = modulation ? fade.modulation : fade.gain;
        const float phase = static_cast<float>(renderFrame_ - fade.start) / (fade.end - fade.start);
        return from + phase * (target - from);
    }

    void observe() noexcept {
        const float threshold=.001f+.4f*patch_[Threshold]*patch_[Threshold];
        for(int n=0;n<Nodes;++n) {
            const float magnitude=blockPeaks_[n];
            blockPeaks_[n]=0;
            const float target=std::min(1.f,magnitude/threshold);
            detector_[n]+=(target-detector_[n])*(target>detector_[n]?attack_:release_);
            edge_[n]*=1.f-release_;
            if(!above_[n] && detector_[n]>=.85f) { above_[n]=true; edge_[n]=1; }
            if(detector_[n]<.55f) above_[n]=false;
        }
    }
    void updateMotion() noexcept {
        if (busActive_ && patch_[BusReturn]==0 &&
            std::all_of(busGains_.begin(),busGains_.end(),[](float gain){return std::abs(gain)<.00001f;})) {
            busActive_=false; busSignal_=0; busGains_.fill(0); busTaps_.fill(0);
            if(int(patch_[BusInsert])>=NodeInsert::ReactivePhase) busInsert_.reset();
        }
        if (patch_[BusReturn]!=0) busActive_=true;
        const int shape = static_cast<int>(patch_[Shape]);
        const int response = static_cast<int>(patch_[Response]);
        motionHz_ = (patch_[Fast] > .5f ? .25f : .03125f) * std::exp2(8.f * patch_[Rate]);
        masterLevel_ = patch_[Level] * patch_[Level] * 1.2f;
        targetRegen_ = .45f + 1.30f * patch_[Regen];
        for (int dst = 0; dst < Nodes; ++dst) {
            const int first = dst * Nodes;
            std::array<float, Nodes> bases{};
            float total = 0;
            for (int src = 0; src < Nodes; ++src) {
                bases[src] = routeValue(first + src, false);
                total += std::abs(bases[src]);
            }
            const float normalization = 1.f / std::max(1.f, total / 1.45f);
            for (int src = 0; src < Nodes; ++src) {
                const int index = first + src;
                const float base = bases[src];
                const float depth = patch_[Depth] * routeValue(index, true);
                float field = 1;
                if (base != 0 && depth != 0 && shape != 0) {
                    const float offset = static_cast<float>(dst - src) / Nodes;
                    if (shape == 1) field = s3g::matrixFlowPulse(turn(phase_ + offset));
                    else if (shape == 2) {
                        const float head = Nodes * turn(phase_ + src / static_cast<float>(Nodes));
                        field = .10f + .90f * s3g::matrixFlowRingWeight(Nodes, dst, head, 1.45f);
                    } else {
                        const float shift = s3g::matrixFlowHash01(src, dst, 1979);
                        field = s3g::matrixFlowPulse(turn(phase_ + shift + dst * .125f));
                    }
                }
                if (response == 1) {
                    const float floor = shape == 2 ? .10f : .15f;
                    field = std::clamp((field - floor) / (1.f - floor), 0.f, 1.f);
                } else if (response == 2) field = field >= .55f ? 1.f : 0.f;
                const float amount = (response == 1 ? 2.f : 1.f) * std::abs(depth);
                const float mod = 1.f - amount * (depth >= 0 ? 1.f - field : field);
                float reaction=1.f;
                switch(static_cast<int>(patch_[React])) {
                    case 1: reaction=detector_[src]; break;
                    case 2: reaction=1.f-detector_[dst]; break;
                    case 3: reaction=edge_[src]; break;
                }
                wanted_[index] = base * (shape == 0 ? 1.f : mod) * normalization
                        * (1.f-patch_[ReactDepth]*(1.f-reaction));
            }
        }
    }

    SendEffects sendFx_;
    InsertBay bay_;
    bool bayRunning_=false;
    std::array<FractureCell, Nodes> fracture_{};
    PuckShape puckShape_ = PuckShape::make(48000, 0, 0, 0, 0, 0);
    int puckTargets_ = 0;
    BayModule busInsert_;
    std::array<float,Nodes> busGains_{},busTaps_{},detector_{},edge_{},blockPeaks_{};
    std::array<bool,Nodes> above_{};
    bool busActive_=false;
    float busSignal_=0,attack_=0,release_=0;
    std::array<float, Nodes> delaySends_{}, verbSends_{};
    bool sendsOpen_ = false;
    float lastDryL_ = 0, lastDryR_ = 0;
    Patch patch_{};
    std::array<float, 2> filterMemory_{};
    float lowMix_ = 0, highMix_ = 0, filterPole_ = 1, targetLow_ = 0, targetHigh_ = 0, targetPole_ = 1;
    bool configured_ = false;
    float gateSlew_ = .01f;
    std::array<StereoPan, Nodes> pans_{}, targetPans_{};
    std::array<Voice, Nodes> voices_{};

    struct RouteFade { float gain = 0, modulation = 0; uint64_t start = 0, end = 0; };
    std::array<RouteFade, Routes> routeFades_{};
    // A live press and the newly published recording can reach the same audio sample.
    unsigned newEventNodes(unsigned mask, unsigned kind) noexcept {
        if (eventFrame_ != renderFrame_) {
            eventFrame_ = renderFrame_;
            eventMasks_.fill(0);
        }
        const unsigned fresh = mask & ~eventMasks_[kind];
        eventMasks_[kind] |= mask;
        return fresh;
    }
    static constexpr uint64_t Never = UINT64_MAX;
    struct Train {
        uint64_t next = Never;
        int gap = 0, remaining = 0;
        float drop = 0.f, accent = 1.f;
    };
    std::array<std::array<Train, Nodes>, 3> trains_{};
    uint64_t nextHit_ = Never;

    void performHit(int node, int kind, float accent) noexcept {
        voices_[node].excite(kind == 1, accent);
    }

    void playRepeats() noexcept {
        nextHit_ = Never;
        for (int kind = 0; kind < 3; ++kind) {
            for (int n = 0; n < Nodes; ++n) {
                auto& train = trains_[kind][n];
                if (train.next == renderFrame_) {
                    train.accent -= train.drop;
                    performHit(n, kind, train.accent);
                    train.next = --train.remaining ? renderFrame_ + train.gap : Never;
                }
                nextHit_ = std::min(nextHit_, train.next);
            }
        }
    }

    struct RelayPath {
        uint64_t next=Never;
        int node=0;
        unsigned visited=0;
        int left=0, ms=0, delay=0;
    };
    std::array<RelayCell,Nodes> relay_{};
    std::array<RelayPath,Nodes> paths_{};
    std::array<uint64_t,Nodes> lightUntil_{};
    std::array<int,Nodes> lightMs_{};
    uint64_t nextRelay_=Never;
    unsigned startedRelay_=0;

    void fireRelay(int node, int ms, bool direct) noexcept {
        auto response=RelayCell::Response(int(std::clamp(patch_[RelayMode+node],0.f,3.f)));
        relay_[node].strike(response, rate_*ms/1000, direct, patch_[RelayHold+node]>=.5f);
        lightMs_[node]=direct ? ms : -ms;
        lightUntil_[node]=renderFrame_+rate_*std::max(ms,100)/1000;
    }
    int relayInterval() const noexcept {
        return std::max(1, rate_*int(std::clamp(patch_[RelayDelay],8.f,240.f))/1000);
    }

    int strongestWire(int source, unsigned excluded) const noexcept {
        int target=-1;
        float strongest=0;
        for (int dst=0; dst<Nodes; ++dst) {
            if (dst==source || (excluded & (1u<<dst))) continue;
            const float strength=std::abs(patch_[dst*Nodes+source]);
            if (strength>strongest) { strongest=strength; target=dst; }
        }
        return target;
    }

    void advanceRelay(int origin) noexcept {
        auto& path=paths_[origin];
        path.next=Never;
        const bool held=patch_[RelayHold+origin]>=.5f;
        if ((!held && path.left==0) || patch_[RelayHops]<.5f) return;

        int target=strongestWire(path.node,path.visited);
        if (held && target<0) {
            // A return wire closes the circuit. At an open end, the finger
            // launches a fresh pass from the origin on this same hop clock.
            target=strongestWire(path.node,0);
            if (target<0 && path.node!=origin && strongestWire(origin,0)>=0) target=origin;
            path.visited=0;
            path.left=0;
        }
        if (target<0) return;
        fireRelay(target,path.ms,false);
        path.visited |= 1u<<target;
        path.node=target;
        if (path.left>0) --path.left;
        if (held) path.delay=relayInterval();
        if (held || path.left>0) path.next=renderFrame_+path.delay;
    }

    void travel() noexcept {
        nextRelay_=Never;
        for (int origin=0; origin<Nodes; ++origin) {
            if (paths_[origin].next==renderFrame_) advanceRelay(origin);
            nextRelay_=std::min(nextRelay_,paths_[origin].next);
        }
    }

    std::array<unsigned, 4> eventMasks_{};
    uint64_t renderFrame_ = 0, eventFrame_ = 0;
    std::array<float, Nodes> returns_{}, next_{}, peak_{};
    std::array<float, Routes> gains_{}, wanted_{};
    int rate_ = 48000, motionCounter_ = 0;
    float phase_ = 0, motionHz_ = .25f, smooth_ = .001f, energySlew_ = .001f, dc_ = .997f;
    float runGain_ = 0, regeneration_ = .8f, targetRegen_ = .8f, outputLevel_ = 0, masterLevel_ = .17f;
    float masterPeak_ = 0, leftDc_ = 0, rightDc_ = 0, previousL_ = 0, previousR_ = 0, limiter_ = 1;
};

} // namespace fizr
