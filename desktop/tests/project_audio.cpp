#include "instrument.h"
#include "spectrum.h"
#include "stereo_scope.h"
#include "bay.h"
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace desktop;
using namespace fizr;
static void check(bool yes, const char *message) {
    if (!yes)
        throw std::runtime_error(message);
}
static Bytes file(const char *path) {
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    check(bool(in), "Cannot open test input");
    return Bytes(std::istreambuf_iterator<char>(in), {});
}
struct Reader {
    Bytes bytes;
    size_t at = 0;
    uint32_t word() {
        check(at + 4 <= bytes.size(), "Short oracle");
        at += 4;
        return read32(bytes.data() + at - 4);
    }
    float number() {
        uint32_t v = word();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
};
static const clap_host_t host = {CLAP_VERSION,
                                 nullptr,
                                 "FIZR test",
                                 "s3g",
                                 "",
                                 "1",
                                 [](const clap_host_t *, const char *) -> const void * { return nullptr; },
                                 [](const clap_host_t *) {},
                                 [](const clap_host_t *) {},
                                 [](const clap_host_t *) {}};

int main(int argc, char **argv) {
    try {
        check(argc == 3, "Expected project and Thor oracle");
        Spectrum spectrum;
        std::array<float, 2 * Spectrum::Frames> signal{};
        for (int i = 0; i < Spectrum::Frames; ++i) {
            signal[2 * i] = std::sin(Tau * 48 * i / Spectrum::Frames);
            signal[2 * i + 1] = -signal[2 * i];
        }
        Spectrum::Row mix{}, rightSpectrum{};
        spectrum.analyze(signal.data(), 2, 48000, mix, rightSpectrum, true);
        auto peakBand = std::max_element(mix.begin(), mix.end());
        check(*peakBand > .96f && std::abs(int(peakBand - mix.begin()) - 82) < 3,
              "Spectrum lost the anti-phase stereo peak");
        Spectrum::Peaks peaks{}, otherPeaks{};
        spectrum.analyze(signal.data(), 2, 48000, mix, rightSpectrum, false, Spectrum::Frames, &peaks,
                         &otherPeaks);
        check(std::abs(peaks[0].hz - 1125.f) < 1.f && std::abs(peaks[0].db) < .05f &&
                  std::abs(peaks[0].hz - otherPeaks[0].hz) < 1.f,
              "Spectrum peak Hz or level differs from Thor");
        StereoScope scope;
        StereoScope::Image density{};
        const float leftOnly[] = {.025f, 0}, rightOnly[] = {0, .025f};
        scope.add(leftOnly, 1, 48000, 100);
        scope.add(rightOnly, 1, 48000, 110);
        scope.rasterize(density);
        constexpr int center = StereoScope::Size / 2;
        check(density[(center - 19) * StereoScope::Size + center - 19] == 42 &&
                  density[(center - 19) * StereoScope::Size + center + 19] == 84,
              "Stereo scope reversed a channel or lost its afterglow");
        check(!scope.recent(300), "Stereo scope held a stale trace");
        Bytes bytes = file(argv[1]);
        Reader oracle{file(argv[2])};
        auto parsed = parseProject(bytes);
        Patch p{};
        for (float &v : p)
            v = oracle.number();
        check(p == parsed->working, "Working patch differs from Thor");
        int slot = int(int32_t(oracle.word())), variant = int(oracle.word());
        check(slot == parsed->active, "Active scene mismatch");
        ClipPacket packet{};
        for (float &v : packet)
            v = oracle.number();
        auto clip = std::make_shared<ControlClip>();
        clip->load(packet, 1, variant);
        ClipBank library;
        if (slot >= 0)
            library[slot] = clip;
        check(std::abs(oracle.number() - parsed->sequence.hertz) < .00002f, "Sequence rate");
        check(int(oracle.number()) == parsed->sequence.length, "Sequence length");
        for (int i = 0; i < parsed->sequence.length; ++i) {
            const auto &step = parsed->sequence.steps[i];
            check(int(oracle.number()) == step.fadeMs && int(oracle.number()) == step.slot,
                  "Sequence timing");
            for (float v : step.patch)
                check(v == oracle.number(), "Sequence patch mismatch");
        }
        auto instrument = std::make_unique<Instrument>(&host);
        check(instrument->load(bytes), "Import rejected");
        check(instrument->activate(48000), "Could not activate");
        auto reference = std::make_unique<SceneMixer>();
        reference->prepare(48000);
        reference->useClips(library);
        reference->setPatch(p, slot);
        reference->reseed();
        constexpr int frames = 137;
        std::array<float, frames * 2> stereo;
        std::array<float, frames> left, right;
        float *channels[]{left.data(), right.data()};
        clap_audio_buffer_t audio{};
        audio.channel_count = 2;
        audio.data32 = channels;
        clap_event_transport_t transport{};
        transport.flags = CLAP_TRANSPORT_IS_PLAYING;
        clap_process_t process{};
        process.transport = &transport;
        process.frames_count = frames;
        process.audio_outputs_count = 1;
        process.audio_outputs = &audio;
        double energy = 0;
        for (int block = 0; block < 760; ++block) {
            if (block == 5) {
                reference->strike(1, false);
                instrument->strike(0);
            }
            reference->render(stereo.data(), frames, true);
            check(instrument->process(process) == CLAP_PROCESS_CONTINUE, "Audio stopped");
            for (int i = 0; i < frames; ++i) {
                check(std::isfinite(left[i]) && std::abs(left[i] - stereo[2 * i]) < .00001f &&
                          std::abs(right[i] - stereo[2 * i + 1]) < .00001f,
                      "Audio differs from Thor");
                energy += double(left[i]) * left[i] + double(right[i]) * right[i];
            }
        }
        check(energy > 0, "Silent render");
        if (!parsed->scenes.empty()) {
            instrument->select(parsed->scenes.begin()->first, 3, false);
            instrument->process(process);
        }
        instrument->visible = true;
        instrument->relayTouch(0, 80);
        instrument->process(process);
        check(instrument->meters[RelayLights].load() != 0, "Relay touch did not reach the active node");
        instrument->releaseRelay();
        instrument->pause(true);
        instrument->process(process);
        check(!instrument->running.load(), "Panic did not suspend a rolling host");
        instrument->process(process);
        check(!instrument->running.load(), "Host restarted after panic without a transport edge");
        transport.flags = 0;
        instrument->process(process);
        transport.flags = CLAP_TRANSPORT_IS_PLAYING;
        instrument->process(process);
        check(instrument->running.load(), "Host transport failed to resume after panic");
        instrument->gesture(1, -37, CLAP_EVENT_PARAM_VALUE);
        instrument->gesture(DelayMs, 733, CLAP_EVENT_PARAM_VALUE);
        instrument->gesture(RelayHops, 2, CLAP_EVENT_PARAM_VALUE);
        auto saved = instrument->save();
        // A real 0.1.0 DAW envelope stored only the contiguous controls through Main Level.
        Bytes legacy;
        legacy.insert(legacy.end(), saved.begin(), saved.begin() + 16);
        append32(legacy, LegacyEditable);
        legacy.insert(legacy.end(), saved.begin() + 20, saved.begin() + 24 + 4 * LegacyEditable);
        // Historical envelopes contained the unedited incoming Thor bytes.
        for (int i = 0; i < 4; ++i)
            legacy[20 + i] = uint8_t(bytes.size() >> (24 - 8 * i));
        legacy.insert(legacy.end(), bytes.begin(), bytes.end());
        auto previous = std::make_unique<Instrument>(&host);
        check(previous->load(legacy) && previous->value(1) == -37 &&
                  previous->current().project->source == bytes,
              "0.1.0 host session compatibility");
        check(previous->value(DelayMs) == int(previous->current().base[DelayMs]),
              "Legacy session did not inherit the Thor delay time");
        auto corrupt = bytes;
        corrupt.back() ^= 1;
        check(!instrument->load(corrupt) && instrument->save() == saved, "Failed import damaged state");
        auto restored = std::make_unique<Instrument>(&host);
        check(restored->load(saved) && restored->save() == saved && restored->value(1) == -37 &&
                  restored->value(DelayMs) == 733 && restored->value(RelayHops) == 2,
              "DAW recall mismatch");
        // 0.1.1 used sparse Thor IDs in the original enumeration order.
        Bytes preview(saved.begin(), saved.begin() + 16);
        append32(preview, PreviewCount);
        preview.insert(preview.end(), saved.begin() + 20, saved.begin() + 24 + 4 * PreviewCount);
        preview.insert(preview.end(), saved.begin() + 24 + 4 * EditCount, saved.end());
        check(previous->load(preview) && previous->value(DelayMs) == 733, "0.1.1 compatibility");

        int owner = instrument->takeKey().first;
        if (owner >= 0) {
            instrument->select(owner, 3, false);
            instrument->editTake(700, true, true);
            instrument->rewindClip();
            instrument->process(process);
            instrument->toggleRecord();
            instrument->beginClipGesture();
            instrument->gesture(Cutoff, 17, CLAP_EVENT_PARAM_VALUE);
            for (int i = 0; i < 30; ++i)
                instrument->process(process);
            int stamp = instrument->playTick();
            instrument->gesture(Cutoff, 84, CLAP_EVENT_PARAM_VALUE);
            check(stamp > 0 && instrument->take().lanes.at(Cutoff).at(stamp) == 84,
                  "Record did not use audio time");
            instrument->beginClipGesture();
            instrument->strike(3);
            instrument->strike(6);
            check(instrument->take().lanes.at(StrikeEvent).at(stamp) == 72, "Coincident strikes lost");
            instrument->undoTake();
            check(!instrument->take().lanes.count(StrikeEvent) && instrument->take().lanes.count(Cutoff),
                  "Undo lost another gesture");
            instrument->beginClipGesture();
            instrument->relayTouch(4, 60);
            instrument->process(process);
            instrument->releaseRelay();
            instrument->toggleRecord();
            instrument->process(process);
            check(instrument->playTick() > stamp, "Stop recording restarted the live scene");
            auto native = instrument->current().clips.at(owner);
            Patch control{};
            native->apply(control, stamp);
            check(std::abs(control[Cutoff] - .84f) < .0001f && native->frames(1000) == 700,
                  "Recorded curve failed playback");
            int source = bay::wire(19), type = bay::slot(4, 2), size = bay::field(4, 2, 10);
            instrument->gesture(source, 11, CLAP_EVENT_PARAM_VALUE);
            instrument->gesture(type, 10, CLAP_EVENT_PARAM_VALUE);
            instrument->gesture(size, 1577, CLAP_EVENT_PARAM_VALUE);
            instrument->routeFadeMs = 312;
            auto authored = instrument->save();
            check(restored->load(authored) && restored->save() == authored &&
                      restored->take().lanes == instrument->take().lanes && restored->value(source) == 11 &&
                      restored->value(type) == 10 && restored->value(size) == 1577 &&
                      restored->routeFadeMs == 312,
                  "Saved inserts or recorded take changed");
            restored->editTake(700, false, false);
            auto muted = restored->save();
            check(restored->load(muted) && !restored->current().clips.at(owner)->active() &&
                      restored->take().lanes.count(Cutoff),
                  "Disabled clip lost its recording");
            restored->select(owner, 2, false);
            check(restored->take().lanes == parsed->scenes.at(owner).takes[2].lanes,
                  "Recording leaked between variants");
            restored->select(owner, 3, false);
            auto truncated = restored->save();
            truncated.pop_back();
            auto before = restored->save();
            check(!restored->load(truncated) && restored->save() == before,
                  "Incomplete clip state replaced the live session");

            // Release the first gesture and overdub a second lane without disarming.
            instrument->select(owner, 0, false);
            instrument->editTake(500, true, true);
            instrument->toggleRecord();
            instrument->process(process);
            auto turn = [&](int id, int v) { instrument->gesture(id, v, CLAP_EVENT_PARAM_VALUE); };
            auto lift = [&](int id) { instrument->gesture(id, 0, CLAP_EVENT_PARAM_GESTURE_END); };
            instrument->beginClipGesture();
            turn(Cutoff, 12);
            for (int i = 0; i < 80; ++i)
                instrument->process(process);
            turn(Cutoff, 90);
            lift(Cutoff);
            const auto firstCurve = instrument->take().lanes.at(Cutoff);
            int last = instrument->playTick();
            int wraps = 0, low = 100, high = 0;
            for (int i = 0; i < 420; ++i) {
                instrument->process(process);
                const int at = instrument->playTick();
                if (at < last)
                    ++wraps;
                last = at;
                if (wraps == 1) {
                    const int heard = instrument->displayValue(Cutoff);
                    low = std::min(low, heard);
                    high = std::max(high, heard);
                    if (low < 28 && !instrument->take().lanes.count(Wet)) {
                        instrument->beginClipGesture();
                        turn(Wet, instrument->value(Wet) == 71 ? 70 : 71);
                        check(instrument->displayValue(Cutoff) == heard,
                              "Overdubbing one control hid playback on another");
                        lift(Wet);
                    }
                }
            }
            check(instrument->recording() && wraps >= 2 && low < 28 && high >= 85 &&
                      instrument->value(Cutoff) == 90 && instrument->take().lanes.count(Wet) &&
                      firstCurve == instrument->take().lanes.at(Cutoff),
                  "A recorded control failed to loop while overdubbing");
            instrument->undoTake();
            check(instrument->recording() && !instrument->take().lanes.count(Wet) &&
                      firstCurve == instrument->take().lanes.at(Cutoff), "Overdub Undo changed the first lane");
            instrument->toggleRecord();
        }
        std::cout << "Thor patch, score, clip and stereo matched; session and rejected import passed. "
                  << argv[1] << "\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
