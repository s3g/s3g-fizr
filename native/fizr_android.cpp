#include "fizr_engine.h"

#include <aaudio/AAudio.h>
#include <jni.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <new>

namespace {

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
    }

    void patch(const fizr::Patch& patch) noexcept {
        // The callback skips the publication if the UI is partway through a patch.
        sequence_.fetch_add(1);
        for (int i = 0; i < fizr::Parameters; ++i) mailbox_[i].store(patch[i], std::memory_order_relaxed);
        sequence_.fetch_add(1);
    }

    void run(bool run) noexcept { running_.store(run); }
    void strike(unsigned mask, bool crack) noexcept {
        (crack ? fractures_ : strikes_).fetch_or(mask);
    }

    void clear() noexcept {
        running_.store(false);
        strikes_.store(0);
        fractures_.store(0);
        clear_.store(true);
    }

    int rate() const noexcept { return rate_; }
    int error() const noexcept { return error_.load(std::memory_order_relaxed); }
    int xruns() const noexcept { return stream_ == nullptr ? 0 : AAudioStream_getXRunCount(stream_); }

    void meter(std::array<float, fizr::Readout>& values) const noexcept {
        for (int i = 0; i < fizr::Readout; ++i) values[i] = readout_[i].load(std::memory_order_relaxed);
    }

private:
    static aaudio_data_callback_result_t dataCallback(AAudioStream*, void* user, void* data, int frames) noexcept {
        static_cast<Audio*>(user)->render(static_cast<float*>(data), frames);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }

    static void errorCallback(AAudioStream*, void* user, aaudio_result_t error) noexcept {
        static_cast<Audio*>(user)->error_.store(error, std::memory_order_relaxed);
    }

    void render(float* data, int frames) noexcept {
        const int before = sequence_.load();
        if (before != applied_ && (before & 1) == 0) {
            fizr::Patch values{};
            for (int i = 0; i < fizr::Parameters; ++i) values[i] = mailbox_[i].load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (sequence_.load() == before) {
                engine_.setPatch(values);
                applied_ = before;
            }
        }
        const bool running = running_.load();
        if (clear_.exchange(false)) {
            engine_.resetSignal();
            wasRunning_ = false;
        }
        if (running && !wasRunning_) engine_.reseed();
        wasRunning_ = running;
        engine_.strike(strikes_.exchange(0), false);
        engine_.strike(fractures_.exchange(0), true);
        engine_.render(data, frames, running);
        const auto current = engine_.readout();
        for (int i = 0; i < fizr::Readout; ++i) readout_[i].store(current[i], std::memory_order_relaxed);
    }

    fizr::Engine engine_;
    AAudioStream* stream_ = nullptr;
    int rate_ = 0, applied_ = -1;
    bool wasRunning_ = false;
    std::atomic<bool> running_{false}, clear_{false};
    std::atomic<unsigned> strikes_{0}, fractures_{0};
    std::atomic<int> sequence_{0}, error_{0};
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
extern "C" JNIEXPORT void JNICALL JNI_NAME(run)(JNIEnv*, jclass, jlong handle, jboolean run) { from(handle)->run(run); }
extern "C" JNIEXPORT void JNICALL JNI_NAME(strike)(JNIEnv*, jclass, jlong handle, jint mask, jboolean crack) {
    from(handle)->strike(mask & 0xffu, crack);
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(clear)(JNIEnv*, jclass, jlong handle) { from(handle)->clear(); }
extern "C" JNIEXPORT jint JNICALL JNI_NAME(rate)(JNIEnv*, jclass, jlong handle) { return from(handle)->rate(); }
extern "C" JNIEXPORT jint JNICALL JNI_NAME(xruns)(JNIEnv*, jclass, jlong handle) { return from(handle)->xruns(); }
extern "C" JNIEXPORT jint JNICALL JNI_NAME(error)(JNIEnv*, jclass, jlong handle) { return from(handle)->error(); }
extern "C" JNIEXPORT void JNICALL JNI_NAME(patch)(JNIEnv* env, jclass, jlong handle, jfloatArray input) {
    if (input == nullptr || env->GetArrayLength(input) != fizr::Parameters) return;
    fizr::Patch patch{};
    env->GetFloatArrayRegion(input, 0, fizr::Parameters, patch.data());
    if (!env->ExceptionCheck()) from(handle)->patch(patch);
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(meter)(JNIEnv* env, jclass, jlong handle, jfloatArray output) {
    if (output == nullptr || env->GetArrayLength(output) != fizr::Readout) return;
    std::array<float, fizr::Readout> meter{};
    from(handle)->meter(meter);
    env->SetFloatArrayRegion(output, 0, fizr::Readout, meter.data());
}
