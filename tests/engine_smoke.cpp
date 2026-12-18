#include "../native/fizr_scene.h"
#include "../native/fizr_capture.h"
#include "../native/fizr_analysis.h"

#include <cassert>
#include <cstdio>

using namespace fizr;

float block(Engine& engine, bool run = true) {
    std::array<float, 256 * 2> samples{};
    engine.render(samples.data(), 256, run);
    float peak = 0;
    for (float sample : samples) {
        assert(std::isfinite(sample) && std::abs(sample) <= .88001f);
        peak = std::max(peak, std::abs(sample));
    }
    return peak;
}

Patch starter(int octave = 0) {
    Patch patch{};
    for (int node = 0; node < Nodes; ++node) {
        patch[node * Nodes + node] = .76f;
        patch[node * Nodes + (node + Nodes - 1) % Nodes] = node & 1 ? -.23f : .23f;
        patch[NodeOffset + node * NodeStride] = node % 4;
        patch[NodeOffset + node * NodeStride + 1] = .66f;
        patch[NodeOffset + node * NodeStride + 2] = .49f;
        patch[NodeOffset + node * NodeStride + 3] = (node - 4) * .09f + octave * .1f;
        patch[NodeOffset + node * NodeStride + 4] = .52f;
    }
    std::fill_n(patch.begin() + MotionOffset, Routes, .62f);
    patch[Level] = .33f;
    patch[Regen] = .61f;
    patch[Depth] = .43f;
    patch[Rate] = .44f;
    patch[Shape] = 1;
    return patch;
}

void checkMonitorMix(int rate) {
    Engine dry, processed;
    WireScope scopeA, scopeB;
    scopeA.prepare(rate);
    scopeB.prepare(rate);
    auto patch = starter();
    dry.prepare(rate);
    processed.prepare(rate);
    dry.startScene(patch);
    processed.startScene(patch);
    std::array<float, 512> a{}, b{};
    auto render = [&] {
        dry.render(a.data(), 256, true, &scopeA);
        processed.render(b.data(), 256, true, &scopeB);
    };
    render();
    assert(a == b);
    patch[Filter] = 1;
    patch[Cutoff] = .15f;
    patch[Wet] = 1;
    processed.setPatch(patch);
    for (int i = 0; i < 40; ++i) render();
    assert(a != b);
    patch[Filter] = 2;
    processed.setPatch(patch);
    for (int i = 0; i < 40; ++i) render();
    patch[Solo + 3] = 1;
    patch[Mute + 3] = 1;
    processed.setPatch(patch);
    for (int i = 0; i < rate / 256; ++i) render();
    for (auto sample : b) assert(std::abs(sample) < .00001f);
    ScopeFrame wiresA{}, wiresB{};
    assert(scopeA.read(wiresA) && scopeB.read(wiresB) && wiresA == wiresB);
    assert(std::any_of(wiresA.begin(), wiresA.end(), [](float sample){ return std::abs(sample) > .0001f; }));
    patch[Mute + 3] = 0;
    processed.setPatch(patch);
    for (int i = 0; i < 25; ++i) render();
    assert(std::any_of(b.begin(), b.end(), [](float sample){ return std::abs(sample) > .00001f; }));
}

void checkNodeInserts(int rate) {
    NodeInsert slot;
    slot.reset(rate);
    std::array<float, NodeInsert::Stride> settings{};
    for (int type = NodeInsert::Wool; type <= NodeInsert::Throat; ++type) {
        const int macro = NodeInsert::Macros + (type - 1) * 3;
        settings[macro] = .75f; settings[macro + 1] = .66f; settings[macro + 2] = .8f;
    }
    float previous = .2f;
    for (int type : {1, 3, 2, 4, 0}) {
        settings[NodeInsert::Kind] = type;
        slot.set(settings.data(), false);
        for (int i = 0; i < rate / 12; ++i) {
            const float current = slot.process(.2f);
            assert(std::isfinite(current) && std::abs(current) <= 1.f);
            assert(std::abs(current - previous) < .025f);
            previous = current;
        }
    }
    assert(previous == .2f);
    // Compare actual audio with the inserted node muted. Only its wire can carry the change.
    auto patch = starter();
    std::fill_n(patch.begin(), Routes, 0.f);
    patch[1 * Nodes] = 1.f;
    patch[Shape] = 0;
    patch[Solo + 1] = 1;
    for (int type = NodeInsert::Wool; type <= NodeInsert::Throat; ++type) {
        Engine dry, wet;
        dry.prepare(rate); wet.prepare(rate);
        patch[InsertOffset] = type;
        std::copy(settings.begin() + NodeInsert::Macros, settings.end(), patch.begin() + InsertOffset + NodeInsert::Macros);
        patch[InsertOffset + NodeInsert::Bypass] = 1;
        dry.startScene(patch);
        patch[InsertOffset + NodeInsert::Bypass] = 0;
        wet.startScene(patch);
        std::array<float, 512> a{}, b{};
        double difference = 0;
        for (int j = 0; j < 18; ++j) {
            dry.render(a.data(), 256, true); wet.render(b.data(), 256, true);
            for (size_t i = 0; i < a.size(); ++i) difference += std::abs(a[i] - b[i]);
        }
        assert(difference > .01);
        patch[InsertOffset] = 0;
        wet.startScene(patch);
        patch[InsertOffset] = type;
        patch[InsertOffset + NodeInsert::Bypass] = 1;
        dry.startScene(patch);
        wet.render(a.data(), 256, true); dry.render(b.data(), 256, true);
        assert(a == b);
    }

    // An insert switch is a step. Macro lanes interpolate even when their type is dormant.
    const int id = InsertOffset + 7 * NodeInsert::Stride;
    ClipPacket packet{};
    packet[0] = 1000; packet[1] = 4;
    const std::array<float,12> points{float(id),0,1,float(id),2048,4,
        float(id+NodeInsert::Macros),0,0,float(id+NodeInsert::Macros),2048,1};
    std::copy(points.begin(), points.end(), packet.begin()+2);
    ControlClip clip;
    clip.load(packet, 1); clip.apply(patch, 1024);
    assert(patch[id] == 1 && patch[id+NodeInsert::Macros] == .5f);
    clip.apply(patch, 2048);
    assert(patch[id] == 4);

    // Stress all eight slots while changing processors faster than a selector fade.
    Engine network;
    patch = starter(); patch[Level] = 1; patch[Regen] = 1;
    network.prepare(rate); network.startScene(patch);
    for (int j = 0; j < 320; ++j) {
        for (int n = 0; n < Nodes; ++n) {
            const int base = InsertOffset + n * NodeInsert::Stride;
            patch[base] = 1 + (n + j / ((j % 7 == 0) ? 2 : 15)) % 4;
            patch[base + NodeInsert::Trim] = 6;
            std::fill_n(patch.begin() + base + NodeInsert::Macros, 12, 1.f);
        }
        network.setPatch(patch); block(network);
    }
}

void checkSendEffects(int rate) {
    SendEffects fx;
    fx.prepare(rate);
    fx.settings(125, .5f, 1, 1, 1, 1, 1350, 0, .55f, .8f, 1, true);
    for (int i = 0; i <= rate / 4; ++i) {
        float l = 0, r = 0;
        fx.process(i == 0 ? 1.f : 0.f, 0, 0, 0, l, r);
        if (i < rate / 8) assert(l == 0 && r == 0);
        if (i == rate / 8) assert(std::abs(l - .505f) < .00001f && r == 0);
        if (i == rate / 4) assert(std::abs(r - .505f * .505f * .5f) < .00001f);
    }
    fx.reset();
    double early = 0, late = 0, difference = 0;
    for (int i = 0; i < rate * 2; ++i) {
        float l = 0, r = 0;
        fx.process(0, 0, i == 0 ? 1.f : 0.f, 0, l, r);
        assert(std::isfinite(l) && std::isfinite(r));
        if (i < rate) early += l*l + r*r;
        else late += l*l + r*r;
        difference += std::abs(l-r);
    }
    assert(early > .01 && late > 0 && late < early && difference > .1);
    fx.reset();
    float l = 0, r = 0;
    for (int i = 0; i < rate / 2; ++i) fx.process(0, 0, 0, 0, l, r);
    assert(l == 0 && r == 0);

    // Verify the per-node tap and mute in the actual renderer.
    Engine dry, wet;
    dry.prepare(rate);
    wet.prepare(rate);
    auto patch = starter();
    patch[DelayMs] = 10;
    patch[DelayReturn] = 1;
    for (bool muted : {false, true}) {
        patch[Mute + 3] = muted ? 1.f : 0.f;
        patch[DelaySend + 3] = 0;
        dry.startScene(patch);
        patch[DelaySend + 3] = 1;
        wet.startScene(patch);
        bool differs = false;
        for (int block = 0; block < 35; ++block) {
            std::array<float, 512> a{}, b{};
            dry.render(a.data(), 256, true);
            wet.render(b.data(), 256, true);
            if (a != b) differs = true;
        }
        assert(differs == !muted);
    }
}

void checkPausedReturns(int rate) {
    for (int effect = 0; effect < 3; ++effect) {
        SceneMixer mixer;
        mixer.prepare(rate);
        auto patch = starter();
        patch[DelayMs] = 275;
        patch[DelayReturn] = patch[VerbReturn] = 1;
        patch[DelayTone] = .58f;
        patch[VerbTone] = .55f;
        patch[VerbWidth] = .8f;
        patch[VerbType] = effect == 2;
        patch[Decay] = 1350;
        patch[effect == 0 ? DelaySend : VerbSend] = 1;
        mixer.setPatch(patch, 13);
        mixer.reseed();
        std::array<float, 256> stereo{};
        for (int i = 0; i < rate / 6; i += 128) mixer.render(stereo.data(), 128, true);
        const float phase = mixer.readout()[Routes];
        float peak = 0;
        for (int i = 0; i < rate / 2; i += 128) {
            mixer.render(stereo.data(), 128, false);
            if (i >= rate / 5)
                for (float v : stereo) peak = std::max(peak, std::abs(v));
        }
        assert(peak > .00001f && mixer.readout()[Routes] == phase);
        mixer.resetSignal();
        mixer.render(stereo.data(), 128, false);
        for (float v : stereo) assert(v == 0);
    }
}

void checkWireScope(int rate) {
    Engine network, reference;
    WireScope scope;
    ScopeFrame trace;
    auto patch = starter();
    std::fill_n(patch.begin(), Routes, 0.f);
    patch[Shape] = 0;
    patch[0] = .76f;
    patch[Nodes] = .35f;
    patch[2 * Nodes] = -.35f;
    network.prepare(rate);
    reference.prepare(rate);
    scope.prepare(rate);
    for (auto* engine : {&network, &reference}) {
        engine->setPatch(patch);
        engine->reseed();
    }

    std::array<float, 256 * 2> measured{}, silentTelemetry{};
    for (int i = 0; i < 12; ++i) {
        network.render(measured.data(), 256, true, &scope);
        reference.render(silentTelemetry.data(), 256, true);
        assert(measured == silentTelemetry);
    }
    assert(scope.read(trace));
    float peak = 0;
    for (int i = 0; i < ScopeSamples; ++i) {
        float positive = trace[Nodes * ScopeSamples + i];
        float negative = trace[2 * Nodes * ScopeSamples + i];
        assert(std::isfinite(positive) && positive == -negative);
        assert(trace[(2 * Nodes + 1) * ScopeSamples + i] == 0.f);
        peak = std::max(peak, std::abs(positive));
    }
    assert(peak > .0001f);

    scope.reset();
    assert(scope.read(trace));
    for (float sample : trace) assert(sample == 0.f);
}

void checkCrossfade(int rate) {
    Engine outgoing, incoming;
    SceneMixer mixer;
    const int fade = rate / 100;
    auto a = starter();
    auto b = a;
    a[0] = .65f;
    b[0] = -.65f;
    b[Shape] = 2;
    b[NodeOffset + 1] = .29f;
    outgoing.prepare(rate);
    incoming.prepare(rate);
    mixer.prepare(rate);
    outgoing.setPatch(a);
    outgoing.reseed();
    mixer.setPatch(a);
    mixer.reseed();
    std::array<float, 256> from{}, to{}, actual{};
    for (int i = 0; i < 40; ++i) {
        outgoing.render(from.data(), 128, true);
        mixer.render(actual.data(), 128, true);
        assert(from == actual);
    }
    incoming.startScene(b);
    mixer.recall(b, fade);
    for (int offset = 0; offset < fade; ) {
        const int frames = std::min(fade - offset, 128);
        assert(mixer.soundingDecks() == 2 && mixer.controls() == b);
        outgoing.render(from.data(), frames, true);
        incoming.render(to.data(), frames, true);
        mixer.render(actual.data(), frames, true);
        for (int i = 0; i < frames; ++i) {
            const float weight = static_cast<float>(offset + i) / fade;
            for (int ch = 0; ch < 2; ++ch) {
                const int j = 2 * i + ch;
                const float expected = from[j] * std::sqrt(1.f - weight) + to[j] * std::sqrt(weight);
                assert(std::abs(actual[j] - expected) < .00004f);
            }
        }
        offset += frames;
    }
    assert(mixer.soundingDecks() == 1 && mixer.controls() == b);
    mixer.recall(b, fade);
    assert(mixer.soundingDecks() == 1); // Consecutive steps with the same scene leave its signal running.
    incoming.render(to.data(), 128, true);
    mixer.render(actual.data(), 128, true);
    assert(to == actual);

    mixer.recall(a, fade);
    outgoing.render(from.data(), 128, true);
    incoming.render(to.data(), 128, true);
    mixer.render(actual.data(), 128, true);
    for (int i = 0; i < 128; ++i) {
        const float weight = static_cast<float>(i) / fade;
        for (int ch = 0; ch < 2; ++ch) {
            const int j = 2 * i + ch;
            assert(std::abs(actual[j] - (to[j] * std::sqrt(1.f - weight) + from[j] * std::sqrt(weight))) < .00004f);
        }
    }
    auto c = a;
    c[0] = .13f;
    mixer.recall(c, fade);
    for (int remaining = rate / 125 + fade; remaining > 0; ) {
        const int count = std::min(remaining, 128);
        mixer.render(actual.data(), count, true);
        remaining -= count;
    }
    assert(mixer.soundingDecks() == 1 && mixer.controls() == c);
}

void checkSceneTiming(int rate) {
    SceneMixer mixer;
    ScenePlayer player;
    mixer.prepare(rate);
    player.prepare(rate);
    auto a = starter();
    auto b = a;
    auto c = a;
    a[0] = .65f;
    b[0] = -.65f;
    c[0] = .12f;
    b[Shape] = 2;
    b[Level] = .88f;
    SceneProgram program;
    program.hertz = 40.f;
    program.length = 3;
    program.steps[0] = {a, 500};
    program.steps[1] = {b, 500};
    program.steps[2] = {c, 500};
    player.setProgram(program);
    mixer.setPatch(a);
    mixer.reseed();
    auto render = [&](int count) {
        std::array<float, 256> audio{};
        while (count > 0) {
            const int frames = std::min(count, 128);
            player.render(mixer, audio.data(), frames, .33f);
            for (int i = 0; i < frames * 2; ++i) assert(std::isfinite(audio[i]) && std::abs(audio[i]) <= .88001f);
            count -= frames;
        }
    };

    const int period = rate / 40;
    render(period);
    assert(player.step() == 0 && mixer.controls()[0] == .65f && mixer.soundingDecks() == 1);
    render(period);
    assert(player.step() == 1 && mixer.controls()[0] == -.65f && mixer.soundingDecks() == 2);
    assert(mixer.controls()[Shape] == 2.f && mixer.controls()[Level] == .33f);
    render(1);
    assert(player.step() == 2 && mixer.controls()[0] == .12f && mixer.soundingDecks() == 3);
    render(period - 1);
    assert(mixer.soundingDecks() == 2);
    render(1);
    assert(player.step() == 0 && mixer.controls()[0] == .65f && mixer.soundingDecks() == 3);
    for (int i = 0; i < 15; ++i) {
        render(period);
        assert(player.step() == (i + 1) % 3);
    }

    player.rewind();
    render(period / 2);
    std::array<float, 256> heldAudio{};
    for (int i = 0; i < period * 2; i += 128) {
        mixer.render(heldAudio.data(), 128, false);
        assert(player.step() == 0);
    }
    render(period - period / 2);
    assert(player.step() == 0);
    render(1);
    assert(player.step() == 1);

    // A new scene never interrupts all three layers at once during a live overlap.
    SceneMixer live;
    live.prepare(rate);
    live.setPatch(a);
    live.reseed();
    live.recall(b, rate);
    std::array<float, 256> audio{};
    live.render(audio.data(), 128, true);
    live.recall(c, rate);
    live.render(audio.data(), 128, true);
    auto d = c;
    d[0] = .2f;
    live.recall(d, rate);
    assert(live.controls()[0] == .12f);
    for (int i = 0; i < (rate / 250 + 127) / 128 + 1; ++i) live.render(audio.data(), 128, true);
    assert(live.controls()[0] == .2f);
}

void checkControlClip(int rate) {
    ClipLibrary clips;
    ClipPacket packet{};
    packet[0] = 250;
    packet[1] = 2;
    packet[2] = 0;
    packet[3] = 0;
    packet[4] = -.7f;
    packet[5] = 0;
    packet[6] = ClipTicks / 2;
    packet[7] = .7f;
    clips.edit(0, packet);
    packet[4] = .3f;
    packet[7] = -.3f;
    clips.edit(73, packet);
    clips.publish();
    SceneMixer mixer;
    mixer.useClips(clips.read());
    mixer.prepare(rate);
    const auto patch = starter();
    mixer.setPatch(patch, 0);
    mixer.reseed();
    auto render = [&](int count) {
        std::array<float, 128> audio{};
        while (count > 0) {
            const int frames = std::min(count, 64);
            mixer.render(audio.data(), frames, true);
            count -= frames;
        }
    };

    const int period = rate / 4;
    render(1);
    assert(mixer.controls()[0] == -.7f);
    render(period * 3 / 4 - 1);
    assert(mixer.controls()[0] == .7f);
    render(period / 4 + 1);
    assert(mixer.controls()[0] == -.7f && mixer.clipTick() < 2);
    mixer.recall(patch, rate / 10, 73);
    render(1);
    assert(mixer.soundingDecks() == 2 && mixer.controls()[0] == .3f);
    packet[1] = 0;
    clips.edit(73, packet);
    clips.publish();
    mixer.useClips(clips.read());
    render(64);
    assert(mixer.controls()[0] == patch[0]);
}

void checkRingPan() {
    auto patch = starter();
    const auto legacy = nodePan(patch, 0);
    assert(std::abs(legacy.left - .78f) < .0001f && std::abs(legacy.right - .22f) < .0001f);
    patch[PanMode] = 1;
    for (int node = 0; node < Nodes; ++node) patch[PanSlot + node] = static_cast<float>(node);
    for (int angle : {0, 31, 90, 179, 359}) {
        patch[PanRotation] = static_cast<float>(angle);
        for (int node = 0; node < Nodes; ++node) {
            const auto a = nodePan(patch, node);
            const auto opposite = nodePan(patch, (node + Nodes / 2) % Nodes);
            assert(std::abs(a.left * a.left + a.right * a.right - .5f) < .00001f);
            assert(std::abs(a.left - opposite.right) < .0001f);
        }
    }
    patch[PanRotation] = 0;
    assert(nodePan(patch, 2).left < .0001f);
    std::swap(patch[PanSlot + 2], patch[PanSlot + 6]);
    assert(nodePan(patch, 6).left < .0001f && nodePan(patch, 2).right < .0001f);
}

void checkMotionResponses(int rate) {
    auto patch = starter();
    patch[0] = .76f;
    patch[MotionOffset] = patch[Depth] = patch[Rate] = 1.f;
    for (int response = 0; response <= 2; ++response) {
        Engine engine;
        engine.prepare(rate);
        patch[Response] = response;
        engine.setPatch(patch);
        engine.reseed();
        float low = 1.f, high = -1.f;
        for (int i = 0; i < rate / 512; ++i) {
            block(engine);
            if (i < rate / 2560) continue;
            const float gain = engine.readout()[0];
            low = std::min(low, gain);
            high = std::max(high, gain);
        }
        assert(high > .56f);
        if (response == 0) assert(low > .10f);
        if (response == 1) assert(low < -.50f);
        if (response == 2) assert(low >= 0.f && low < .01f);
    }

    // MOD wire brightness uses the same signed, normalized route gain that mixes the audio.
    patch[Shape] = 2;
    patch[Hold] = 1;
    patch[Response] = 1;
    patch[0] = -.8f;
    patch[1] = -.9f;
    const float base = patch[0] * (1.45f / (1.7f + .23f));
    Engine held;
    held.prepare(rate);
    for (float weight : {-1.f, 0.f, 1.f}) {
        patch[MotionOffset] = weight;
        held.startScene(patch);
        // At phase zero the chase is centered on route zero. Full negative SWING inverts it.
        const float expected = weight < 0.f ? -base : base;
        assert(std::abs(held.readout()[0] - expected) < .00001f);
        block(held);
        assert(std::abs(held.readout()[0] - expected) < .00001f);
    }
    patch[MotionOffset] = -1.f;
    patch[Response] = 2;
    held.setPatch(patch);
    for (int i = 0; i < rate / 2048; ++i) block(held);
    assert(std::abs(held.readout()[0]) < .00001f);
    patch[Shape] = 0;
    held.startScene(patch);
    assert(std::abs(held.readout()[0] - base) < .00001f);
    patch[Shape] = 1;
    patch[Depth] = 0;
    held.startScene(patch);
    assert(std::abs(held.readout()[0] - base) < .00001f);
    patch[Hold] = 0;
    Engine standard, fast;
    standard.prepare(rate);
    fast.prepare(rate);
    patch[Response] = 0;
    patch[Rate] = 0.f;
    standard.setPatch(patch);
    patch[Fast] = 1.f;
    fast.setPatch(patch);
    block(standard);
    block(fast);
    assert(std::abs(fast.readout()[Routes] / standard.readout()[Routes] - 8.f) < .001f);
}

void checkCaptureTap() {
    CaptureQueue queue;
    queue.enable(true);
    std::array<float, (CaptureQueue::BlockFrames + 2) * 2> stereo{};
    stereo[0] = -.5f;
    stereo[1] = .25f;
    stereo[CaptureQueue::BlockFrames * 2] = 1.f;
    stereo[CaptureQueue::BlockFrames * 2 + 1] = -1.f;
    queue.write(stereo.data(), static_cast<int>(stereo.size() / 2), 48000, 100000);
    CaptureQueue::Block block;
    assert(queue.read(block) && block.frames == CaptureQueue::BlockFrames && block.rate == 48000);
    assert(block.samples[0] == -16384 && block.samples[1] == 8192 && block.timeUs == 100000);
    assert(queue.read(block) && block.frames == 2 && block.timeUs == 121333);
    assert(block.samples[0] == 32767 && block.samples[1] == -32768);
    assert(!queue.read(block));
    for (int i = 0; i < 300; ++i) queue.write(stereo.data(), 1, 48000, i);
    assert(queue.drops() > 0);
    queue.enable(false);
    assert(!queue.enabled());
    queue.enable(true);
    assert(queue.drops() == 0 && !queue.read(block));
}

void checkAnalysisTap(int rate) {
    AnalysisTap tap;
    tap.prepare(rate);
    tap.enable(true);
    const int frames = rate == 48000 ? 2048 : 4096;
    std::array<float, AnalysisTap::MaxFrames * 2> stereo{};
    stereo[2] = -.375f;
    stereo[3] = .625f;
    stereo[frames * 2 - 1] = -.75f;
    const auto window = [&](const float* signal, int count) {
        assert(count == frames && std::equal(signal, signal + count * 2, stereo.begin()));
    };
    tap.write(stereo.data(), 16);
    assert(tap.read(window) == 0);
    tap.write(stereo.data() + 32, frames - 16);
    assert(tap.read(window) == frames);
    tap.write(stereo.data(), 32);
    tap.enable(false);
    assert(tap.read(window) == 0);
    tap.enable(true);
    for (int i = 0; i <= AnalysisTap::Capacity; ++i) tap.write(stereo.data(), frames);
    for (int i = 0; i < AnalysisTap::Capacity; ++i) assert(tap.read(window) == frames);
    assert(tap.read(window) == 0);
}

void checkFractureAccent(int rate) {
    Patch patch{};
    patch[Level] = .6f;
    patch[NodeOffset] = 2; // Isolate one Shift node from the rest of the matrix.
    patch[NodeOffset + 1] = 1.f;
    patch[NodeOffset + 2] = .5f;
    patch[NodeOffset + 3] = .45f;
    patch[NodeOffset + 4] = .5f;

    auto pulseEnergy = [&](bool fracture) {
        Engine engine;
        engine.prepare(rate);
        engine.setPatch(patch);
        for (int i = 0; i < 24; ++i) block(engine);
        engine.strike(1u, fracture);
        double energy = 0;
        std::array<float, 2> sample{};
        for (int i = 0; i < 17 * rate / 1000; ++i) {
            engine.render(sample.data(), 1, true);
            if (i >= 8 * rate / 1000) energy += sample[0] * sample[0] + sample[1] * sample[1];
        }
        return energy;
    };

    // The stronger pulse should remain stronger halfway through the former gain dip.
    const double strike = pulseEnergy(false);
    assert(strike > 0 && pulseEnergy(true) > strike * 1.35);
}

void checkLiveConnectionFade(int rate) {
    Engine engine;
    engine.prepare(rate);
    Patch patch{};
    patch[Shape] = 3;
    patch[Response] = 2;
    engine.setPatch(patch);
    constexpr int route = 3;
    const int fade = rate * 80 / 1000;
    std::array<float, 20000> stereo{};
    patch[route] = .8f;
    engine.setPatch(patch, fade);
    engine.render(stereo.data(), fade / 4, true);
    assert(engine.readout()[route] > .13f && engine.readout()[route] < .23f);
    engine.render(stereo.data(), fade, true);
    assert(engine.readout()[route] > .79f);

    patch[route] = 0;
    engine.setPatch(patch, fade);
    engine.render(stereo.data(), fade / 2, true);
    assert(engine.readout()[route] > .36f && engine.readout()[route] < .46f);

    // An edit during the fade starts from the current gain.
    patch[route] = -.8f;
    engine.setPatch(patch, fade);
    engine.render(stereo.data(), 1, true);
    assert(engine.readout()[route] > .35f);
    engine.render(stereo.data(), fade, true);
    assert(engine.readout()[route] < -.74f);

    patch[route] = 0;
    engine.setPatch(patch, fade * 5);
    engine.render(stereo.data(), fade, true);
    assert(engine.readout()[route] < -.62f); // Still fading through a 400 ms removal.
    patch[route] = .8f;
    engine.setPatch(patch, 0);
    engine.render(stereo.data(), fade / 4, true);
    assert(engine.readout()[route] > .79f); // Zero cancels the old ramp at the new edit.

    // Playback and scene patch changes still have the existing fast response.
    engine.render(stereo.data(), fade / 4, true);
    patch[route] = 0;
    engine.setPatch(patch);
    engine.render(stereo.data(), fade / 4, true);
    assert(std::abs(engine.readout()[route]) < .001f);
}

void checkRandomizedRouteFade(int rate) {
    Engine engine;
    engine.prepare(rate);
    Patch patch{};
    patch[Shape] = 1;
    patch[Hold] = 1;
    patch[Response] = 2;
    patch[Depth] = 1;
    constexpr int route = 0;
    patch[route] = .8f;
    engine.setPatch(patch);
    const int fade = rate * 80 / 1000;
    std::array<float, 20000> stereo{};
    engine.render(stereo.data(), fade, true);

    patch[route] = -.8f;
    engine.setPatch(patch, fade, true);
    engine.render(stereo.data(), fade / 4, true);
    assert(engine.readout()[route] > .36f && engine.readout()[route] < .48f);
    engine.render(stereo.data(), fade, true);
    assert(engine.readout()[route] < -.79f);

    // A modulation-only edit on an existing gate fades toward the new amount.
    patch[MotionOffset + route] = -1.f;
    engine.setPatch(patch, fade, true);
    engine.render(stereo.data(), fade / 2, true);
    assert(engine.readout()[route] > -.46f && engine.readout()[route] < -.36f);
    engine.render(stereo.data(), fade, true);
    assert(std::abs(engine.readout()[route]) < .001f);

    // Adjusting the same route by hand keeps the original fast trim response.
    patch[MotionOffset + route] = 0.f;
    engine.setPatch(patch, fade);
    engine.render(stereo.data(), fade / 4, true);
    assert(engine.readout()[route] < -.79f);
}

int main() {
    checkCaptureTap();
    checkRingPan();
    for (int rate : {48000, 96000}) {
        checkAnalysisTap(rate);
        checkMonitorMix(rate);
        checkNodeInserts(rate);
        checkSendEffects(rate);
        checkPausedReturns(rate);
        checkWireScope(rate);
        checkCrossfade(rate);
        checkSceneTiming(rate);
        checkControlClip(rate);
        checkFractureAccent(rate);
        checkLiveConnectionFade(rate);
        checkRandomizedRouteFade(rate);
        checkMotionResponses(rate);
        Engine network;
        network.prepare(rate);
        auto patch = starter();
        network.setPatch(patch);
        assert(block(network, false) == 0);
        network.reseed();
        float peak = 0, later = 0;
        for (int i = 0; i < rate * 3 / 256; ++i) {
            float value = block(network);
            peak = std::max(peak, value);
            if (i >= rate * 2 / 256) later = std::max(later, value);
        }
        assert(peak > .006f && later > .002f);
        auto meter = network.readout();
        for (int i = 0; i < Nodes; ++i) assert(meter[MeterOffset + i] > .0001f);
        assert(meter[0] > 0 && meter[Nodes] < 0 && meter[3] == 0);
        const float firstGain = meter[0];
        for (int i = 0; i < 35; ++i) block(network);
        assert(std::abs(network.readout()[0] - firstGain) > .005f);
        patch[Hold] = 1;
        network.setPatch(patch);
        float phase = network.readout()[Routes];
        for (int i = 0; i < 64; ++i) block(network);
        assert(network.readout()[Routes] == phase);

        std::fill(patch.begin(), patch.begin() + Routes, 0);
        network.setPatch(patch);
        for (int i = 0; i < rate / 256; ++i) block(network);
        for (int i = 0; i < Routes; ++i) assert(std::abs(network.readout()[i]) < .0001f);

        network.resetSignal();
        assert(block(network, false) == 0);
        network.strike(1u << 1, true);
        peak = 0;
        for (int i = 0; i < 35; ++i) peak = std::max(peak, block(network));
        assert(peak > .001f);
        for (int i = 0; i < rate / 256; ++i) block(network, false);
        assert(block(network, false) == 0);

        // Every crosspoint can be patched at full weight without overrunning the shared limiter.
        patch = starter(1);
        patch[Level] = patch[Regen] = patch[Depth] = 1;
        for (int i = 0; i < Routes; ++i) patch[i] = i % 3 == 0 ? -1.f : 1.f;
        network.setPatch(patch);
        network.reseed();
        for (int i = 0; i < 400; ++i) block(network);
        std::printf("%d Hz · signed routes, scopes, odd-step overlap, scene clock and control clips, motion responses, hold, fracture, pause and bounded output\n", rate);
    }
}
