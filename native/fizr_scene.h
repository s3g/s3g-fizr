#pragma once

#include "fizr_clip.h"
#include "fizr_analysis.h"

namespace fizr {

inline constexpr int SceneSteps = 16, ScenePacketSize = 2 + SceneSteps * (2 + Parameters);
inline constexpr float MinSceneHz = .03125f, MaxSceneHz = 64.f;

struct SceneStep {
    Patch patch{};
    int fadeMs = 0;
    int slot = -1;
};

struct SceneProgram {
    std::array<SceneStep, SceneSteps> steps{};
    int length = 0;
    float hertz = 1.f;
};

class SceneMixer {
public:
    void monitorNodes(AnalysisWindows<Nodes>* tap) noexcept { nodeTap_ = tap; }
    void setClipPeriod(int frames) noexcept { clockPeriod_ = frames; }
    void overrideClip(int slot, const ControlClip* clip) noexcept {
        overrideSlot_ = slot;
        override_ = clip;
    }
    void useClips(const ClipBank& bank) noexcept { clips_ = &bank; }

    void prepare(int rate) noexcept {
        rate_ = rate;
        for (auto& deck : decks_) {
            deck.engine.prepare(rate);
            deck.loaded = false;
            deck.lastUse = 0;
            deck.setClip(-1);
            deck.resetFade(0.);
        }
        cutFrames_ = std::max(1, rate / 500);
        handoffFrames_ = std::max(1, rate / 250);
        release_ = 1.f - std::exp(-1.f / (.050f * rate));
        lead_ = 0;
        decks_[lead_].resetFade(1.);
        nextUse_ = 0;
        queuedFrames_ = -1;
        peak_ = 0;
        limit_ = 1;
    }

    void setPatch(const Patch& patch, int slot = -1, int routeFadeFrames = -1, bool fadeChangedRoutes = false) noexcept {
        queuedFrames_ = -1;
        auto& lead = decks_[lead_];
        if (lead.slot != slot) lead.setClip(slot);
        lead.base = patch;
        lead.liveHold = 0;
        lead.engine.setPatch(patch, routeFadeFrames, fadeChangedRoutes);
        lead.needsClipUpdate = true;
        lead.loaded = true;
        lead.lastUse = ++nextUse_;
        setOutput(patch[Level]);
    }

    void setOutput(float output) noexcept {
        output_ = output;
        for (auto& deck : decks_) {
            deck.base[Level] = output;
            deck.engine.setOutput(output);
        }
    }

    void recall(Patch patch, int frames, int slot = -1) noexcept {
        patch[Level] = output_;
        queuedFrames_ = -1;
        if (patch == decks_[lead_].base && slot == decks_[lead_].slot) return;
        const int ready = cachedDeck(patch, slot);
        const int target = ready >= 0 ? ready : idleDeck();
        if (target >= 0) {
            transition(target, patch, frames, slot);
            return;
        }

        // All three decks are audible. Retire the quietest tail smoothly before loading it.
        int tail = -1;
        for (int i = 0; i < DeckCount; ++i) {
            if (i != lead_ && (tail < 0 || decks_[i].power < decks_[tail].power)) tail = i;
        }
        auto& fading = decks_[tail];
        if (fading.remaining > handoffFrames_) fading.ramp(0., handoffFrames_);
        queued_ = patch;
        queuedSlot_ = slot;
        queuedFrames_ = frames;
    }

    void resetSignal() noexcept {
        for (int i = 0; i < DeckCount; ++i) {
            auto& deck = decks_[i];
            if (deck.liveHold) {
                std::fill_n(deck.base.begin() + RelayHold, Nodes, 0.f);
                deck.engine.setPatch(deck.base);
                deck.liveHold = 0;
            }
            deck.engine.resetSignal();
            deck.loaded = deck.loaded && i == lead_;
            deck.resetFade(i == lead_ ? 1. : 0.);
        }
        queuedFrames_ = -1;
        peak_ = 0;
        limit_ = 1;
    }

    void gesture(int id, unsigned mask) noexcept {
        if (relayEvent(id) || Gesture::decode(id).kind == 2) {
            decks_[lead_].engine.gesture(id, mask);
        } else {
            for (auto& deck : decks_) if (deck.audible()) deck.engine.gesture(id, mask);
        }
    }

    // Desktop pointer gate. A slot change can move the held origin to a new lead deck.
    void liveRelayHold(unsigned mask) noexcept {
        auto& deck = decks_[lead_];
        if (deck.liveHold == mask) return;
        deck.liveHold = mask;
        auto applied = deck.engine.controls();
        for (int n = 0; n < Nodes; ++n) {
            const float gate = float((mask >> n) & 1u);
            applied[RelayHold+n] = deck.base[RelayHold+n] = gate;
        }
        deck.engine.setPatch(applied);
        deck.needsClipUpdate = true;
    }

    void strike(unsigned mask, bool fracture) noexcept { gesture(fracture ? FractureEvent : StrikeEvent, mask); }
    void cut(unsigned mask) noexcept { gesture(CutEvent, mask); }

    void reseed() noexcept {
        for (auto& deck : decks_) {
            if (deck.audible()) deck.engine.reseed();
        }
    }
    void restartClip() noexcept { decks_[lead_].setClip(decks_[lead_].slot,true); }

    int leadSlot() const noexcept { return decks_[lead_].slot; }
    int playingClipVariant() const noexcept { return decks_[lead_].clipVariant; }

    int playingClipSlot() const noexcept {
        const auto& deck = decks_[lead_];
        const auto* clip = clipFor(deck.slot);
        return clip != nullptr && clip->active() ? deck.slot : -1;
    }

    int clipTick() const noexcept {
        const auto& deck = decks_[lead_];
        const auto* clip = clipFor(deck.slot);
        return ControlClip::tick(deck.clipFrame, clockPeriod_ ? clockPeriod_ : clip ? clip->frames(rate_) : defaultClipFrames(rate_));
    }

    const Patch& controls() const noexcept { return decks_[lead_].engine.controls(); }

    bool pendingAudio() const noexcept {
        for (const auto& deck : decks_)
            if (deck.audible() && deck.engine.pendingAudio()) return true;
        return false;
    }

    int soundingDecks() const noexcept {
        int total = 0;
        for (const auto& deck : decks_) total += deck.audible() ? 1 : 0;
        return total;
    }

    std::array<float, Readout> readout() const noexcept {
        auto current = decks_[lead_].engine.readout();
        if (soundingDecks() > 1) {
            const double total = totalPower();
            std::fill(current.begin() + MeterOffset, current.begin() + AudioMeters, 0.f);
            for (const auto& deck : decks_) {
                if (deck.power <= 0.) continue;
                const auto source = deck.engine.readout();
                const float gain = static_cast<float>(std::sqrt(deck.power / total));
                for (int i = MeterOffset; i < AudioMeters; ++i) current[i] += source[i] * gain;
            }
        }
        current[AudioMeters] = peak_;
        current[AudioMeters + 1] = std::min(current[AudioMeters + 1], limit_);
        return current;
    }

    // Optional interleaved mono feeds use the same post-strip, pre-pan signal as the node meters.
    void render(float* stereo, int frames, bool running, WireScope* scope = nullptr,
                float* nodes = nullptr, float* fx = nullptr) noexcept {
        while (frames > 0) {
            float* mix = nodes ? nodes : (nodeTap_ ? nodeMix_.data() : nullptr);
            if (running) startQueued();
            if (soundingDecks() == 1 && decks_[lead_].remaining == 0) {
                const int count = nodeTap_ ? std::min(frames, ScratchFrames) : frames;
                decks_[lead_].render(stereo, count, running, scope, clipFor(decks_[lead_].slot), rate_,
                        mix, fx, clockPeriod_);
                if (nodeTap_) nodeTap_->write(mix, count);
                if (nodes) nodes += count * Nodes;
                if (fx) fx += count * 4;
                meterOutput(stereo, count);
                stereo += 2 * count;
                frames -= count;
                continue;
            }

            int count = std::min(frames, ScratchFrames);
            for (int i = 0; i < DeckCount; ++i) {
                if (running && decks_[i].remaining > 0) count = std::min(count, decks_[i].remaining);
            }
            std::array<bool, DeckCount> audible{};
            for (int i = 0; i < DeckCount; ++i) {
                audible[i] = decks_[i].audible();
                if (audible[i]) decks_[i].render(scratch_[i].data(), count, running,
                        i == lead_ ? scope : nullptr, clipFor(decks_[i].slot), rate_,
                        mix ? nodeScratch_[i].data() : nullptr, fx ? fxScratch_[i].data() : nullptr, clockPeriod_);
            }
            if (mix) std::fill_n(mix, count * Nodes, 0.f);
            if (fx) std::fill_n(fx, count * 4, 0.f);
            for (int i = 0; i < count; ++i) {
                const double total = totalPower();
                float left = 0, right = 0;
                for (int j = 0; j < DeckCount; ++j) {
                    if (!audible[j]) continue;
                    const float gain = static_cast<float>(std::sqrt(decks_[j].power / total));
                    left += scratch_[j][2 * i] * gain;
                    right += scratch_[j][2 * i + 1] * gain;
                    if (mix) {
                        for (int n=0; n<Nodes; ++n) mix[i*Nodes+n] += nodeScratch_[j][i*Nodes+n] * gain;
                    }
                    if (fx) for (int c=0;c<4;++c) fx[i*4+c] += fxScratch_[j][i*4+c] * gain;
                    if (running) decks_[j].advance();
                }
                stereo[2 * i] = left;
                stereo[2 * i + 1] = right;
            }
            if (nodeTap_) nodeTap_->write(mix, count);
            if (nodes) nodes += count * Nodes;
            if (fx) fx += count * 4;
            meterOutput(stereo, count);
            stereo += 2 * count;
            frames -= count;
        }
    }

private:
    static int defaultClipFrames(int rate) noexcept { return 4 * rate; }
    struct Deck {
        Engine engine;
        Patch base{};
        unsigned clipVersion = 0, liveHold = 0;
        int lastPeriod = 0, lastOverride = 0;
        int slot = -1, clipVariant = 0, clipFrame = 0, clipCountdown = 0;
        bool needsClipUpdate = false, hadClip = false;
        double power = 0, target = 0, delta = 0;
        int remaining = 0;
        uint64_t lastUse = 0;
        bool loaded = false;

        void setClip(int scene, bool rewind=false) noexcept {
            engine.cancelBursts();
            if (!rewind || !engine.heldOrigins(base)) engine.cancelRelay();
            slot = scene;
            clipFrame = clipCountdown = 0;
            needsClipUpdate = true;
        }

        void render(float* stereo, int frames, bool running, WireScope* scope, const ControlClip* clip, int rate, float* nodeSamples, float* fx, int clockPeriod) noexcept {
            // A new performance clip starts at zero on every deck playing its scene.
            // Edits to the same clip keep their phase and the live engine keeps sounding.
            int variant = clip ? clip->variant() : 0;
            if (variant != clipVariant) {
                setClip(slot, true);
                clipVariant = variant;
            }
            const int period = clockPeriod ? clockPeriod : clip ? clip->frames(rate) : defaultClipFrames(rate);
            if (lastPeriod && lastPeriod != period && (clockPeriod || lastOverride)) {
                clipFrame = int(int64_t(clipFrame) * period / lastPeriod) % period;
                clipCountdown = 0;
            }
            lastPeriod = period;
            lastOverride = clockPeriod;
            const bool useClip = running && clip != nullptr && clip->active();
            if (!useClip) {
                if (hadClip && running) {
                    engine.setPatch(base);
                    hadClip = false;
                }
                engine.render(stereo, frames, running, scope, nodeSamples, fx);
                // Empty four-second clips have no library entry. Their clock must
                // still advance so the first recorded gesture keeps its position.
                if (running && slot >= 0) {
                    clipFrame = (clipFrame + frames) % period;
                }
                return;
            }

            if (needsClipUpdate || clipVersion != clip->version()) {
                clipVersion = clip->version();
                clipFrame %= period;
                clipCountdown = 0;
                needsClipUpdate = false;
            }
            hadClip = true;
            const unsigned heldOrigins=engine.heldOrigins(base);
            while (frames > 0) {
                if (clipCountdown <= 0) {
                    auto applied = base;
                    clip->apply(applied, ControlClip::tick(clipFrame, period));
                    // A finger or a held puck owns its three axes. Other clip lanes keep running.
                    const int live = int(base[PuckTouch]);
                    if (live) {
                        constexpr int xs[]{PuckRate, PuckEdge, PuckGrain}, ys[]{PuckVoid, PuckSpace, PuckWindow};
                        for (int i=0; i<3; ++i) if (live & (1<<i)) {
                            applied[xs[i]]=base[xs[i]]; applied[ys[i]]=base[ys[i]];
                            applied[PuckCutZ+i]=base[PuckCutZ+i];
                        }
                        applied[PuckTouch]=float(live | int(applied[PuckTouch]));
                    }
                    for (int n=0; n<Nodes; ++n) if (base[RelayHold+n] >= .5f) applied[RelayHold+n]=1;
                    if (applied != engine.controls()) engine.setPatch(applied);
                    clipCountdown = std::min(64, period - clipFrame);
                }
                const int count = clip->playEvents(engine,clipFrame,period,std::min(frames,clipCountdown),heldOrigins);
                engine.render(stereo, count, running, scope, nodeSamples, fx);
                if (nodeSamples) nodeSamples += count * Nodes;
                if (fx) fx += count * 4;
                stereo += count * 2;
                frames -= count;
                clipCountdown -= count;
                clipFrame = (clipFrame + count) % period;
            }
        }

        bool audible() const noexcept { return power > 0. || target > 0.; }

        void resetFade(double next) noexcept {
            power = target = next;
            remaining = 0;
        }

        void ramp(double to, int frames) noexcept {
            if (power == to) {
                resetFade(to);
                return;
            }
            remaining = frames;
            target = to;
            delta = (target - power) / frames;
        }

        void advance() noexcept {
            if (remaining > 0) power = --remaining == 0 ? target : std::clamp(power + delta, 0., 1.);
        }
    };

    const ControlClip emptyClip_{};

    const ControlClip* clipFor(int slot) const noexcept {
        if (slot >= 0 && slot == overrideSlot_) return override_ ? override_ : &emptyClip_;
        if (!clips_ || slot < 0) return nullptr;
        const auto entry = clips_->find(slot);
        return entry == clips_->end() ? &emptyClip_ : entry->second.get();
    }

    int cachedDeck(const Patch& patch, int slot) const noexcept {
        for (int i = 0; i < DeckCount; ++i) {
            if (decks_[i].loaded && decks_[i].base == patch && decks_[i].slot == slot) return i;
        }
        return -1;
    }

    int idleDeck() const noexcept {
        int oldest = -1;
        for (int i = 0; i < DeckCount; ++i) {
            if (decks_[i].audible()) continue;
            if (!decks_[i].loaded) return i;
            if (oldest < 0 || decks_[i].lastUse < decks_[oldest].lastUse) oldest = i;
        }
        return oldest;
    }

    double totalPower() const noexcept {
        double total = 0;
        for (const auto& deck : decks_) total += deck.power;
        return std::max(total, 1.e-12);
    }

    void transition(int next, const Patch& patch, int frames, int slot) noexcept {
        auto& outgoingLead=decks_[lead_];
        // Touch-up goes to the new lead. Clear physical gates on the fading
        // deck here, while leaving its own recorded holds under clip control.
        if (next!=lead_ && outgoingLead.engine.heldOrigins(outgoingLead.base)) {
            std::fill_n(outgoingLead.base.begin()+RelayHold,Nodes,0.f);
            outgoingLead.liveHold=0;
            auto applied=outgoingLead.engine.controls();
            std::fill_n(applied.begin()+RelayHold,Nodes,0.f);
            outgoingLead.engine.setPatch(applied);
            outgoingLead.needsClipUpdate=true;
        }
        auto& incoming = decks_[next];
        if (!incoming.loaded || incoming.base != patch || incoming.slot != slot) {
            incoming.engine.startScene(patch);
            incoming.base = patch;
            incoming.liveHold = 0;
            incoming.loaded = true;
            incoming.hadClip = false;
        }
        if (!incoming.audible()) incoming.setClip(slot);
        incoming.lastUse = ++nextUse_;
        const int duration = std::max(cutFrames_, frames);
        for (int i = 0; i < DeckCount; ++i) {
            auto& outgoing = decks_[i];
            // Older tails keep their original endpoint unless a cut was requested.
            if (i != next && (i == lead_ || (frames == 0 && outgoing.audible()))) outgoing.ramp(0., duration);
        }
        lead_ = next;
        incoming.ramp(1., duration);
    }

    void startQueued() noexcept {
        if (queuedFrames_ < 0) return;
        const int target = idleDeck();
        if (target < 0) return;
        const int frames = queuedFrames_;
        queuedFrames_ = -1;
        queued_[Level] = output_;
        transition(target, queued_, frames, queuedSlot_);
    }

    void meterOutput(float* samples, int frames) noexcept {
        for (int i = 0; i < frames; ++i) {
            const float peak = std::max(std::abs(samples[2 * i]), std::abs(samples[2 * i + 1]));
            limit_ = std::min(.88f / std::max(.88f, peak), limit_ + (1.f - limit_) * release_);
            samples[2 * i] *= limit_;
            samples[2 * i + 1] *= limit_;
            peak_ = std::max(peak * limit_, peak_ * .9997f);
        }
    }

    static constexpr int DeckCount = 3, ScratchFrames = 128;
    AnalysisWindows<Nodes>* nodeTap_ = nullptr;
    std::array<float, ScratchFrames * Nodes> nodeMix_{};
    std::array<std::array<float, ScratchFrames * Nodes>, DeckCount> nodeScratch_{};
    std::array<Deck, DeckCount> decks_;
    std::array<std::array<float, ScratchFrames * 2>, DeckCount> scratch_{};
    Patch queued_{};
    std::array<std::array<float, ScratchFrames * 4>, DeckCount> fxScratch_{};
    int clockPeriod_ = 0, overrideSlot_ = -1;
    const ControlClip* override_ = nullptr;
    const ClipBank* clips_ = nullptr;
    uint64_t nextUse_ = 0;
    int rate_ = 48000, lead_ = 0, queuedSlot_ = -1, queuedFrames_ = -1, cutFrames_ = 96, handoffFrames_ = 192;
    float output_ = 0, peak_ = 0, limit_ = 1, release_ = .001f;
};

// Ramp only the transport edges. Once silent, the callback can leave the scene
// clock, feedback networks and clip playheads at the exact frame to resume.
class ScenePlayer {
public:
    void prepare(int rate) noexcept {
        rate_ = rate;
        period_ = rate / static_cast<double>(program_.hertz);
        rewind();
    }

    void setProgram(const SceneProgram& next) noexcept {
        const double nextPeriod = rate_ / static_cast<double>(next.hertz);
        if (step_ >= next.length) rewind();
        else untilNext_ *= nextPeriod / period_;
        program_ = next;
        period_ = nextPeriod;
    }

    bool ready() const noexcept { return program_.length > 0; }
    int step() const noexcept { return step_; }
    int triggeredSlot() const noexcept { return triggeredSlot_; }

    void rewind() noexcept {
        step_ = -1;
        untilNext_ = 0.;
        triggeredSlot_ = -1;
    }

    void render(SceneMixer& mixer, float* stereo, int frames, float output, WireScope* scope = nullptr,
                float* nodes = nullptr, float* fx = nullptr) noexcept {
        mixer.setOutput(output);
        while (frames > 0) {
            if (untilNext_ <= 0.) {
                const bool start = step_ < 0;
                step_ = (step_ + 1) % program_.length;
                const SceneStep& step = program_.steps[step_];
                triggeredSlot_ = step.slot;
                untilNext_ += period_;
                const int fade = static_cast<int>((static_cast<int64_t>(step.fadeMs) * rate_ + 500) / 1000);
                const int twoSteps = static_cast<int>(std::ceil(untilNext_ + period_));
                mixer.recall(step.patch, std::min(fade, twoSteps), step.slot);
                if (start && mixer.playingClipSlot() == step.slot) mixer.restartClip();
            }
            const int available = static_cast<int>(std::ceil(untilNext_));
            const int count = std::min(frames, available);
            mixer.render(stereo, count, true, scope, nodes, fx);
            if (nodes) nodes += count * Nodes;
            if (fx) fx += count * 4;
            stereo += count * 2;
            frames -= count;
            untilNext_ -= count;
        }
    }

private:
    SceneProgram program_{};
    int rate_ = 48000, step_ = -1, triggeredSlot_ = -1;
    double period_ = 48000., untilNext_ = 0.;
};

} // namespace fizr
