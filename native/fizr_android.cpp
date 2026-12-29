#include "fizr_scene.h"
#include "fizr_capture.h"
#include "fizr_analysis.h"

#include <aaudio/AAudio.h>
#include <jni.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <new>
#include <time.h>

namespace {

constexpr int LiveClip = -2, NoScene = -1;

class Audio {
public:
    Audio() noexcept {
        for (auto& value : mailbox_) value.store(0, std::memory_order_relaxed);
        for (auto& value : readout_) value.store(0, std::memory_order_relaxed);
    }

    ~Audio() { stop(); }

    int start() noexcept {
        if (stream_ != nullptr) return 0;
        AAudioStreamBuilder* builder = nullptr;
        aaudio_result_t result = AAudio_createStreamBuilder(&builder);
        if (result != AAUDIO_OK) return result;
        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_MEDIA);
        AAudioStreamBuilder_setDataCallback(builder, dataCallback, this);
        AAudioStreamBuilder_setErrorCallback(builder, errorCallback, this);
        result = AAudioStreamBuilder_openStream(builder, &stream_);
        AAudioStreamBuilder_delete(builder);
        if (result != AAUDIO_OK) return result;
        if (AAudioStream_getFormat(stream_) != AAUDIO_FORMAT_PCM_FLOAT || AAudioStream_getChannelCount(stream_) != 2) {
            stop();
            return AAUDIO_ERROR_INVALID_FORMAT;
        }
        rate_ = AAudioStream_getSampleRate(stream_);
        const int burst = AAudioStream_getFramesPerBurst(stream_);
        if (burst > 0) AAudioStream_setBufferSizeInFrames(stream_, 3 * burst);
        engine_.prepare(rate_);
        player_.prepare(rate_);
        resumePatch_ = false;
        analysis_.prepare(rate_);
        nodeAnalysis_.prepare(rate_);
        wasSequencing_ = false;
        wireScope_.prepare(rate_);
        capturingWires_ = false;
        applied_ = -1;
        wasRunning_ = false;
        error_.store(0, std::memory_order_relaxed);
        result = AAudioStream_requestStart(stream_);
        if (result != AAUDIO_OK) stop();
        return result;
    }

    void stop() noexcept {
        if (stream_ == nullptr) return;
        AAudioStream_requestStop(stream_);
        AAudioStream_close(stream_);
        stream_ = nullptr;
        rate_ = 0;
        for (auto& value : readout_) value.store(0, std::memory_order_relaxed);
        sceneStep_.store(-1, std::memory_order_relaxed);
        wireScope_.reset();
    }

    void patch(const fizr::Patch& patch, int fadeMs, int slot, int routeFadeMs, bool fadeChangedRoutes) noexcept {
        // The callback skips the publication if the UI is partway through a patch.
        sequence_.fetch_add(1);
        for (int i = 0; i < fizr::Parameters; ++i) mailbox_[i].store(patch[i], std::memory_order_relaxed);
        fadeMailbox_.store(fadeMs, std::memory_order_relaxed);
        slotMailbox_.store(slot, std::memory_order_relaxed);
        routeFadeMailbox_.store(routeFadeMs, std::memory_order_relaxed);
        fadeChangedRoutesMailbox_.store(fadeChangedRoutes, std::memory_order_relaxed);
        sequence_.fetch_add(1);
    }

    void program(const std::array<float, fizr::ScenePacketSize>& values) noexcept {
        programVersion_.fetch_add(1);
        for (int i = 0; i < fizr::ScenePacketSize; ++i) {
            programMailbox_[i].store(values[i], std::memory_order_relaxed);
        }
        programVersion_.fetch_add(1);
    }

    void beginClips() { clips_.clear(); }
    void publishClips() { clips_.publish(); }
    void clip(int slot, int variant, const fizr::ClipPacket& data, bool publish) {
        clips_.edit(slot, data, variant);
        if (publish) publishClips();
    }

    void restartClip() noexcept { restartClip_.fetch_add(1); }
    int clipTick() const noexcept {
        // A touch can arrive before the callback acknowledges the new take.
        if (publishedRestart_.load(std::memory_order_acquire)!=restartClip_.load()) return 0;
        return clipTick_.load(std::memory_order_relaxed);
    }

    void sequence(bool enabled) noexcept {
        const unsigned previous = transport_.load(std::memory_order_relaxed);
        const unsigned command = (previous & ~3u) + 4u + (enabled ? 1u : 0u);
        transport_.store(command);
    }

    void holdSequence(bool paused) noexcept {
        if (paused) transport_.fetch_or(2u);
        else transport_.fetch_and(~2u);
    }

    int readScene(fizr::Patch& patch, int expectedSlot, int expectedVariant) const noexcept {
        const unsigned before = sceneVersion_.load();
        if ((before & 1u) != 0) return -1;
        const int step = sceneStep_.load(std::memory_order_relaxed);
        if (step == NoScene || sceneTransport_.load(std::memory_order_relaxed) != transport_.load()) return NoScene;
        const int slot = sceneClipSlot_.load(std::memory_order_relaxed);
        if (expectedSlot >= 0) {
            if (step != LiveClip || slot != expectedSlot || sceneClipVariant_.load(std::memory_order_relaxed) != expectedVariant
                    || scenePatchVersion_.load(std::memory_order_relaxed) != sequence_.load()) return NoScene;
        } else if (step == LiveClip) return NoScene;
        for (int i = 0; i < fizr::Parameters; ++i) patch[i] = sceneControls_[i].load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (sceneVersion_.load() != before) return NoScene;
        // Publish the step and the scene actually triggered together. A UI edit can
        // reassign the same step before the audio clock next visits it.
        return step >= 0 && slot >= 0 ? slot * fizr::SceneSteps + step : step;
    }

    bool pauseComplete() const noexcept { return pauseComplete_.load(std::memory_order_relaxed); }
    void run(bool run) noexcept {
        if (run) pauseComplete_.store(false);
        running_.store(run);
    }
    void gesture(int event, unsigned nodes) noexcept {
        if (!fizr::clipEvent(event)) return;
        const int kind = fizr::Gesture::decode(event).kind;
        unsigned pending = 0;
        for (int n = 0; n < fizr::Nodes; ++n) {
            if (!(nodes & (1u << n))) continue;
            const int slot = kind * fizr::Nodes + n;
            gestures_[slot].store(event, std::memory_order_relaxed);
            pending |= 1u << slot;
        }
        pendingGestures_.fetch_or(pending, std::memory_order_release);
    }

    void clear() noexcept {
        running_.store(false);
        pendingGestures_.store(0);
        clear_.store(true);
    }

    int rate() const noexcept { return rate_; }
    int error() const noexcept { return error_.load(std::memory_order_relaxed); }
    int xruns() const noexcept { return stream_ == nullptr ? 0 : AAudioStream_getXRunCount(stream_); }

    void meter(std::array<float, fizr::Readout>& values) const noexcept {
        for (int i = 0; i < fizr::Readout; ++i) values[i] = readout_[i].load(std::memory_order_relaxed);
    }

    void captureAudio(bool enabled) noexcept { capture_.enable(enabled); }
    int captureDrops() const noexcept { return capture_.drops(); }
    bool readCapture(fizr::CaptureQueue::Block& block) noexcept { return capture_.read(block); }

    void captureAnalysis(int channels) noexcept {
        // LEVEL measures both sets of sample peaks. The other tabs need one tap each.
        analysis_.enable((channels & 2) != 0);
        nodeAnalysis_.enable((channels & fizr::Nodes) != 0);
    }

    template <class Consumer>
    int readAnalysis(int channels, Consumer consume) noexcept {
        return channels == fizr::Nodes ? nodeAnalysis_.read(consume) : analysis_.read(consume);
    }

    void captureWires(bool enable) noexcept { showWires_.store(enable, std::memory_order_relaxed); }
    bool readWires(fizr::ScopeFrame& values) const noexcept { return wireScope_.read(values); }

private:
    static aaudio_data_callback_result_t dataCallback(AAudioStream*, void* user, void* data, int frames) noexcept {
        static_cast<Audio*>(user)->render(static_cast<float*>(data), frames);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }

    static void errorCallback(AAudioStream*, void* user, aaudio_result_t error) noexcept {
        static_cast<Audio*>(user)->error_.store(error, std::memory_order_relaxed);
    }

    void readProgram() noexcept {
        const int before = programVersion_.load();
        if (before == appliedProgram_ || (before & 1) != 0) return;
        fizr::SceneProgram program;
        const float rate = programMailbox_[0].load(std::memory_order_relaxed);
        const float length = programMailbox_[1].load(std::memory_order_relaxed);
        if (!std::isfinite(rate) || !std::isfinite(length)) return;
        program.hertz = std::clamp(rate, fizr::MinSceneHz, fizr::MaxSceneHz);
        program.length = static_cast<int>(std::clamp(length, 0.f, static_cast<float>(fizr::SceneSteps)));
        int field = 2;
        for (int step = 0; step < program.length; ++step) {
            const float glide = programMailbox_[field++].load(std::memory_order_relaxed);
            program.steps[step].fadeMs = std::isfinite(glide) ? static_cast<int>(std::clamp(glide, 0.f, 10000.f)) : 0;
            const float slot = programMailbox_[field++].load(std::memory_order_relaxed);
            program.steps[step].slot = std::isfinite(slot)
                ? static_cast<int>(std::clamp(slot, -1.f, 16777215.f)) : -1;
            for (float& value : program.steps[step].patch) {
                value = programMailbox_[field++].load(std::memory_order_relaxed);
            }
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        if (programVersion_.load() == before) {
            player_.setProgram(program);
            appliedProgram_ = before;
        }
    }

    void publishScene(int step, int clipSlot) noexcept {
        sceneVersion_.fetch_add(1);
        sceneStep_.store(step, std::memory_order_relaxed);
        sceneTransport_.store(appliedTransport_, std::memory_order_relaxed);
        sceneClipSlot_.store(clipSlot, std::memory_order_relaxed);
        sceneClipVariant_.store(engine_.playingClipVariant(), std::memory_order_relaxed);
        scenePatchVersion_.store(applied_, std::memory_order_relaxed);
        for (int i = 0; i < fizr::Parameters; ++i) {
            sceneControls_[i].store(engine_.controls()[i], std::memory_order_relaxed);
        }
        sceneVersion_.fetch_add(1);
    }

    void render(float* data, int frames) noexcept {
        engine_.monitorNodes(nodeAnalysis_.enabled() ? &nodeAnalysis_ : nullptr);
        const bool captureAudio = capture_.enabled();
        timespec stamp{};
        if (captureAudio) clock_gettime(CLOCK_MONOTONIC, &stamp);
        const unsigned transport = transport_.load();
        const int before = sequence_.load();
        bool patchUpdated = false, justOutput = false;
        if (before != applied_ && (before & 1) == 0) {
            fizr::Patch values{};
            for (int i = 0; i < fizr::Parameters; ++i) values[i] = mailbox_[i].load(std::memory_order_relaxed);
            const int fade = fadeMailbox_.load(std::memory_order_relaxed);
            const int slot = slotMailbox_.load(std::memory_order_relaxed);
            const int routeFade = routeFadeMailbox_.load(std::memory_order_relaxed);
            const bool fadeChangedRoutes = fadeChangedRoutesMailbox_.load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (sequence_.load() == before) {
                justOutput = applied_ >= 0 && slot == workingSlot_;
                for (int i = 0; i < fizr::Parameters && justOutput; ++i) {
                    if (i != fizr::Level && values[i] != workingPatch_[i]) justOutput = false;
                }
                workingPatch_ = values;
                workingFadeMs_ = fade;
                workingSlot_ = slot;
                workingRouteFadeMs_ = routeFade;
                workingFadeChangedRoutes_ = fadeChangedRoutes;
                patchUpdated = true;
                applied_ = before;
            }
        }
        const bool running = running_.load();
        readProgram();
        engine_.useClips(clips_.read());
        if (transport != appliedTransport_) {
            if ((transport & ~2u) != (appliedTransport_ & ~2u)) {
                player_.rewind();
            }
            appliedTransport_ = transport;
        }
        const bool sequencing = running && (transport & 1u) != 0 && player_.ready();
        // A live clip can automate return levels, delay time and reverb type just
        // like a sequence. Preserve the sounding decks while their sends drain,
        // even if the UI publishes the stored scene again after Pause.
        if (!running && wasRunning_) resumePatch_ = true;
        const bool restoreNow = running && resumePatch_;
        const bool holdReturnSettings = !running && resumePatch_ && engine_.pendingAudio();
        if (holdReturnSettings && patchUpdated) engine_.setOutput(workingPatch_[fizr::Level]);
        if (!sequencing && !holdReturnSettings && (patchUpdated || wasSequencing_ || restoreNow)) {
            resumePatch_ = false;
            if (running && workingFadeMs_ >= 0) {
                engine_.setOutput(workingPatch_[fizr::Level]);
                const int frames = static_cast<int>((static_cast<int64_t>(workingFadeMs_) * rate_ + 500) / 1000);
                engine_.recall(workingPatch_, frames, workingSlot_);
            } else if (running && justOutput && !wasSequencing_ && !restoreNow) {
                engine_.setOutput(workingPatch_[fizr::Level]);
            } else {
                const int routeFadeFrames = running && wasRunning_ && patchUpdated && workingRouteFadeMs_ >= 0
                    ? workingRouteFadeMs_ * rate_ / 1000 : -1;
                engine_.setPatch(workingPatch_, workingSlot_, routeFadeFrames, workingFadeChangedRoutes_);
            }
        } else if (sequencing && !wasSequencing_ && (patchUpdated || restoreNow)) {
            resumePatch_ = false;
            engine_.setPatch(workingPatch_, workingSlot_);
        }
        const unsigned restart=restartClip_.load();
        if (restart!=publishedRestart_.load(std::memory_order_relaxed)) engine_.restartClip();
        if (clear_.exchange(false)) {
            engine_.resetSignal();
            wasRunning_ = false;
        }
        if (running && !wasRunning_) engine_.reseed();
        wasRunning_ = running;
        unsigned pending = pendingGestures_.exchange(0, std::memory_order_acquire);
        while (pending) {
            const int slot = __builtin_ctz(pending);
            pending &= pending - 1;
            const int event = gestures_[slot].exchange(0, std::memory_order_relaxed);
            if (event && running) engine_.gesture(event, 1u << (slot % fizr::Nodes));
        }
        const bool capture = running && showWires_.load(std::memory_order_relaxed);
        if (capturingWires_ != capture) {
            wireScope_.reset();
            capturingWires_ = capture;
        }
        auto* scope = capture ? &wireScope_ : nullptr;
        const bool paused = sequencing && (transport & 2u) != 0;
        if (sequencing) {
            if (paused) engine_.render(data, frames, false);
            else player_.render(engine_, data, frames, workingPatch_[fizr::Level], scope);
            publishScene(player_.step(), player_.triggeredSlot());
        } else {
            engine_.render(data, frames, running, scope);
            const int clipSlot = engine_.playingClipSlot();
            if (running && clipSlot >= 0) publishScene(LiveClip, clipSlot);
            else sceneStep_.store(NoScene, std::memory_order_relaxed);
        }
        pauseComplete_.store(!running && !engine_.pendingAudio(), std::memory_order_relaxed);
        wasSequencing_ = sequencing;
        if (captureAudio) capture_.write(data, frames, rate_, stamp.tv_sec * 1000000LL + stamp.tv_nsec / 1000);
        analysis_.write(data, frames);
        clipTick_.store(engine_.clipTick(), std::memory_order_relaxed);
        publishedRestart_.store(restart, std::memory_order_release);
        const auto current = engine_.readout();
        for (int i = 0; i < fizr::Readout; ++i) readout_[i].store(current[i], std::memory_order_relaxed);
    }

    fizr::ClipLibrary clips_;
    std::atomic<unsigned> restartClip_{0}, publishedRestart_{0};
    std::atomic<int> clipTick_{0}, slotMailbox_{-1};

    fizr::CaptureQueue capture_;
    fizr::AnalysisTap analysis_;
    fizr::AnalysisWindows<fizr::Nodes> nodeAnalysis_;
    fizr::SceneMixer engine_;
    fizr::ScenePlayer player_;
    bool resumePatch_ = false;
    std::atomic<bool> pauseComplete_{true};
    fizr::Patch workingPatch_{};
    fizr::WireScope wireScope_;
    AAudioStream* stream_ = nullptr;
    int rate_ = 0, applied_ = -1;
    bool wasRunning_ = false, capturingWires_ = false, wasSequencing_ = false;
    int appliedProgram_ = 0, workingFadeMs_ = -1, workingSlot_ = -1, workingRouteFadeMs_ = -1;
    unsigned appliedTransport_ = 0;
    std::atomic<unsigned> transport_{0}, sceneVersion_{0}, sceneTransport_{0};
    std::atomic<int> programVersion_{0}, sceneStep_{NoScene}, sceneClipSlot_{-1}, sceneClipVariant_{0}, scenePatchVersion_{-1};
    std::array<std::atomic<float>, fizr::ScenePacketSize> programMailbox_{};
    std::array<std::atomic<float>, fizr::Parameters> sceneControls_{};
    std::atomic<bool> running_{false}, clear_{false}, showWires_{false};
    std::array<std::atomic<int>, 4 * fizr::Nodes> gestures_{};
    std::atomic<unsigned> pendingGestures_{0};
    bool workingFadeChangedRoutes_ = false;
    std::atomic<bool> fadeChangedRoutesMailbox_{false};
    std::atomic<int> sequence_{0}, fadeMailbox_{-1}, routeFadeMailbox_{-1}, error_{0};
    std::array<std::atomic<float>, fizr::Parameters> mailbox_{};
    std::array<std::atomic<float>, fizr::Readout> readout_{};
};

Audio* from(jlong handle) noexcept { return reinterpret_cast<Audio*>(static_cast<intptr_t>(handle)); }

} // namespace

#define JNI_NAME(name) Java_com_s3g_fizr_FizrAudio_##name

extern "C" JNIEXPORT jlong JNICALL JNI_NAME(create)(JNIEnv*, jclass) {
    return reinterpret_cast<intptr_t>(new (std::nothrow) Audio{});
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(destroy)(JNIEnv*, jclass, jlong handle) { delete from(handle); }
extern "C" JNIEXPORT jint JNICALL JNI_NAME(start)(JNIEnv*, jclass, jlong handle) { return from(handle)->start(); }
extern "C" JNIEXPORT void JNICALL JNI_NAME(stop)(JNIEnv*, jclass, jlong handle) { from(handle)->stop(); }
extern "C" JNIEXPORT jboolean JNICALL JNI_NAME(pauseComplete)(JNIEnv*, jclass, jlong handle) { return from(handle)->pauseComplete(); }
extern "C" JNIEXPORT void JNICALL JNI_NAME(run)(JNIEnv*, jclass, jlong handle, jboolean run) { from(handle)->run(run); }
extern "C" JNIEXPORT void JNICALL JNI_NAME(gesture)(JNIEnv*, jclass, jlong handle, jint event, jint mask) {
    from(handle)->gesture(event, mask & 0xffu);
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(clear)(JNIEnv*, jclass, jlong handle) { from(handle)->clear(); }
extern "C" JNIEXPORT jint JNICALL JNI_NAME(rate)(JNIEnv*, jclass, jlong handle) { return from(handle)->rate(); }
extern "C" JNIEXPORT jint JNICALL JNI_NAME(xruns)(JNIEnv*, jclass, jlong handle) { return from(handle)->xruns(); }
extern "C" JNIEXPORT jint JNICALL JNI_NAME(error)(JNIEnv*, jclass, jlong handle) { return from(handle)->error(); }
extern "C" JNIEXPORT void JNICALL JNI_NAME(patch)(JNIEnv* env, jclass, jlong handle, jfloatArray input, jint fadeMs, jint slot, jint routeFadeMs, jboolean fadeChangedRoutes) {
    if (input == nullptr || env->GetArrayLength(input) != fizr::Parameters) return;
    fizr::Patch patch{};
    env->GetFloatArrayRegion(input, 0, fizr::Parameters, patch.data());
    if (!env->ExceptionCheck()) from(handle)->patch(patch, std::clamp(static_cast<int>(fadeMs), -1, 10000),
            std::max(static_cast<int>(slot), -1),
            std::clamp(static_cast<int>(routeFadeMs), -1, 1000), fadeChangedRoutes);
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(clip)(JNIEnv* env, jclass, jlong handle, jint slot, jint variant, jfloatArray input, jboolean publish) {
    if (slot < 0 || variant < 0 || variant >= 4 || input == nullptr || env->GetArrayLength(input) != fizr::ClipPacketSize) return;
    fizr::ClipPacket packet;
    env->GetFloatArrayRegion(input, 0, 2, packet.data());
    if (env->ExceptionCheck() || !std::isfinite(packet[0]) || !std::isfinite(packet[1])) return;
    packet[0] = std::clamp(packet[0], 250.f, 30000.f);
    packet[1] = std::clamp(packet[1], 0.f, static_cast<float>(fizr::ClipPoints));
    const int count = static_cast<int>(packet[1]);
    env->GetFloatArrayRegion(input, 2, count * 3, packet.data() + 2);
    if (env->ExceptionCheck()) return;
    int param = -1, tick = -1;
    for (int i = 0; i < count; ++i) {
        const int offset = 2 + 3 * i;
        const float nextParam = packet[offset], nextTick = packet[offset + 1];
        if (!std::isfinite(nextParam) || nextParam < 0.f || (nextParam >= fizr::Parameters && (nextParam >= fizr::BurstEnd || !fizr::clipEvent(int(nextParam))))
                || nextParam == fizr::Level || nextParam < param || !std::isfinite(nextTick)
                || nextTick < 0.f || nextTick >= fizr::ClipTicks || !std::isfinite(packet[offset + 2])
                || std::floor(nextParam) != nextParam || std::floor(nextTick) != nextTick
                || (nextParam == param && nextTick <= tick)) return;
        if (nextParam>=fizr::StrikeEvent && (packet[offset+2]<1 || packet[offset+2]>255 || std::floor(packet[offset+2])!=packet[offset+2])) return;
        param = static_cast<int>(nextParam);
        tick = static_cast<int>(nextTick);
    }
    from(handle)->clip(slot, variant, packet, publish);
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(beginClips)(JNIEnv*, jclass, jlong handle) { from(handle)->beginClips(); }
extern "C" JNIEXPORT void JNICALL JNI_NAME(publishClips)(JNIEnv*, jclass, jlong handle) { from(handle)->publishClips(); }
extern "C" JNIEXPORT void JNICALL JNI_NAME(restartClip)(JNIEnv*, jclass, jlong handle) { from(handle)->restartClip(); }
extern "C" JNIEXPORT jint JNICALL JNI_NAME(clipTick)(JNIEnv*, jclass, jlong handle) { return from(handle)->clipTick(); }
extern "C" JNIEXPORT void JNICALL JNI_NAME(program)(JNIEnv* env, jclass, jlong handle, jfloatArray input) {
    if (input == nullptr || env->GetArrayLength(input) != fizr::ScenePacketSize) return;
    std::array<float, fizr::ScenePacketSize> packet;
    env->GetFloatArrayRegion(input, 0, fizr::ScenePacketSize, packet.data());
    if (!env->ExceptionCheck()) from(handle)->program(packet);
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(holdSequence)(JNIEnv*, jclass, jlong handle, jboolean paused) {
    from(handle)->holdSequence(paused);
}

extern "C" JNIEXPORT void JNICALL JNI_NAME(sequence)(JNIEnv*, jclass, jlong handle, jboolean enabled) {
    from(handle)->sequence(enabled);
}
extern "C" JNIEXPORT jint JNICALL JNI_NAME(readScene)(JNIEnv* env, jclass, jlong handle, jfloatArray output, jint expectedSlot, jint expectedVariant) {
    if (output == nullptr || env->GetArrayLength(output) != fizr::Parameters) return -1;
    fizr::Patch patch;
    const int step = from(handle)->readScene(patch, expectedSlot, expectedVariant);
    if (step != NoScene) env->SetFloatArrayRegion(output, 0, fizr::Parameters, patch.data());
    return step;
}

extern "C" JNIEXPORT void JNICALL JNI_NAME(meter)(JNIEnv* env, jclass, jlong handle, jfloatArray output) {
    if (output == nullptr || env->GetArrayLength(output) != fizr::Readout) return;
    std::array<float, fizr::Readout> meter{};
    from(handle)->meter(meter);
    env->SetFloatArrayRegion(output, 0, fizr::Readout, meter.data());
}

extern "C" JNIEXPORT void JNICALL JNI_NAME(captureWires)(JNIEnv*, jclass, jlong handle, jboolean enabled) {
    from(handle)->captureWires(enabled);
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(readWires)(JNIEnv* env, jclass, jlong handle, jfloatArray output) {
    if (output == nullptr || env->GetArrayLength(output) != fizr::Routes * fizr::ScopeSamples) return;
    fizr::ScopeFrame frame;
    if (from(handle)->readWires(frame)) {
        env->SetFloatArrayRegion(output, 0, static_cast<jsize>(frame.size()), frame.data());
    }
}

extern "C" JNIEXPORT void JNICALL JNI_NAME(captureAnalysis)(JNIEnv*, jclass, jlong handle, jint channels) {
    from(handle)->captureAnalysis(channels);
}

extern "C" JNIEXPORT jint JNICALL JNI_NAME(readAnalysis)(JNIEnv* env, jclass, jlong handle, jint channels, jfloatArray output) {
    if ((channels != 2 && channels != fizr::Nodes) || output == nullptr || env->GetArrayLength(output) < fizr::AnalysisTap::MaxFrames * channels) return 0;
    return from(handle)->readAnalysis(channels, [&](const float* samples, int frames) {
        env->SetFloatArrayRegion(output, 0, frames * channels, samples);
    });
}

extern "C" JNIEXPORT void JNICALL JNI_NAME(captureAudio)(JNIEnv*, jclass, jlong handle, jboolean enabled) {
    from(handle)->captureAudio(enabled);
}
extern "C" JNIEXPORT jint JNICALL JNI_NAME(captureDrops)(JNIEnv*, jclass, jlong handle) {
    return from(handle)->captureDrops();
}
extern "C" JNIEXPORT jint JNICALL JNI_NAME(readCapture)(JNIEnv* env, jclass, jlong handle,
                                                       jshortArray output, jlongArray metadata) {
    if (output == nullptr || env->GetArrayLength(output) < fizr::CaptureQueue::BlockFrames * 2
            || metadata == nullptr || env->GetArrayLength(metadata) < 2) return 0;
    fizr::CaptureQueue::Block block;
    if (!from(handle)->readCapture(block)) return 0;
    const jlong info[] = {block.timeUs, block.rate};
    env->SetShortArrayRegion(output, 0, block.frames * 2, block.samples.data());
    env->SetLongArrayRegion(metadata, 0, 2, info);
    return block.frames;
}
