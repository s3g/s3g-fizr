#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// Port of s3g ROUT RoutReverb. See assets/licenses/Thru-Reverb-LICENSE.txt.
namespace fizr {
class RoutReverb {
    static constexpr float DIFFUSION = .72f;
    static constexpr int PLATE_TIMES[] = {142, 107, 379, 277, 672, 4453, 1800, 3720, 908, 4217, 2656, 3163};
    static constexpr float ROOM_TIMES[] = {.0199f, .0277f, .0353f, .0437f};
    static constexpr int LEFT_LINES[] = {9, 9, 10, 11, 5, 6, 7}, RIGHT_LINES[] = {5, 5, 6, 7, 9, 10, 11};
    static constexpr int LEFT_TAPS[] = {266, 2974, -1913, 1996, -1990, -187, -1066};
    static constexpr int RIGHT_TAPS[] = {353, 3627, -1228, 2673, -2111, -335, -121};

    struct Line {
        float length = 0;
        std::vector<float> data;
        int cursor = 0, valid = 0;

        void prepare(float frames, int margin) {
            length = frames;
            data.assign(static_cast<int>(std::ceil(frames)) + margin + 2, 0.f);
            reset();
        }

        void reset() { cursor = valid = 0; }

        float tap(int lag) const {
            if (lag < 1 || lag > valid) return 0;
            int index = cursor - lag;
            return data[index < 0 ? index + static_cast<int>(data.size()) : index];
        }

        float read(float lag) const {
            int whole = (int) lag;
            float first = tap(whole);
            return first + (tap(whole + 1) - first) * (lag - whole);
        }

        void push(float value) {
            data[cursor] = std::abs(value) < 1e-20f ? 0 : value;
            if (++cursor == static_cast<int>(data.size())) cursor = 0;
            if (valid < static_cast<int>(data.size()) - 1) valid++;
        }

        float delay(float input) {
            float value = read(length);
            push(input);
            return value;
        }

        float allpass(float input, float coefficient, float modulation) {
            float value = read(length + modulation) - coefficient * input;
            push(input + coefficient * value);
            return value;
        }
    };

    std::array<Line, 12> plate;
    std::array<Line, 4> room;
    std::array<Line, 2> pre;
    std::array<int, 7> leftTaps{}, rightTaps{};
    std::array<float, 4> low{}, roomGain{}, roomFeedback{}, roomTarget{};
    int rate = 0, fadeFrames = 1;
    float slew = 0, dcCoefficient = 0, sinDelta = 0, cosDelta = 1, modulationDepth = 0;
    float sin = 0, cos = 1, tankL = 0, tankR = 0, bandwidth = 0, dcL = 0, dcR = 0;
    float damping = 0, feedback = 0, dampingTarget = 0, feedbackTarget = 0, width = 1;
    int quietFrames = 0, remaining = 0, algorithm = 1, requested = 1, algorithmFade = 0;
    int preFrames = 0, nextPreFrames = 0, oldPreFrames = 0, preFade = 0;

public:
    float left = 0, right = 0;

    void reset() noexcept {
        resetNetwork();
        for (auto& line : pre) line.reset();
        dcL = dcR = left = right = 0;
        remaining = algorithmFade = preFade = 0;
        algorithm = requested;
        preFrames = nextPreFrames;
    }

    void prepare(int sampleRate) {
        rate = sampleRate;
        float scale = rate / 29761.f;
        int margin = (int) std::ceil(16.f * rate / 44100);
        for (int i = 0; i < static_cast<int>(plate.size()); i++) plate[i].prepare(PLATE_TIMES[i] * scale, margin);
        for (int i = 0; i < static_cast<int>(room.size()); i++) room[i].prepare(ROOM_TIMES[i] * rate, 4);
        for (int i = 0; i < static_cast<int>(pre.size()); i++) pre[i].prepare(.1f * rate + 1, 2);
        for (int i = 0; i < static_cast<int>(leftTaps.size()); i++) {
            leftTaps[i] = (int) (std::abs(LEFT_TAPS[i]) * scale);
            rightTaps[i] = (int) (std::abs(RIGHT_TAPS[i]) * scale);
        }
        slew = coefficient(rate, 200);
        dcCoefficient = coefficient(rate, (float) (6.283185307179586 * 20));
        fadeFrames = std::max(1, rate / 50);
        double angle = 6.283185307179586 * .31 / rate;
        sinDelta = (float) std::sin(angle);
        cosDelta = (float) std::cos(angle);
        modulationDepth = .96f * rate / 44100;
        reset();
    }

    void configure(int type, float ms, float preMs, float tone, float stereoWidth) {
        requested = type;
        nextPreFrames = std::lround(preMs * rate * .001f);
        dampingTarget = coefficient(rate, (float) (6.283185307179586 * (600 + 135 * tone)));
        feedbackTarget = (float) std::pow(.001, 181.4 / ms);
        for (int i = 0; i < static_cast<int>(room.size()); i++) {
            roomTarget[i] = (float) std::pow(.001, room[i].length * 1000 / (rate * ms));
        }
        width = stereoWidth * .01f;
        // Guard the pre-delay and tank transit time, even across quiet gaps.
        // DECAY sets tank feedback; the measured tail determines when to stop.
        quietFrames = rate * 3 / 4;
        if (remaining == 0) {
            algorithm = requested;
            preFrames = nextPreFrames;
            damping = dampingTarget;
            feedback = feedbackTarget;
            roomGain = roomTarget;
        } else if (algorithm != requested && algorithmFade == 0) algorithmFade = -fadeFrames;
    }

    bool ringing() const noexcept { return remaining > 0; }

    void process(float inputL, float inputR) noexcept {
        if (std::abs(inputL) + std::abs(inputR) > 1e-9f) remaining = quietFrames;
        if (remaining == 0) { left = right = 0; return; }

        damping += slew * (dampingTarget - damping);
        feedback += slew * (feedbackTarget - feedback);
        float phase = 1;
        if (algorithmFade < 0) {
            phase = -algorithmFade / (float) fadeFrames;
            if (++algorithmFade == 0) {
                algorithm = requested;
                resetNetwork();
                algorithmFade = fadeFrames;
            }
        } else if (algorithmFade > 0) {
            phase = 1 - algorithmFade / (float) fadeFrames;
            if (--algorithmFade == 0 && requested != algorithm) algorithmFade = -fadeFrames;
        }
        dcL += dcCoefficient * (inputL - dcL);
        dcR += dcCoefficient * (inputR - dcR);
        inputL -= dcL;
        inputR -= dcR;
        if (preFade == 0 && preFrames != nextPreFrames) {
            oldPreFrames = preFrames;
            preFrames = nextPreFrames;
            preFade = fadeFrames;
        }
        float a = preFrames == 0 ? inputL : pre[0].tap(preFrames);
        float b = preFrames == 0 ? inputR : pre[1].tap(preFrames);
        if (preFade > 0) {
            float fade = preFade-- / (float) fadeFrames;
            a += ((oldPreFrames == 0 ? inputL : pre[0].tap(oldPreFrames)) - a) * fade;
            b += ((oldPreFrames == 0 ? inputR : pre[1].tap(oldPreFrames)) - b) * fade;
        }
        pre[0].push(inputL);
        pre[1].push(inputR);
        if (algorithm == 0) renderPlate(a, b);
        else renderRoom(a, b);
        float mid = .5f * (left + right), side = .5f * width * (left - right);
        left = phase * (mid + side);
        right = phase * (mid - side);
        float nextCos = cos * cosDelta - sin * sinDelta;
        sin = sin * cosDelta + cos * sinDelta;
        cos = nextCos;
        if (std::max(std::abs(left), std::abs(right)) > 1.e-6f) remaining = quietFrames;
        if (--remaining == 0) {
            resetNetwork();
            for (auto& line : pre) line.reset();
            dcL = dcR = 0;
            algorithm = requested;
            algorithmFade = preFade = 0;
        }
    }

    private:
    void resetNetwork() {
        for (auto& line : plate) line.reset();
        for (auto& line : room) line.reset();
        low.fill(0);
        tankL = tankR = bandwidth = 0;
        sin = 0;
        cos = 1;
    }

    void renderPlate(float leftIn, float rightIn) {
        float mid = .5f * (leftIn + rightIn), side = .5f * (leftIn - rightIn);
        bandwidth += .75f * (mid - bandwidth);
        float diffused = bandwidth;
        for (int i = 0; i < 4; i++) {
            diffused = plate[i].allpass(diffused, (i < 2 ? .75f : .625f) * DIFFUSION, 0);
        }
        float a = plate[4].allpass(.5f * (diffused + side) + tankR * feedback,
                -.7f * DIFFUSION, modulationDepth * sin);
        float b = plate[8].allpass(.5f * (diffused - side) + tankL * feedback,
                -.7f * DIFFUSION, modulationDepth * cos);
        low[0] += damping * (plate[5].delay(a) - low[0]);
        low[1] += damping * (plate[9].delay(b) - low[1]);
        tankL = plate[7].delay(plate[6].allpass(low[0] * feedback, .5f * DIFFUSION, 0));
        tankR = plate[11].delay(plate[10].allpass(low[1] * feedback, .5f * DIFFUSION, 0));
        left = .6f * plateOutput(LEFT_LINES, LEFT_TAPS, leftTaps);
        right = .6f * plateOutput(RIGHT_LINES, RIGHT_TAPS, rightTaps);
    }

    float plateOutput(const int (&lines)[7], const int (&offsets)[7], const std::array<int, 7>& taps) const {
        float sum = 0;
        for (int i = 0; i < 7; i++) {
            float tap = plate[lines[i]].tap(taps[i]);
            sum += offsets[i] < 0 ? -tap : tap;
        }
        return sum;
    }

    void renderRoom(float leftIn, float rightIn) {
        for (int i = 0; i < static_cast<int>(room.size()); i++) {
            float delayed = room[i].read(room[i].length + .084f * ((i & 1) == 0 ? cos : sin));
            low[i] += damping * (delayed - low[i]);
            roomGain[i] += slew * (roomTarget[i] - roomGain[i]);
            roomFeedback[i] = low[i] * roomGain[i];
        }
        float a = roomFeedback[0], b = roomFeedback[1], c = roomFeedback[2], d = roomFeedback[3];
        float l = plate[2].allpass(plate[0].allpass(.5f * leftIn, .7f * DIFFUSION, 0), .5f * DIFFUSION, 0);
        float r = plate[3].allpass(plate[1].allpass(.5f * rightIn, .7f * DIFFUSION, 0), .5f * DIFFUSION, 0);
        room[0].push(.5f * (a + b + c + d) + l);
        room[1].push(.5f * (a - b + c - d) + r);
        room[2].push(.5f * (a + b - c - d) - l);
        room[3].push(.5f * (a - b - c + d) - r);
        left = .5f * (a + b - c);
        right = .5f * (a - b + d);
    }

    static float coefficient(int rate, float speed) {
        return (float) -std::expm1(-speed / rate);
    }
};
} // namespace fizr
