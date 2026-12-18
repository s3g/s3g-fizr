#pragma once

#include "fizr_send_fx.h"
#include "fizr_node_insert.h"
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
inline constexpr int InsertOffset = VerbWidth + 1, Parameters = InsertOffset + Nodes * NodeInsert::Stride;
inline constexpr int MeterOffset = Routes + 1, AudioMeters = MeterOffset + Nodes, Readout = AudioMeters + 2;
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

class Engine {
public:
    void prepare(int rate) noexcept {
        rate_ = rate;
        smooth_ = 1.f - std::exp(-1.f / (rate * .012f));
        gateSlew_ = 1.f - std::exp(-1.f / (rate * .002f));
        energySlew_ = 1.f - std::exp(-1.f / (rate * .050f));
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

    void reseed() noexcept { strike(0xffu, false); }

    void strike(unsigned mask, bool fracture) noexcept {
        for (int i = 0; i < Nodes; ++i) {
            if ((mask & (1u << i)) != 0) voices_[i].excite(fracture);
        }
    }

    void resetSignal() noexcept {
        routeFades_.fill({});
        renderFrame_ = 0;
        sendFx_.reset();
        lastDryL_ = lastDryR_ = 0;
        filterMemory_.fill(0);
        returns_.fill(0);
        peak_.fill(0);
        masterPeak_ = runGain_ = leftDc_ = rightDc_ = previousL_ = previousR_ = 0;
        for (int i = 0; i < Nodes; ++i) {
            voices_[i].reset(rate_, i);
            inserts_[i].reset(rate_);
        }
    }

    bool pendingAudio() const noexcept { return runGain_ >= .000025f || sendFx_.ringing(); }

    void render(float* output, int frames, bool running, WireScope* scope = nullptr) noexcept {
        const float targetRun = running ? 1.f : 0.f;
        const bool filterActive = targetLow_ > 0 || targetHigh_ > 0 || lowMix_ > .000001f || highMix_ > .000001f;
        if (!filterActive) lowMix_ = highMix_ = 0.f;
        for (int frame = 0; frame < frames; ++frame) {
            runGain_ += (targetRun - runGain_) * smooth_;
            if (!running && !pendingAudio()) {
                masterPeak_ = 0;
                std::fill_n(output + frame * 2, (frames - frame) * 2, 0.f);
                return;
            }
            float left = 0, right = 0, dl = 0, dr = 0, vl = 0, vr = 0;
            const bool processSends = (running && sendsOpen_) || sendFx_.ringing();
            if (running) {
                ++renderFrame_;
                if (--motionCounter_ <= 0) {
                    motionCounter_ = 32;
                    if (patch_[Hold] < .5f) phase_ = turn(phase_ + 32.f * motionHz_ / rate_);
                    updateMotion();
                }
                regeneration_ += (targetRegen_ - regeneration_) * smooth_;
                const float routeSlew = patch_[Response] == 2.f && patch_[Shape] != 0.f ? gateSlew_ : smooth_;
                for (int dst = 0; dst < Nodes; ++dst) {
                    float input = 0;
                    for (int src = 0; src < Nodes; ++src) {
                        const int index = dst * Nodes + src;
                        gains_[index] += (wanted_[index] - gains_[index]) * routeSlew;
                        input += gains_[index] * returns_[src];
                    }
                    auto& voice = voices_[dst];
                    const float guard = 1.f / (1.f + voice.envelope * .72f);
                    const float dry = voice.process(input * regeneration_ * guard, smooth_);
                    const float node = inserts_[dst].process(dry);
                    voice.envelope += (std::abs(node) - voice.envelope) * energySlew_;
                    next_[dst] = node;
                    const float heard = node * voice.level * .48f;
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
                returns_ = next_;
                lastDryL_ = left;
                lastDryR_ = right;
            }
            left = lastDryL_ * runGain_;
            right = lastDryR_ * runGain_;
            if (processSends) sendFx_.process(dl * runGain_, dr * runGain_, vl * runGain_, vr * runGain_, left, right);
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
        data[AudioMeters] = masterPeak_;
        data[AudioMeters + 1] = limiter_;
        return data;
    }

private:
    struct Voice {
        static constexpr int History = 2048, Mask = History - 1;
        std::array<float, History> delayBuffer{};
        std::array<float, 4> inPhase{}, quadrature{};
        std::array<float, 3> modeX{}, modeY{}, cosine{}, sine{};
        s3g::StructuralFailureModel failure;
        s3g::StructuralFailureParams material;
        uint32_t seed = 1;
        int write = 0, valid = 0, kind = 0;
        float level = 0, targetLevel = 0, drive = .5f, tune = 0, tone = .5f;
        float delay = 100, targetDelay = 100, seedEnvelope = 0, seedDecay = .999f;
        float phase = 0, low = 0, envelope = 0, skew = .001f, trail = 0;
        float dcPole = .995f, dcOutput = 0, dcInput = 0;

        void reset(int sampleRate, int node) noexcept {
            seed = 0x6247eaf3u ^ (0x9e3779b9u * (node + 1u));
            failure.prepare(sampleRate, seed);
            inPhase.fill(0);
            quadrature.fill(0);
            modeX.fill(0);
            modeY.fill(0);
            write = valid = 0;
            phase = low = envelope = trail = seedEnvelope = dcOutput = dcInput = 0;
            dcPole = std::exp(-Tau * 25.f / sampleRate);
        }

        void configure(const float* values, int sampleRate) noexcept {
            const int nextKind = static_cast<int>(values[0]);
            if (kind != nextKind) {
                inPhase.fill(0);
                quadrature.fill(0);
                modeX.fill(0);
                modeY.fill(0);
                kind = nextKind;
            }
            targetLevel = values[1];
            drive = values[2];
            tune = values[3];
            tone = values[4];
            const float root = 185.f * std::exp2(tune * 2.35f);
            targetDelay = std::clamp(sampleRate / root, 2.f, static_cast<float>(History - 3));
            seedDecay = std::exp(-1.f / (sampleRate * (.017f + .053f * tone)));
            skew = (1.2f + std::abs(tune) * std::abs(tune) * 720.f) / sampleRate;
            constexpr std::array<float, 3> body{1.f, 2.37f, 5.41f};
            for (int i = 0; i < 3; ++i) {
                const float rotation = Tau * root * body[i] / sampleRate;
                const float damping = std::exp(-1.f / (sampleRate * (.052f + tone * .68f - .018f * i)));
                cosine[i] = damping * std::cos(rotation);
                sine[i] = damping * std::sin(rotation);
            }
            material.highDetail = .22f + .72f * tone;
            material.mass = .57f - .34f * tune;
            material.stiffness = .3f + .55f * drive;
            material.toughness = .27f + tone * .45f;
            material.consequence = .24f + .56f * drive;
            material.mode = tune > -.05f ? s3g::StructuralConsequence::PlateRupture : s3g::StructuralConsequence::HingeFall;
        }

        void excite(bool fracture) noexcept {
            seedEnvelope = std::max(seedEnvelope, fracture ? .58f : .33f);
            if (!fracture) {
                modeX[0] += .32f;
                return;
            }
            if (kind == 1) failure.excite(1, true);
            modeX[0] += .66f;
            modeX[1] -= .43f;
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
            const float seedNoise = seedEnvelope * white();
            const float pressure = std::min(1.f, std::abs(input) * .85f + seedEnvelope);
            float source = seedNoise + input + (.30f + tone * .25f) * old;

            if (kind == 1) {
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
                source = .38f * source + modal + .77f * crack.crack + .62f * crack.snap
                        + .46f * crack.rupture + .55f * crack.impact + .38f * crack.fall;
            } else if (kind >= 2) {
                phase = turn(phase + (tune < 0 ? -skew : skew));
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
            return result;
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
            if (!configured_ || !std::equal(values, values + NodeStride, patch_.data() + node)) {
                voices_[dst].configure(values, rate_);
            }
            const int slot = InsertOffset + dst * NodeInsert::Stride;
            if (!configured_ || !std::equal(next.data() + slot, next.data() + slot + NodeInsert::Stride, patch_.data() + slot))
                inserts_[dst].set(next.data() + slot, !configured_);
            const bool audible = next[Mute + dst] < .5f && (!anySolo || next[Solo + dst] >= .5f);
            voices_[dst].targetLevel = audible ? values[1] : 0.f;
        }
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

    void updateMotion() noexcept {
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
                wanted_[index] = base * (shape == 0 ? 1.f : mod) * normalization;
            }
        }
    }

    SendEffects sendFx_;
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
    std::array<NodeInsert, Nodes> inserts_{};
    struct RouteFade { float gain = 0, modulation = 0; uint64_t start = 0, end = 0; };
    std::array<RouteFade, Routes> routeFades_{};
    uint64_t renderFrame_ = 0;
    std::array<float, Nodes> returns_{}, next_{}, peak_{};
    std::array<float, Routes> gains_{}, wanted_{};
    int rate_ = 48000, motionCounter_ = 0;
    float phase_ = 0, motionHz_ = .25f, smooth_ = .001f, energySlew_ = .001f, dc_ = .997f;
    float runGain_ = 0, regeneration_ = .8f, targetRegen_ = .8f, outputLevel_ = 0, masterLevel_ = .17f;
    float masterPeak_ = 0, leftDc_ = 0, rightDc_ = 0, previousL_ = 0, previousR_ = 0, limiter_ = 1;
};

} // namespace fizr
