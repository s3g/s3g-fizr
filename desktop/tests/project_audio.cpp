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

// Exercise sparse/mixed-precision layouts, sample-offset events and the high-rate converter.
static void nodeOutputTest() {
    constexpr int frames = 521;
    auto plugin = std::make_unique<Instrument>(&host);
    auto patch = starterProject();
    patch->active = -1;
    for (int i = 0; i < Nodes; ++i) {
        patch->working[NodeOffset + i * NodeStride + 1] = .75f;
        patch->working[Mute + i] = patch->working[Solo + i] = 0;
    }
    check(plugin->load(encodeProject(*patch)), "Output fixture load");
    check(!plugin->nodeOutputs, "Nodes enabled by default");
    const auto portable = plugin->portableProject();
    const auto old = plugin->save();
    plugin->nodeOutputs = true;
    plugin->routeFadeMs = 427;
    const auto routed = plugin->save();
    check(plugin->portableProject() == portable, "Output selection leaked into Thor project");
    check(plugin->load(old) && !plugin->nodeOutputs && plugin->routeFadeMs == 80, "Legacy output mode");
    check(plugin->load(routed) && plugin->nodeOutputs && plugin->routeFadeMs == 427 &&
          plugin->save() == routed, "DAW routing recall");
    auto corrupt = routed;
    corrupt.back() = 2;
    check(!plugin->load(corrupt) && plugin->save() == routed, "Invalid routing changed session");
    check(plugin->load(portable) && plugin->nodeOutputs, "Thor import changed routing");
    check(plugin->activate(192000), "High-rate activation");
    float l[frames]{}, r[frames]{};
    float *main[] = {l, r};
    clap_audio_buffer_t buses[Nodes + 1]{};
    buses[0].data32 = main;
    buses[0].channel_count = 2;
    double feeds[Nodes][frames]{};
    double *channels[Nodes];
    for (int i = 0; i < Nodes; ++i) {
        channels[i] = feeds[i];
        buses[1+i].channel_count = 1;
        buses[1+i].data64 = &channels[i];
    }
    clap_event_note_t hit{};
    hit.header = {sizeof(hit), 137, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0};
    hit.key = 43;
    hit.velocity = 1;
    clap_input_events_t events{&hit,
        [](const clap_input_events_t *) -> uint32_t { return 1; },
        [](const clap_input_events_t *in, uint32_t) { return static_cast<const clap_event_header_t *>(in->ctx); }};
    clap_event_transport_t transport{};
    transport.flags = CLAP_TRANSPORT_IS_PLAYING;
    clap_process_t process{};
    process.frames_count = frames;
    process.transport = &transport;
    process.audio_outputs_count = Nodes + 1;
    process.audio_outputs = buses;
    process.in_events = &events;
    auto reference = std::make_unique<SceneMixer>();
    reference->prepare(96000);
    reference->setPatch(plugin->current().base, -1);
    reference->reseed();
    // The 192 kHz stream interpolates between successive 96 kHz network samples.
    std::array<float, Nodes> previous{}, next{};
    float stereo[2];
    reference->render(stereo, 1, true, nullptr, next.data());
    previous = next;
    double energy[Nodes]{};
    for (int block = 0; block < 7; ++block) {
        if (block == 1)
            for (int n = 0; n < Nodes; ++n) {
                plugin->strike(n);
                reference->strike(1u << n, false);
            }
        if (block == 4) channels[2] = nullptr;
        check(plugin->process(process) == CLAP_PROCESS_CONTINUE, "High-rate stems");
        process.in_events = nullptr;
        for (int i = 0; i < frames; ++i) {
            int frame = block * frames + i;
            if (frame == 137) reference->strike(128, false);
            for (int n = 0; n < Nodes; ++n) {
                if (!channels[n]) continue;
                float expected = previous[n] + (frame % 2 ? .5f : 0.f) * (next[n] - previous[n]);
                check(std::abs(feeds[n][i] - expected) < 1.e-6, "Node order, event offset or interpolation");
                energy[n] += feeds[n][i] * feeds[n][i];
            }
            if (frame % 2) {
                previous = next;
                reference->render(stereo, 1, true, nullptr, next.data());
            }
        }
    }
    for (double e : energy) check(e > 0, "Disconnected node");
    plugin->nodeOutputs = false;
    check(plugin->process(process) == CLAP_PROCESS_CONTINUE, "Return to Main Only");
    for (int n = 0; n < Nodes; ++n)
        if (channels[n])
            for (double sample : feeds[n]) check(sample == 0, "Stale mono output");
    process.audio_outputs_count = 1;
    plugin->nodeOutputs = true;
    check(plugin->process(process) == CLAP_PROCESS_CONTINUE, "Main-only host after routing change");
}

// Check simultaneous metering and direct outputs through a step change inside a block.
static void nodeFadeTest() {
    constexpr int rate = 48000, frames = 1021;
    auto mixer = std::make_unique<SceneMixer>();
    auto stereoOnly = std::make_unique<SceneMixer>();
    auto source = starterProject()->working;
    SceneProgram score{};
    score.length = 2;
    score.hertz = 64; // 750 frames per step
    for (int i = 0; i < 2; ++i) {
        score.steps[i] = {source, 9, i};
        for (int n = 0; n < Nodes; ++n) {
            score.steps[i].patch[Solo + n] = float(n == i);
            score.steps[i].patch[Mute + n] = 0;
            score.steps[i].patch[NodeOffset + n * NodeStride + 1] = .8f;
        }
    }
    for (SceneMixer *m : {mixer.get(), stereoOnly.get()}) {
        m->prepare(rate);
        m->setPatch(score.steps[0].patch, 0);
        m->reseed();
    }
    auto tap = std::make_unique<AnalysisWindows<Nodes>>();
    tap->prepare(rate);
    tap->enable(true);
    mixer->monitorNodes(tap.get());
    ScenePlayer player, baseline;
    for (auto *p : {&player, &baseline}) {
        p->prepare(rate);
        p->setProgram(score);
    }
    std::array<float, frames * Nodes> nodes;
    std::array<float, frames * 2> main, expected;
    int at = 0;
    double energy[2]{};
    for (int j = 0; j < 4; ++j) {
        nodes.fill(-999.f);
        player.render(*mixer, main.data(), frames, .5f, nullptr, nodes.data());
        baseline.render(*stereoOnly, expected.data(), frames, .5f);
        check(main == expected, "Node outputs changed Main through a scene fade");
        for (int i = 0; i < frames; ++i, ++at) {
            for (int n = 0; n < Nodes; ++n) {
                float sample = nodes[i * Nodes + n];
                check(std::isfinite(sample) && sample != -999.f, "Missing node during a scene change");
                if (n > 1) check(sample == 0, "Solo leaked into another node");
                else if (at % 750 > 500) {
                    if ((at / 750) % 2 == n) energy[n] += sample * sample;
                    else check(std::abs(sample) < 1e-6f, "Outgoing scene playing past its fade");
                }
            }
        }
    }
    check(energy[0] > 0 && energy[1] > 0, "Missing incoming solo node");
}

static void dawTest() {
    auto f = std::make_unique<Instrument>(&host);
    auto project = starterProject();
    project->active = 0;
    project->fadeMs = 5;
    for (int i=0; i<8; ++i) {
        project->working[NodeOffset + i * NodeStride + 1] = .7f;
        project->working[DelaySend+i] = project->working[VerbSend+i] = .8f;
    }
    project->working[DelayReturn] = project->working[VerbReturn] = .7f;
    project->working[DelayMs] = 50;
    for (int i=0; i<=1; ++i) {
        Scene s{};
        s.name = i ? "Two" : "One";
        s.patch = project->working;
        s.patch[Regen] = i ? .38f : .17f;
        project->scenes[i] = s;
    }
    auto input = encodeProject(*project);
    check(f->load(input), "DAW fixture");
    auto original=f->portableProject();
    for (int i=0;i<6;++i) f->daw[i] = 1;
    f->daw[1] = 2;
    auto state=f->save();
    check(f->portableProject()==original, "Instance controls in project");
    check(f->load(state) && f->save()==state, "DAW session roundtrip");
    check(f->activate(48000), "DAW activation");
    float channels[6][512]{};
    float *ptrs[6];
    for (int i=0;i<6;++i) ptrs[i]=channels[i];
    clap_audio_buffer_t buses[11]{};
    for(int i=0;i<3;++i) {
        auto &bus=buses[i?8+i:0];
        bus.data32=ptrs+2*i;
        bus.channel_count=2;
    }
    clap_event_transport_t t{};
    t.flags=CLAP_TRANSPORT_IS_PLAYING|CLAP_TRANSPORT_HAS_TEMPO|
        CLAP_TRANSPORT_HAS_BEATS_TIMELINE|CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
    t.tsig_num=7; t.tsig_denom=8;
    t.tempo=120;
    // Host positions can straddle a bar between adjacent process blocks.
    for (double fraction : {0.25, 0.75}) {
        DawClock clock;
        const auto bar = 7 * CLAP_BEATTIME_FACTOR;
        const auto phase = [&](double samples) {
            t.song_pos_beats = bar + std::llround(samples * CLAP_BEATTIME_FACTOR / 24000.);
            t.bar_start = samples < 0 ? bar / 2 : bar;
            clock.observe(t);
            return clock.tick();
        };
        check(phase(fraction-1) == (fraction > .5 ? 3 : 0), "Boundary before block split");
        check(phase(fraction) == (fraction < .5 ? 3 : 0), "Boundary after block split");
        check(!clock.tick(), "Repeated boundary");
    }
    t.bar_start=0;
    t.song_pos_beats=CLAP_BEATTIME_FACTOR*3;
    clap_event_midi_t pc{};
    pc.header={sizeof(pc),10,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_MIDI,0};
    pc.data[0]=0xc0; pc.data[1]=1;
    clap_input_events_t events{&pc,
        [](const clap_input_events_t*)->uint32_t{return 1;},
        [](const clap_input_events_t *e,uint32_t){return static_cast<const clap_event_header_t*>(e->ctx);}};
    clap_process_t p{};
    p.audio_outputs=buses;
    p.audio_outputs_count=11;
    p.transport=&t;
    p.in_events=&events;
    auto run=[&](int frames) {
        p.frames_count=frames;
        check(f->process(p)==CLAP_PROCESS_CONTINUE,"DAW process");
        p.in_events=nullptr;
        p.transport=nullptr;
    };
    run(224);
    check(f->nextScene==1, "Program not queued");
    for(int i=0;i<23;++i) run(512);
    check(f->nextScene==1 && f->value(Regen)!=38,"Early 7/8 change");
    run(1);
    check(f->nextScene==-1 && f->value(Regen)==38,"Missing scene on bar");
    f->finishLaunch();
    check(f->current().slot==1,"Scene display did not follow audio");
    f->daw[1]=1;
    f->requestLaunch(1,2);
    for (int i=0;i<23;++i) run(512);
    run(223);
    check(f->nextClip==2,"Clip launched early");
    run(240);
    // Publish another snapshot while the host defers the launch callback.
    f->setRate(50);
    run(32);
    f->setRate(51);
    run(32);
    f->finishLaunch();
    check(f->takeKey().second==2,"Clip failed to launch");
    f->strike(0);
    double delay=0, verb=0;
    for(int i=0;i<45;++i) {
        run(256);
        for(int j=0;j<256;++j) {
            delay+=std::abs(channels[2][j]);
            verb+=std::abs(channels[4][j]);
        }
    }
    check(delay>0 && verb>0,"Return feeds silent");
    check(std::abs(f->playTick()/double(ClipTicks)-.49)<.01,"Beat length");
    t.flags=0; p.transport=&t; run(256);
    t.flags=CLAP_TRANSPORT_IS_PLAYING|CLAP_TRANSPORT_HAS_TEMPO;
    p.transport=&t; run(240);
    check(std::abs(f->playTick()/double(ClipTicks)-.01)<.002,"Restart");
    clap_event_param_value_t macro{};
    macro.header={sizeof(macro),5,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_PARAM_VALUE,0};
    macro.note_id=macro.key=macro.channel=macro.port_index=-1;
    macro.param_id=MacroBase;
    macro.value=32;
    p.in_events=&events; events.ctx=&macro;
    f->daw[4]=0;
    run(256);
    check(f->value(Regen)==32 && f->value(MacroBase)==32,"Macro automation");
    for (int i=2;i<6;++i) for(int j=0;j<256;++j)
        check(channels[i][j]==0,"Disabled wet stem");
    f->deactivate();
}

int main(int argc, char **argv) {
    try {
        check(argc == 3, "Expected project and Thor oracle");
        dawTest();
        nodeOutputTest();
        nodeFadeTest();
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
        clap_audio_buffer_t audio[Nodes + 1]{};
        audio[0].channel_count = 2;
        audio[0].data32 = channels;
        std::array<float, frames * Nodes> expectedNodes;
        float outputs[Nodes][frames]{};
        float *ports[Nodes];
        for (int i = 0; i < Nodes; ++i) {
            ports[i] = outputs[i];
            audio[i + 1].channel_count = 1;
            audio[i + 1].data32 = &ports[i];
        }
        clap_event_transport_t transport{};
        transport.flags = CLAP_TRANSPORT_IS_PLAYING;
        clap_process_t process{};
        process.transport = &transport;
        process.frames_count = frames;
        process.audio_outputs_count = Nodes + 1;
        process.audio_outputs = audio;
        double energy = 0;
        for (int block = 0; block < 760; ++block) {
            if (block == 5) {
                reference->strike(1, false);
                instrument->strike(0);
            }
            instrument->nodeOutputs = block >= 3 && block < 750;
            reference->render(stereo.data(), frames, true, nullptr, expectedNodes.data());
            check(instrument->process(process) == CLAP_PROCESS_CONTINUE, "Audio stopped");
            for (int i = 0; i < frames; ++i) {
                check(std::isfinite(left[i]) && std::abs(left[i] - stereo[2 * i]) < .00001f &&
                          std::abs(right[i] - stereo[2 * i + 1]) < .00001f,
                      "Audio differs from Thor");
                for (int j = 0; j < Nodes; ++j) {
                    const float expected = instrument->nodeOutputs ? expectedNodes[i * Nodes + j] : 0;
                    check(outputs[j][i] == expected, "Node audio differs from Thor monitor");
                }
                energy += double(left[i]) * left[i] + double(right[i]) * right[i];
            }
        }
        check(energy > 0, "Silent render");
        process.audio_outputs_count = 1;
        check(instrument->peakMicros.load() > 0, "Missing callback measurements");
        instrument->clearReport();
        check(!instrument->peakMicros.load() && !instrument->overBudget.load() &&
              !instrument->lostGestures.load(), "Timing counters did not clear");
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
            instrument->relayTouch(7, 120, 1u << 4);
            instrument->process(process);
            int firstLift = instrument->playTick();
            instrument->releaseRelay(1u << 7);
            check(instrument->take().lanes.at(RelayHold + 4).at(stamp) == 1 &&
                      instrument->take().lanes.at(RelayHold + 4).at(firstLift) == 0 &&
                      instrument->take().lanes.at(RelayHold + 7).rbegin()->second == 1,
                  "Lifting the first Relay contact released another row");
            instrument->process(process);
            instrument->releaseRelay();
            check(instrument->take().lanes.at(RelayHold + 7).rbegin()->second == 0,
                  "The last Relay contact remained held");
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
