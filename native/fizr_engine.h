#pragma once

#include "s3g/s3g_matrix_flow_shapes.h"
#include "s3g/s3g_structural_failure.h"

#include <array>
#include <cmath>
#include <cstdint>

namespace fizr {

inline constexpr int Nodes = 8, Routes = Nodes * Nodes;
inline constexpr int MotionOffset = Routes, NodeOffset = Routes * 2, NodeStride = 5;
inline constexpr int GlobalOffset = NodeOffset + Nodes * NodeStride;
inline constexpr int Level = GlobalOffset, Regen = Level + 1, Depth = Level + 2, Rate = Level + 3;
inline constexpr int Shape = Level + 4, Hold = Level + 5, Parameters = Level + 6;
inline constexpr int MeterOffset = Routes + 1, AudioMeters = MeterOffset + Nodes, Readout = AudioMeters + 2;
inline constexpr float Tau = 6.28318530718f;
using Patch = std::array<float, Parameters>;

inline float saturate(float input) noexcept { return input / (1.f + std::abs(input)); }
inline float flush(float input) noexcept { return std::abs(input) < 1.e-17f ? 0.f : input; }
inline float turn(float phase) noexcept { return phase - std::floor(phase); }

class Engine {
public:
    void prepare(int rate) noexcept {
        rate_ = rate;
        smooth_ = 1.f - std::exp(-1.f / (rate * .012f));
        energySlew_ = 1.f - std::exp(-1.f / (rate * .050f));
        dc_ = std::exp(-Tau * 22.f / rate);
        phase_ = 0;
        gains_.fill(0);
        outputLevel_ = 0;
        limiter_ = 1;
        resetSignal();
        motionCounter_ = 0;
    }

    void setPatch(const Patch& patch) noexcept {
        patch_ = patch;
        for (int dst = 0; dst < Nodes; ++dst) {
            const int first = dst * Nodes;
            float total = 0;
            for (int src = 0; src < Nodes; ++src) total += std::abs(patch_[first + src]);
            normalization_[dst] = 1.f / std::max(1.f, total / 1.45f);
            const auto* controls = patch_.data() + NodeOffset + dst * NodeStride;
            voices_[dst].configure(controls, rate_);
        }
        updateMotion();
    }

    void reseed() noexcept { strike(0xffu, false); }

    void strike(unsigned mask, bool fracture) noexcept {
        for (int i = 0; i < Nodes; ++i) {
            if ((mask & (1u << i)) != 0) voices_[i].excite(fracture);
        }
    }

    void resetSignal() noexcept {
        returns_.fill(0);
        peak_.fill(0);
        masterPeak_ = runGain_ = leftDc_ = rightDc_ = previousL_ = previousR_ = 0;
        for (int i = 0; i < Nodes; ++i) voices_[i].reset(rate_, i);
    }

    void render(float* output, int frames, bool running) noexcept {
        const float targetRun = running ? 1.f : 0.f;
        for (int frame = 0; frame < frames; ++frame) {
            runGain_ += (targetRun - runGain_) * smooth_;
            if (!running && runGain_ < .000025f) {
                std::fill_n(output + frame * 2, (frames - frame) * 2, 0.f);
                return;
            }
            if (--motionCounter_ <= 0) {
                motionCounter_ = 32;
                if (patch_[Hold] < .5f) phase_ = turn(phase_ + 32.f * motionHz_ / rate_);
                updateMotion();
            }
            regeneration_ += (targetRegen_ - regeneration_) * smooth_;
            float left = 0, right = 0;
            for (int dst = 0; dst < Nodes; ++dst) {
                float input = 0;
                for (int src = 0; src < Nodes; ++src) {
                    const int index = dst * Nodes + src;
                    gains_[index] += (wanted_[index] - gains_[index]) * smooth_;
                    input += gains_[index] * returns_[src];
                }
                auto& voice = voices_[dst];
                const float guard = 1.f / (1.f + voice.envelope * .72f);
                const float node = voice.process(input * regeneration_ * guard, smooth_, energySlew_);
                next_[dst] = node;
                const float heard = node * voice.level * .48f;
                const float rightWeight = .22f + .56f * dst / (Nodes - 1);
                left += heard * (1.f - rightWeight);
                right += heard * rightWeight;
                peak_[dst] = std::max(std::abs(heard), peak_[dst] * .9997f);
            }
            returns_ = next_;
            const float dcL = left - previousL_ + dc_ * leftDc_;
            const float dcR = right - previousR_ + dc_ * rightDc_;
            leftDc_ = flush(dcL);
            rightDc_ = flush(dcR);
            previousL_ = left;
            previousR_ = right;
            outputLevel_ += (masterLevel_ - outputLevel_) * smooth_;
            const float l = outputLevel_ * runGain_ * leftDc_;
            const float r = outputLevel_ * runGain_ * rightDc_;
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
        data[AudioMeters] = runGain_ * masterPeak_;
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
        int rate = 48000, write = 0, valid = 0, kind = 0, notch = 0;
        float level = 0, targetLevel = 0, drive = .5f, tune = 0, tone = .5f;
        float delay = 100, targetDelay = 100, seedEnvelope = 0, seedDecay = .999f;
        float phase = 0, low = 0, envelope = 0, skew = .001f, trail = 0;
        float dcPole = .995f, dcOutput = 0, dcInput = 0;

        void reset(int sampleRate, int node) noexcept {
            rate = sampleRate;
            seed = 0x6247eaf3u ^ (0x9e3779b9u * (node + 1u));
            failure.prepare(rate, seed);
            inPhase.fill(0);
            quadrature.fill(0);
            modeX.fill(0);
            modeY.fill(0);
            write = valid = notch = 0;
            phase = low = envelope = trail = seedEnvelope = dcOutput = dcInput = 0;
            dcPole = std::exp(-Tau * 25.f / rate);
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
            notch = rate * 25 / 1000;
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

        float process(float input, float smooth, float energySlew) noexcept {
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
            float result = saturate(colored * (.87f + 1.57f * drive));
            if (notch > 0) {
                const float t = 1.f - notch-- / (rate * .025f);
                result *= 1.f - .88f * 4.f * t * (1.f - t);
            }
            dcOutput = flush(result - dcInput + dcPole * dcOutput);
            dcInput = result;
            result = std::clamp(dcOutput, -1.f, 1.f);
            delayBuffer[write] = result;
            write = (write + 1) & Mask;
            valid = std::min(History, valid + 1);
            envelope += (std::abs(result) - envelope) * energySlew;
            return result;
        }
    };

    void updateMotion() noexcept {
        const int shape = static_cast<int>(patch_[Shape]);
        motionHz_ = .03125f * std::exp2(8.f * patch_[Rate]);
        masterLevel_ = patch_[Level] * patch_[Level] * 1.2f;
        targetRegen_ = .45f + 1.30f * patch_[Regen];
        for (int dst = 0; dst < Nodes; ++dst) {
            for (int src = 0; src < Nodes; ++src) {
                const int index = dst * Nodes + src;
                const float base = patch_[index];
                const float depth = patch_[Depth] * patch_[MotionOffset + index];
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
                const float mod = 1.f - std::abs(depth) * (depth >= 0 ? 1.f - field : field);
                wanted_[index] = base * (shape == 0 ? 1.f : mod) * normalization_[dst];
            }
        }
    }

    Patch patch_{};
    std::array<Voice, Nodes> voices_{};
    std::array<float, Nodes> normalization_{}, returns_{}, next_{}, peak_{};
    std::array<float, Routes> gains_{}, wanted_{};
    int rate_ = 48000, motionCounter_ = 0;
    float phase_ = 0, motionHz_ = .25f, smooth_ = .001f, energySlew_ = .001f, dc_ = .997f;
    float runGain_ = 0, regeneration_ = .8f, targetRegen_ = .8f, outputLevel_ = 0, masterLevel_ = .17f;
    float masterPeak_ = 0, leftDc_ = 0, rightDc_ = 0, previousL_ = 0, previousR_ = 0, limiter_ = 1;
};

} // namespace fizr
