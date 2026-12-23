#pragma once

#include <algorithm>
#include <vector>

namespace fizr {

// A node keeps listening while its captured fragment plays. Copy one sample per
// frame into the frozen window so a long hit never copies a buffer in the callback.
class RelayCell {
public:
    enum Response { Gap, Catch, Fold, Pass };

    void prepare(int rate) {
        int capacity = 1;
        const int longest = rate * 240 / 1000;
        while (capacity <= 2 * longest + 2) capacity *= 2;
        history_.resize(capacity);
        frozen_.resize(longest + 1);
        mask_ = capacity - 1;
        fadeFrames_ = std::max(1, rate / 500);
        reset();
    }

    void reset() noexcept {
        write_ = valid_ = copied_ = length_ = phase_ = remaining_ = blend_ = 0;
        pendingLength_ = 0;
        direct_ = false;
    }

    void release() noexcept { remaining_ = pendingLength_ = 0; direct_ = false; }

    void strike(Response response, int frames, bool direct, bool held) noexcept {
        if (!direct && held && (direct_ || (pendingLength_ && pendingDirect_))) return;
        pendingResponse_ = response;
        pendingLength_ = std::max(1, frames);
        pendingDirect_ = direct;
    }

    float process(float input, bool held) noexcept {
        if (pendingLength_ && blend_ == 0) {
            response_ = pendingResponse_;
            direct_ = pendingDirect_;
            length_ = std::min(pendingLength_, valid_);
            remaining_ = response_ == Pass ? 0 : pendingLength_ * (response_ == Gap ? 1 : 2);
            if (response_ != Gap && length_ < 2) remaining_ = 0;
            origin_ = (write_ - length_) & mask_;
            phase_ = copied_ = 0;
            overlap_ = std::min(fadeFrames_, length_ / 4);
            pendingLength_ = 0;
        }
        history_[write_] = input;
        write_ = (write_ + 1) & mask_;
        valid_ = std::min(valid_ + 1, int(frozen_.size()) - 1);
        const bool engaged = !pendingLength_ && remaining_ > 0;
        if (engaged) {
            blend_ = std::min(blend_ + 1, fadeFrames_);
            if (remaining_ > 1 || !(direct_ && held)) --remaining_;
        } else if (blend_) --blend_;
        if (!blend_) { direct_ = false; return input; }

        float wet = 0;
        if (response_ != Gap && response_ != Pass && length_ >= 2) {
            if (copied_ < length_) {
                frozen_[copied_] = history_[(origin_ + copied_) & mask_];
                ++copied_;
            }
            wet = sample(phase_);
            if (overlap_ && phase_ >= length_ - overlap_) {
                int seam = phase_ - (length_ - overlap_);
                wet += (sample(seam) - wet) * float(seam + 1) / overlap_;
            }
            if (++phase_ >= length_) phase_ = overlap_;
        }
        return input + (wet - input) * (float(blend_) / fadeFrames_);
    }

private:
    float sample(int phase) const noexcept {
        int index = response_ == Fold ? length_ - 1 - phase : phase;
        return index < copied_ ? frozen_[index] : history_[(origin_ + index) & mask_];
    }
    std::vector<float> history_, frozen_;
    int write_=0, valid_=0, mask_=0, fadeFrames_=1, blend_=0;
    int origin_=0, copied_=0, length_=0, phase_=0, overlap_=0, remaining_=0, pendingLength_=0;
    Response response_=Pass, pendingResponse_=Pass;
    bool direct_=false, pendingDirect_=false;
};

} // namespace fizr
