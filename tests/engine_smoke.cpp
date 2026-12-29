#include "../native/fizr_scene.h"
#include "../native/fizr_capture.h"
#include "../native/fizr_analysis.h"

#include <cassert>
#include <cstdio>
#include <fstream>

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

// A silent gap can be the entire delay time. Output must continue until the
// circulating signal decays, including repeats beyond the old 50-second cutoff.
static void checkLongEcho(int rate) {
    SendEffects fx;
    fx.prepare(rate);
    fx.settings(2000,.88f,1,.9f,0,0,120,0,.5f,1,0,true);
    float peak=0;
    for(int frame=0;frame<=53*rate;frame++) {
        float left=0,right=0;
        fx.process(frame<rate/100 ? .5f : 0.f,0,0,0,left,right);
        if(frame>51*rate) peak=std::max(peak,std::abs(left));
    }
    assert(peak>.005f);
    fx.reset();
    fx.settings(190,0,1,.6f,0,0,120,0,.5f,1,0,true);
    for(int frame=0;frame<3*rate;frame++) {
        float l=0,r=0; fx.process(frame==0?.5f:0.f,0,0,0,l,r);
        if(frame==rate/10) assert(fx.ringing());
    }
    assert(!fx.ringing());
}
static void checkReverbDrain(int rate) {
    for(int room : {0,1}) {
        SendEffects tail, reference;
        for(auto* fx : {&tail,&reference}) {
            fx->prepare(rate);
            fx->settings(100,0,0,.5f,0,room,2200,100,.6f,.9f,1,true);
        }
        float latePeak=0;
        for(int i=0;i<8*rate;i++) {
            // A subaudible input keeps the reference tank running indefinitely.
            const float input=i<rate/10 ? .4f*std::sin(i*.13f) : 0.f;
            float l=0,r=0,refL=0,refR=0;
            tail.process(0,0,input,input,l,r);
            reference.process(0,0,i<rate/10 ? input : 2.e-9f,input,refL,refR);
            if(i>rate/2) latePeak=std::max({latePeak,std::abs(l),std::abs(r)});
            assert(std::abs(refL-l)<.000005f && std::abs(refR-r)<.000005f);
        }
        assert(latePeak>.00005f && !tail.ringing());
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

    // Replace the selected clip of a sounding scene. An edit in the same
    // variant retains phase. A different variant starts with its tick-zero value.
    packet[1] = 2;
    clips.edit(73, packet, 3);
    clips.publish(); mixer.useClips(clips.read()); render(1);
    assert(mixer.playingClipVariant()==3 && mixer.controls()[0]==.3f && mixer.clipTick()<2);
    render(period/2);
    clips.edit(73, packet, 3);
    clips.publish(); mixer.useClips(clips.read()); render(1);
    assert(mixer.clipTick()>=ClipTicks/2 && mixer.controls()[0]==-.3f);
    packet[2] = packet[5] = MotionOffset;
    clips.edit(73, packet, 1);
    clips.publish(); mixer.useClips(clips.read()); render(1);
    assert(mixer.playingClipVariant()==1 && mixer.clipTick()<2 && mixer.controls()[0]==patch[0]);
    assert(mixer.controls()[MotionOffset]==.3f);
    packet[0]=4000; packet[1]=0;
    clips.edit(73,packet,2);
    clips.publish(); mixer.useClips(clips.read()); render(64);
    assert(mixer.playingClipVariant()==2 && mixer.playingClipSlot()==-1 && mixer.controls()[MotionOffset]==patch[MotionOffset]);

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

void checkNodeAnalysis(int rate) {
    AnalysisWindows<Nodes> tap;
    tap.prepare(rate);
    tap.enable(true);
    // Compare monitor-on and monitor-off rendering across arbitrary chunk boundaries and a scene fade.
    auto baseline = std::make_unique<SceneMixer>(), metered = std::make_unique<SceneMixer>();
    baseline->prepare(rate);
    metered->prepare(rate);
    metered->monitorNodes(&tap);
    auto patch = starter();
    for (int n=0; n<Nodes; ++n) patch[Mute+n] = n==2 ? 0.f : 1.f;
    for (auto* mixer : {baseline.get(),metered.get()}) { mixer->setPatch(patch); mixer->strike(1u<<2,false); }
    std::array<float, 394> dry{}, monitored{};
    int windows=0;
    auto checkBlock = [&](const float* values,int frames) {
        float loud=0;
        for(int i=0;i<frames;i++) for(int n=0;n<Nodes;n++) {
            if(n==2) loud=std::max(loud,std::abs(values[i*Nodes+n]));
            else if(windows>4) assert(std::abs(values[i*Nodes+n])<.00001f);
        }
        assert(loud>.00001f);
        windows++;
    };
    for (int b=0;b<170;b++) {
        if(b==96) {
            patch[NodeOffset+2*NodeStride+3]+=.15f;
            baseline->recall(patch,rate/9,1); metered->recall(patch,rate/9,1);
        }
        baseline->render(dry.data(),197,true);
        metered->render(monitored.data(),197,true);
        assert(dry==monitored);
        tap.read(checkBlock);
    }
    assert(windows>=8);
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

void checkNetworkExtensions(int rate) {
    float peak=0;
    auto patch=starter();
    std::fill_n(patch.begin(),Routes,0.f); patch[Shape]=0;
    patch[Mute]=1; patch[BusSend]=1; patch[BusDest]=2; patch[BusInsert]=NodeInsert::Wool;
    patch[BusInsert+NodeInsert::Macros]=.75f; patch[BusInsert+NodeInsert::Macros+2]=1;
    Engine dry,wet;
    dry.prepare(rate); wet.prepare(rate); dry.setPatch(patch);
    patch[BusReturn]=-.85f; wet.setPatch(patch);
    wet.strike(1,false);dry.strike(1,false);
    peak=0;
    for(int i=0;i<25;i++){assert(block(dry)==0);peak=std::max(peak,block(wet));}
    assert(peak>.00001f);
    wet.resetSignal(); assert(block(wet)==0);

    patch=starter(); std::fill_n(patch.begin(),Routes,0.f); patch[0]=.76f;
    patch[Shape]=0; patch[ReactDepth]=1;patch[Threshold]=.10f;
    patch[AttackMs]=3;patch[ReleaseMs]=90;patch[React]=1;
    dry.prepare(rate);dry.setPatch(patch);
    for(int i=0;i<10;i++) block(dry);
    assert(dry.readout()[0]==0);
    dry.strike(1,false);
    for(int i=0;i<5;i++) block(dry);
    assert(dry.readout()[0]>.02f && dry.readout()[3]==0);
    patch[React]=2;dry.setPatch(patch);dry.resetSignal();
    for(int i=0;i<60;i++) block(dry);
    assert(dry.readout()[0]>.73f);
    patch[React]=3;dry.setPatch(patch);
    for(int i=0;i<100;i++) block(dry);
    assert(dry.readout()[0]<.001f);
    dry.strike(1,false);
    for(int i=0;i<6;i++) block(dry);
    assert(dry.readout()[0]>.02f);

    // Independent modes must alter actual sound, with the feedback matrix disconnected.
    for(int n:{1,2,3}) {
        patch=starter(); std::fill_n(patch.begin(),Routes,0.f);
        dry.prepare(rate);wet.prepare(rate);dry.setPatch(patch);
        auto d=patch.data()+detail(n,0);
        d[FissureFree]=d[ShiftFree]=1;d[BodyType]=1;d[RingTime]=890;d[Hardness]=.95f;d[Sensitivity]=.85f;
        d[ShiftHz]=-130;d[ShiftBody]=.8f;d[ShiftRegen]=.76f;
        wet.setPatch(patch);dry.strike(1u<<n,true);wet.strike(1u<<n,true);
        std::array<float,512>a{},b{};float difference=0;
        for(int k=0;k<30;k++){dry.render(a.data(),256,true);wet.render(b.data(),256,true);
            for(int i=0;i<512;i++) difference+=std::abs(a[i]-b[i]);}
        assert(difference>.02f);
    }

    // A previously empty scene has no stored clip packet at the default length.
    auto scene = std::make_unique<SceneMixer>();
    scene->prepare(rate);
    scene->setPatch(starter(), 3);
    std::array<float, 512> scratch{};
    scene->restartClip();
    for (int i = 0; i < 10; ++i) scene->render(scratch.data(), 256, true);
    assert(scene->clipTick() == ControlClip::tick(2560, 4 * rate));
    scene->render(scratch.data(), 256, false);
    assert(scene->clipTick() == ControlClip::tick(2560, 4 * rate));

    ClipPacket packet{};packet[0]=250;packet[1]=3;
    packet[2]=StrikeEvent;packet[3]=0;packet[4]=2;
    packet[5]=FractureEvent;packet[6]=1024;packet[7]=4;
    packet[8]=CutEvent;packet[9]=3072;packet[10]=6;
    ControlClip clip;clip.load(packet,1);
    patch=starter(); patch[detail(1,Armed)]=patch[detail(2,Armed)]=1;
    for(int n:{1,2}) {patch[detail(n,CutMix)]=1;patch[detail(n,Lookback)]=80;patch[detail(n,CutLength)]=50;}
    Engine manual,timeline; manual.prepare(rate); timeline.prepare(rate); manual.setPatch(patch); timeline.setPatch(patch);
    const int period=clip.frames(rate);
    std::vector<float>a(4*period),b(4*period);
    for(int lap=0;lap<2;lap++){
        int pos=0;
        while(pos<period){
            int count=clip.playEvents(timeline,pos,period,std::min(127,period-pos));
            assert(count>0);
            timeline.render(&b[(lap*period+pos)*2],count,true);pos+=count;
        }
        for(int q=0;q<4;q++){
            if(q==0) {
                manual.strike(2,false);
                manual.strike(2,false);  // Same sample as the hit from its newly captured clip.
            }
            if(q==1) manual.strike(4,true);
            if(q==3) manual.cut(6);
            int start=q*period/4,end=(q+1)*period/4;
            manual.render(&a[(lap*period+start)*2],end-start,true);
        }
    }
    assert(a==b);
}

static void checkBursts(int rate) {
    constexpr int hits = 4, gapMs = 23;
    const int gap = (rate * gapMs + 500) / 1000;
    const unsigned mask = (1u << 1) | (1u << 2);
    auto patch = starter();
    for (int n : {1, 2}) {
        patch[detail(n, Armed)] = 1; patch[detail(n, CutMix)] = 1;
        patch[detail(n, Lookback)] = 38; patch[detail(n, CutLength)] = 24;
    }
    for (int kind = 0; kind < 3; ++kind) {
        const int id = BurstBase + 3 * (7 * (gapMs - BurstGapMin) + hits - 2) + kind;
        const int falling = id + 65 * 21 * BurstGaps;
        auto network = [&] {
            auto e = std::make_unique<Engine>();
            e->prepare(rate); e->startScene(patch);
            std::vector<float> history(2 * rate / 10);
            e->render(history.data(), int(history.size()/2), true);
            return e;
        };
        auto train = network(), manual = network(), recorded = network(), accented = network();
        ClipPacket packet{};
        packet[0] = 250; packet[1] = 1; packet[2] = falling; packet[3] = 0; packet[4] = mask;
        ControlClip clip; clip.load(packet, 1);
        train->gesture(id, mask);
        accented->gesture(falling, mask);
        const int length = (hits + 1) * gap;
        std::vector<float> a(length * 2), b(length * 2), c(length * 2), d(length * 2);
        for (int i = 0; i < hits + 1; ++i) {
            if (i < hits) manual->gesture(StrikeEvent + kind, mask);
            manual->render(&b[2 * i * gap], gap, true);
        }
        for (int i = 0; i < length;) {
            int n = clip.playEvents(*recorded, i, clip.frames(rate), std::min(107, length - i));
            assert(n > 0);
            recorded->render(&c[2*i], n, true);
            train->render(&a[2*i], n, true);
            accented->render(&d[2*i], n, true);
            i += n;
        }
        assert(a == b && c == d && (kind==2 ? c==a : c!=a));
        // Pause after only the first hit. Its pending repeats must not leak into Resume.
        train = network(); manual = network();
        train->gesture(id, mask); manual->gesture(StrikeEvent + kind, mask);
        train->render(a.data(), 1, false); manual->render(b.data(), 1, false);
        train->render(a.data(), length, true); manual->render(b.data(), length, true);
        assert(a == b);
    }
}

// The source is muted at its mixer strip. Only node 2 reaches the output.
// Compare splice-only with granular fracture while the same cuts run in both engines.
void checkGranularRouting(int rate) {
    for (int path = 0; path < 3; ++path) {
        auto patch = starter();
        std::fill_n(patch.begin(), Routes, 0.f);
        patch[Shape]=0; patch[Depth]=0; patch[Level]=.78f; patch[Regen]=.85f;
        patch[Mute]=1; patch[Solo+1]=1;
        patch[0]=.65f; patch[Nodes+1]=.65f;
        if (path==1) patch[Nodes]=.88f; // Source 1 -> destination 2.
        if (path==2) { patch[BusSend]=1; patch[BusDest]=1; patch[BusReturn]=.85f; }
        patch[PuckMask]=1; patch[PuckVoid]=0; patch[PuckRate]=.75f;
        patch[PuckSpace]=.7f; patch[PuckEdge]=.65f;
        Engine plain, grain;
        plain.prepare(rate); grain.prepare(rate);
        plain.startScene(patch); grain.startScene(patch);
        std::array<float,512> a{}, b{};
        for (int i=0; i<rate/256/2; ++i) {
            plain.render(a.data(),256,true); grain.render(b.data(),256,true);
            assert(a==b);
        }
        patch[PuckTouch]=1; plain.setPatch(patch);
        patch[PuckGrain]=1; grain.setPatch(patch);
        double difference=0;
        for (int i=0; i<rate/256; ++i) {
            plain.render(a.data(),256,true); grain.render(b.data(),256,true);
            for (size_t j=0; j<a.size(); ++j) {
                assert(std::isfinite(b[j]) && std::abs(b[j])<=.881f);
                difference+=std::abs(a[j]-b[j]);
            }
        }
        if (path==0) assert(difference==0);
        else assert(difference>rate*.0001);
    }
}

void checkPuckExpression(int rate) {
    const auto neutral=PuckShape::make(rate,.5f,.2f,.6f,.8f,.75f);
    const auto detailed=PuckShape::make(rate,.5f,.2f,.6f,.8f,.75f,.85f,.6f,.8f,1.f);
    assert(detailed.grainHop>neutral.grainHop && detailed.extraJitter>neutral.extraJitter);
    assert(detailed.reach>neutral.reach && detailed.grainSpeed==2.f);

    ClipLibrary clips; ClipPacket packet{};
    packet[0]=1000; packet[1]=3;
    const float points[]={PuckRate,0,.1f,PuckTouch,0,2,PuckWindow,0,.2f};
    std::copy_n(points,9,packet.begin()+2);
    clips.edit(0,packet); clips.publish();
    SceneMixer mixer;
    mixer.prepare(rate); mixer.useClips(clips.read());
    auto patch=starter();
    patch[PuckRate]=.8f; patch[PuckWindow]=.9f; patch[PuckTouch]=5;
    mixer.setPatch(patch,0);
    std::array<float,256> frames{};
    mixer.render(frames.data(),128,true);
    assert(mixer.controls()[PuckTouch]==7 && mixer.controls()[PuckRate]==.8f && mixer.controls()[PuckWindow]==.9f);
    patch[PuckTouch]=0;
    mixer.setPatch(patch,0); mixer.render(frames.data(),128,true);
    assert(mixer.controls()[PuckTouch]==2 && mixer.controls()[PuckRate]==.1f && mixer.controls()[PuckWindow]==.2f);
}

void checkFracturePucks(int rate) {
    auto patch = starter();
    patch[Regen] = .95f; patch[Level] = .75f;
    patch[DelayMs] = 29; patch[DelayReturn] = .8f; patch[VerbReturn] = .6f;
    patch[Decay] = 900; patch[Feedback] = 55;
    for (int n=0; n<Nodes; ++n) {
        patch[DelaySend+n] = .5f; patch[VerbSend+n] = .45f;
    }
    Engine reference, cut;
    reference.prepare(rate); cut.prepare(rate);
    reference.startScene(patch); cut.startScene(patch);
    std::array<float, 512> a{}, b{};
    for (int i=0; i<rate/256; ++i) {
        reference.render(a.data(),256,true); cut.render(b.data(),256,true);
        assert(a==b);
    }
    patch[PuckMask]=255; patch[PuckRate]=.55f; patch[PuckVoid]=1;
    patch[PuckEdge]=1; patch[PuckSpace]=1; patch[PuckTouch]=1; patch[PuckGrain]=1;
    cut.setPatch(patch);
    double dry=0, wet=0;
    // Every running node and the existing wet tails close on the first touch.
    for (int i=0; i<rate/35; ++i) {
        reference.render(a.data(),1,true); cut.render(b.data(),1,true);
        if (i>rate/100) { dry+=a[0]*a[0]+a[1]*a[1]; wet+=b[0]*b[0]+b[1]*b[1]; }
    }
    assert(dry > .001 && wet < dry*.12);
    std::printf("Fracture, sustained network at %d Hz: %.1f dB during first gap\n",
                rate, 10*std::log10(std::max(1e-15,wet)/dry));
    patch[PuckTouch]=0; cut.setPatch(patch);
    float reopened=0;
    for (int i=0; i<rate/256/2; ++i) reopened=std::max(reopened,block(cut));
    assert(reopened>.002f);

    // Splices read recent history. An untouched node stays sample-exact;
    // release returns even an inverted fragment to live input without a step.
    FractureCell cell;
    cell.prepare(3);
    auto shape=PuckShape::make(rate,1,0,.5f,.8f,0);
    float previous=0; double difference=0;
    for (int i=0; i<rate; ++i) {
        float input=.3f*std::sin(Tau*91.f*i/rate);
        bool enabled=i>=rate/4 && i<rate*3/4;
        float output=cell.process(input,enabled,shape);
        assert(std::isfinite(output) && std::abs(output-previous)<.04f);
        if (enabled) difference+=std::abs(output-input);
        if (i<rate/4 || i>rate*3/4+rate/40) assert(output==input);
        previous=output;
    }
    assert(difference>rate*.015);

    // Launch from empty history, wrap it repeatedly, change window lengths in flight
    // and verify that release restores unprocessed samples even from reverse grains.
    for (int pass=0; pass<2; ++pass) {
        cell.reset(3);
        previous=0;
        for (int i=0; i<rate; ++i) {
            bool active=i<rate*3/4;
            float input = pass == 0 ? .3f*std::sin(Tau*91.f*i/rate) : 0.f;
            auto p=PuckShape::make(rate, float((i/512)%2), 0, .78f, float((i/1024)%2), 1,
                                   float((i/768)%2), 1, 1, 1);
            float output=cell.process(input,active,p);
            assert(std::isfinite(output) && std::abs(output)<=.30001f);
            assert(std::abs(output-previous)<.065f);
            if (i>rate*3/4+rate/40 || pass==1) assert(output==input);
            previous=output;
        }
    }

    ClipPacket recorded{};
    recorded[0]=1000; recorded[1]=4;
    const float points[]={PuckRate,0,0, PuckRate,40,1, PuckTouch,0,0, PuckTouch,40,3};
    std::copy_n(points,12,recorded.begin()+2);
    ControlClip clip; clip.load(recorded,1);
    clip.apply(patch,20);
    assert(patch[PuckRate]==.5f && patch[PuckTouch]==0);
    clip.apply(patch,40);
    assert(patch[PuckTouch]==3);
}

// Advance one clock at a time. At 120 ms the previous 100 ms arrival lamp
// has cleared, so a fresh negative mark identifies exactly which node fired.
void checkHeldRelay(int rate) {
    const int interval=rate*120/1000;
    std::vector<float> out(interval*2);
    auto patch=starter();
    std::fill_n(patch.begin(),Routes,0.f);
    for (int n=0;n<5;n++) patch[(n+1)*Nodes+n]=.7f;
    patch[Nodes+5]=-.8f;  // 6 returns to 2.
    patch[RelayDelay]=120; patch[RelayHops]=3; patch[RelayHold]=1;
    Engine engine; engine.prepare(rate);
    const auto begin=[&] {
        engine.startScene(patch); engine.gesture(RelayEventBase+12,1);
        engine.render(out.data(),1,true);
    };
    const auto hop=[&](int target) {
        engine.render(out.data(),interval,true);
        auto data=engine.readout();
        for (int i=0;i<Nodes;i++) assert((data[RelayLights+i]<0)==(i==target));
    };
    begin();
    for (int n : {1,2,3,4,5,1,2,3}) hop(n);
    patch[RelayHold]=0; engine.setPatch(patch); hop(-1); hop(-1);
    begin();
    for (int n : {1,2,3,-1}) hop(n);

    // An open chain repeats from the held origin, including a one-hop phrase.
    patch[Nodes+5]=0; patch[Nodes*2+1]=0;
    patch[RelayHops]=1; patch[RelayHold]=1; begin();
    for (int n : {1,0,1,0,1}) hop(n);
    patch[RelayHops]=0; engine.setPatch(patch); hop(-1);
    patch[RelayHops]=1; engine.setPatch(patch); hop(-1);
    patch[Nodes]=0; patch[0]=1; begin(); hop(-1); hop(-1);

    // Two fingers own separate clocks on separate pairs. Releasing the first
    // must neither cancel the second nor leave the first firing.
    patch[Nodes]=.6f; patch[1]=-.6f;
    patch[7*Nodes+6]=.6f; patch[6*Nodes+7]=.6f;
    patch[RelayHold+6]=1;
    engine.startScene(patch); engine.gesture(RelayEventBase+12,65);
    engine.render(out.data(),1,true);
    for (int pass=0;pass<4;pass++) engine.render(out.data(),interval,true);
    patch[RelayHold]=0; engine.setPatch(patch); hop(7); hop(6);
    engine.render(out.data(),1,false);
    hop(-1);

    // Compare what leaves the mixer against hand-played gaps on the same
    // destination. Returning to a held PASS origin is acoustically transparent.
    {
        Engine played, manual, dry;
        auto live=starter(); std::fill_n(live.begin(),Routes,0.f);
        live[0]=live[Nodes+1]=.76f; live[Nodes]=.55f; live[1]=-.45f;
        live[Solo+1]=1; live[RelayHold]=1; live[RelayHops]=1;
        live[RelayMode]=RelayCell::Pass; live[RelayDelay]=120;
        played.prepare(rate); played.startScene(live);
        live[RelayHops]=0; live[RelayHold]=0;
        for (Engine* e : {&manual,&dry}) { e->prepare(rate); e->startScene(live); }
        std::vector<float> ref(out.size()), bypass(out.size());
        played.gesture(RelayEventBase+30,1);
        for (int beat=0;beat<7;beat++) {
            if (beat%2) manual.gesture(RelayEventBase+30,2);
            played.render(out.data(),interval,true);
            manual.render(ref.data(),interval,true);
            dry.render(bypass.data(),interval,true);
            assert(out==ref);
            if (beat==5) assert(out!=bypass);
        }
    }

    // A recall can reach audio in place of a touch-up. The fading scene must
    // sound just like a scene whose finger was explicitly released before recall.
    {
        auto live=starter(); live[RelayHops]=1; live[RelayDelay]=30; live[RelayHold]=1;
        SceneMixer handoff, released;
        for (auto* m : {&handoff,&released}) {
            m->prepare(rate); m->setPatch(live,0); m->reseed();
            m->gesture(RelayEventBase+12,1);
            m->render(out.data(),interval,true);
        }
        live[RelayHold]=0;
        released.setPatch(live,0);
        auto incoming=starter(2);
        for (auto* m : {&handoff,&released}) m->recall(incoming,4*interval,1);
        std::vector<float> reference(out.size());
        for (int i=0;i<4;i++) {
            handoff.render(out.data(),interval,true);
            released.render(reference.data(),interval,true);
            assert(out==reference);
        }
    }

    // Control Clip automation drives the same hop clock from a recorded hold.
    // At 480 ms a one-hop tap would have ended. At 600 ms the clip gate is up.
    patch[RelayHold+6]=0;
    SceneMixer mixer; mixer.prepare(rate);
    ClipPacket packet{}; packet[0]=1000; packet[1]=3;
    const float points[]={RelayHold,0,1, RelayHold,2048,0, RelayEventBase+12,0,1};
    std::copy_n(points,9,packet.begin()+2);
    ClipLibrary clips; clips.edit(0,packet); clips.publish();
    mixer.useClips(clips.read()); mixer.setPatch(patch,0);
    mixer.render(out.data(),1,true);
    for (int target : {1,0,1,0,-1}) {
        mixer.render(out.data(),interval,true);
        const auto data=mixer.readout();
        for (int i=0;i<Nodes;i++) assert((data[RelayLights+i]<0)==(i==target));
    }
}

void checkRelay(int rate) {
    const int frames=rate*30/1000;
    for (auto mode : {RelayCell::Gap, RelayCell::Catch, RelayCell::Fold, RelayCell::Pass}) {
        RelayCell cell;
        cell.prepare(rate);
        for (int i=0;i<frames;i++) cell.process(float(i)/frames,true);
        cell.strike(mode,frames,true,true);
        for (int i=0;i<frames*8;i++) {
            float value=cell.process(.75f,true);
            assert(std::isfinite(value) && value>=0 && value<=1);
            if (i==frames/4) {
                float expect=mode==RelayCell::Gap ? 0 : mode==RelayCell::Catch ? .25f : .75f;
                assert(std::abs(value-expect)<.001f);
            }
            if (i==frames/3 && mode==RelayCell::Fold)
                assert(std::abs(value-2.f/3)<.002f);
            if (mode==RelayCell::Gap && i>frames) assert(value==0);
        }
        for (int i=0;i<frames*3;i++) cell.process(.75f,false);
        assert(cell.process(.75f,false)==.75f);
    }

    // For a tap, PASS forwards the trigger. A stronger inverted wire beats a weaker positive
    // one. Do not revisit the origin or self, even on a closed feedback circuit.
    Engine engine; engine.prepare(rate);
    auto patch=starter(); std::fill_n(patch.begin(),Routes,0.f);
    patch[0]=1; patch[Nodes]=.3f; patch[Nodes*2]=-.8f;
    patch[2]=.9f; patch[Nodes*5+2]=.7f; patch[Nodes*5+5]=.9f;
    patch[RelayHops]=3; patch[RelayDelay]=30; patch[RelayMode]=RelayCell::Pass;
    engine.startScene(patch);
    std::vector<float> out(frames*2);
    engine.gesture(RelayEventBase+60,1);
    engine.render(out.data(),frames,true);
    assert(engine.readout()[RelayLights]==60 && engine.readout()[RelayLights+2]==0);
    engine.render(out.data(),frames,true);
    assert(engine.readout()[RelayLights+2]==-60 && engine.readout()[RelayLights+1]==0);
    engine.render(out.data(),frames,true);
    assert(engine.readout()[RelayLights+5]==-60);
    engine.render(out.data(),frames,true);
    assert(engine.readout()[RelayLights]==0); // Origin did not fire again.
    engine.render(out.data(),1,false);
    for (int n=0;n<Nodes;n++) assert(engine.readout()[RelayLights+n]==0);

    patch[RelayHops]=0;
    engine.startScene(patch);
    ClipPacket packet{}; packet[0]=1000; packet[1]=1;
    packet[2]=RelayEventBase+20; packet[3]=32; packet[4]=1;
    ControlClip clip; clip.load(packet,1);
    int at=32*rate/ClipTicks;
    assert(clip.playEvents(engine,0,rate,rate)==at);
    engine.render(out.data(),at,true);
    clip.playEvents(engine,at,rate,1);
    engine.render(out.data(),frames,true);
    engine.render(out.data(),1,true);
    assert(engine.readout()[RelayLights]==20 && engine.readout()[RelayLights+2]==0);

    // Pressing Record snapshots a held Catch at tick zero. Restarting the clip
    // must leave the actual sounding fragment and phase intact under the finger.
    {
        SceneMixer baseline, recording;
        auto live=starter();
        live[RelayMode]=RelayCell::Catch; live[RelayHold]=1;
        std::array<float,512> a{},b{};
        for (SceneMixer* m : {&baseline,&recording}) {
            m->prepare(rate); m->setPatch(live,0); m->reseed();
            for (int i=0;i<30;i++) m->render(a.data(),256,true);
            m->gesture(RelayEventBase+20,1);
            for (int i=0;i<17;i++) m->render(a.data(),256,true);
        }
        ClipLibrary library;
        packet[3]=0; library.edit(0,packet); library.publish(); recording.useClips(library.read());
        recording.restartClip();
        for (int i=0;i<40;i++) {
            baseline.render(a.data(),256,true); recording.render(b.data(),256,true);
            assert(a==b);
        }
    }
    // Muted source, only node 2 audible. Wire and internal FX must both
    // carry the interruption. A disconnected source must leave node 2 alone.
    for (int path=0;path<3;path++) {
        patch=starter(); std::fill_n(patch.begin(),Routes,0.f);
        patch[Mute]=1; patch[Solo+1]=1; patch[Shape]=0; patch[Level]=.78f; patch[Regen]=.85f;
        patch[0]=patch[Nodes+1]=.65f;
        if (path==1) patch[Nodes]=.88f;
        if (path==2) { patch[BusSend]=1; patch[BusReturn]=.85f; patch[BusDest]=1; }
        Engine plain, cut;
        plain.prepare(rate); cut.prepare(rate); plain.startScene(patch); cut.startScene(patch);
        std::array<float,512> a{},b{};
        for (int i=0;i<rate/512;++i) { plain.render(a.data(),256,true); cut.render(b.data(),256,true); }
        cut.gesture(RelayEventBase+80,1);
        double difference=0;
        for (int i=0;i<rate/1024;++i) {
            plain.render(a.data(),256,true); cut.render(b.data(),256,true);
            for (size_t j=0;j<a.size();++j) difference+=std::abs(a[j]-b[j]);
        }
        assert(path==0 ? difference==0 : difference>rate*.00001);
    }
}


// Render a receiver in the real mixer. A muted Pickup can excite it only via its wire.
static std::vector<float> radioTake(int kind, int rate, float first, float second,
                                    bool wired = false, int gesture = 0, float third=.5f, float fourth=.5f) {
    auto engine = std::make_unique<Engine>();
    Patch patch = starter();
    std::fill_n(patch.begin(), Routes, 0.f);
    std::fill_n(patch.begin()+Mute, Nodes, 1.f);
    patch[Mute] = 0;
    patch[NodeOffset] = kind;
    patch[NodeOffset + NodeStride] = RadioVoice::Pickup;
    patch[radioControl(1,0)] = .75f;
    patch[radioControl(1,1)] = .9f;
    if (wired) patch[1] = .82f;
    const int pair = 2 * (kind - RadioVoice::Pickup);
    if(kind<=RadioVoice::Bleed) {
        patch[radioControl(0,pair)]=first; patch[radioControl(0,pair+1)]=second;
        patch[natureControl(0,kind-RadioVoice::Pickup)]=third;
    } else {
        int slot=natureControl(0,kind==RadioVoice::Dawn?3:7);
        patch[slot]=first; patch[slot+1]=second; patch[slot+2]=third; patch[slot+3]=fourth;
    }
    patch[Shape] = 0;
    engine->prepare(rate);
    engine->startScene(patch);
    for (int b=0; b<rate/256; ++b) block(*engine);
    if (gesture) engine->strike(1, gesture==2);
    std::vector<float> out(rate);
    engine->render(out.data(), rate/2, true);
    for (float v : out) assert(std::isfinite(v) && std::abs(v) <= .88001f);
    return out;
}

void checkRadioNodes(int rate) {
    auto distance = [](const std::vector<float>& a, const std::vector<float>& b) {
        double sum=0;
        for (size_t i=0; i<a.size(); ++i) sum+=std::abs(a[i]-b[i]);
        return sum/a.size();
    };
    std::vector<float> previous(rate,0.f);
    for (int kind=RadioVoice::Pickup; kind<=RadioVoice::Hiss; ++kind) {
        const auto base=radioTake(kind,rate,.5f,.5f);
        assert(distance(base,previous)>.0001);
        assert(distance(base,radioTake(kind,rate,1.f,.5f))>.00001);
        assert(distance(base,radioTake(kind,rate,.5f,1.f))>.00001);
        assert(distance(base,radioTake(kind,rate,.5f,.5f,true))>.00001);
        const auto strike=radioTake(kind,rate,.5f,.5f,false,1);
        assert(distance(base,strike)>.00001);
        assert(distance(strike,radioTake(kind,rate,.5f,.5f,false,2))>.00001);
        assert(distance(strike,radioTake(kind,rate,.5f,.5f,false,1,1.f))>.00001);
        if(kind>=RadioVoice::Dawn)
            assert(distance(strike,radioTake(kind,rate,.5f,.5f,false,1,.5f,1.f))>.00001);
        previous=base;
    }
    Patch p=starter();
    ClipPacket points{};
    points[0]=1000; points[1]=2;
    points[2]=points[5]=radioControl(7,5); points[6]=2048; points[7]=1;
    ControlClip clip; clip.load(points,1); clip.apply(p,1024);
    assert(p[radioControl(7,5)]==.5f);
    auto engine=std::make_unique<Engine>();
    engine->prepare(rate);
    std::fill_n(p.begin(),Routes,1.f);
    p[Level]=p[Regen]=1.f;
    for (int k=0; k<60; ++k) {
        for(int n=0; n<Nodes; ++n) {
            p[NodeOffset+n*NodeStride]=RadioVoice::Pickup+(n+k/4)%5;
            std::fill_n(p.begin()+radioControl(n,0),RadioStride,1.f);
            std::fill_n(p.begin()+natureControl(n,0),NatureStride,1.f);
        }
        engine->setPatch(p); engine->strike(255,true); block(*engine);
    }
    std::printf("Radio nodes at %d Hz: solo, detail, matrix, strikes, clips and eight-node feedback passed\n",rate);
}

static void checkReactivePhase(int rate) {
    NodeInsert bus;
    BayModule slot;
    float controls[NodeInsert::Stride]{},fx[16]{};
    std::array<float,4> response{.32f,1.f,.4f,.45f};
    controls[0]=NodeInsert::ReactivePhase;
    bus.reset(rate);bus.set(controls,true,response.data());
    controls[0]=BayModule::ReactivePhase;
    slot.prepare(rate);slot.set(controls,fx,true,response.data());
    float rest=0,loud=0,late=0;
    for(int i=0;i<rate*2;i++) {
        const float in=i>=rate/4 && i<rate/2 ? .16f*std::cos(Tau*193*i/rate) : 0.f;
        const float a=bus.process(in), b=slot.process(in);
        assert(std::isfinite(a) && std::abs(a-b)<1.e-6f);
        if(i==rate/5) rest=bus.reactivePosition();
        if(i==rate/2) loud=bus.reactivePosition();
        if(i==rate/2+rate/100) assert(bus.reactivePosition()>rest+.12f);
        if(i==2*rate-1) late=bus.reactivePosition();
    }
    assert(std::abs(rest-.32f*4.25f/7.f)<.001f && loud>rest+.15f && late<loud-.10f);

    // Listen on the input so suppressing an externally held pitch doesn't
    // release its notch and let the same tone immediately return.
    for(float hz:{72.f,440.f,3900.f}) {
        ResonanceEscape escape; escape.prepare(rate);
        double inEnergy=0, outEnergy=0;
        for(int i=0;i<rate*4;i++) {
            float in=.12f*std::sin(Tau*hz*double(i)/rate);
            escape.listen(in);
            float out=escape.process(in,1.f,.3f);
            if(i<rate/2) assert(out==in);
            if(i>rate*3) { inEnergy+=in*in;outEnergy+=out*out; }
        }
        assert(outEnergy<.005*inEnergy);
        escape.clear();
        uint32_t random=17;
        for(int i=0;i<rate*2;i++) {
            random=1664525u*random+1013904223u;
            float in=(float(random>>8)/8388608.f-1.f)*.02f;
            escape.listen(in);
            assert(escape.process(in,1.f,.3f)==in);
        }
    }
    // The return and last slot have distinct continuous automation addresses.
    Patch p{};
    ClipPacket points{};points[0]=500;points[1]=4;
    for(int j=0;j<2;j++) {
        const int i=2+6*j;
        points[i]=points[i+3]=j?GrainSlots-1:ReactiveBus+1;
        points[i+4]=2048;points[i+5]=1;
    }
    ControlClip clip;clip.load(points,1);clip.apply(p,1024);
    assert(p[ReactiveBus+1]==.5f && p[GrainSlots-1]==.5f);
}

static void checkFactoryAudio(const char* file,int rate) {
    std::ifstream in(file); int count=0, parameters=0;
    in>>count>>parameters;
    assert(count==7 && parameters==Parameters);
    for(int i=0;i<count;++i) {
        Patch base{}; ClipPacket packet{};
        for(auto& value:base) in>>value;
        in>>packet[0]>>packet[1];
        assert(packet[1]>0 && packet[1]<=ClipPoints);
        for(int k=0;k<int(packet[1])*3;k++) in>>packet[2+k];
        assert(in.good());
        auto clip=std::make_shared<ControlClip>(); clip->load(packet,1);
        ClipBank bank{{i,clip}};
        auto mixer=std::make_unique<SceneMixer>(); mixer->useClips(bank); mixer->prepare(rate);
        mixer->setOutput(base[Level]); mixer->recall(base,0,i);
        // Render the same clip with its insert field disconnected to catch inaudible factory wiring.
        Patch dry=base;
        for(int n=0;n<Nodes;n++) {
            dry[InsertOffset+n*NodeInsert::Stride]=0;
            for(int s=0;s<2;s++) dry[BayOffset+(2*n+s)*NodeInsert::Stride]=0;
            for(int j=0;j<4;j++) dry[BayWires+3*(4*n+j)]=0;
        }
        if(base[BusInsert]==NodeInsert::ReactivePhase) { dry=base; dry[ReactiveBus+1]=0; } // Same path, fixed phase.
        auto reference=std::make_unique<SceneMixer>(); reference->useClips(bank); reference->prepare(rate);
        reference->setOutput(dry[Level]); reference->recall(dry,0,i);
        std::array<float,512> frame{},dryFrame{}; double energy=0,difference=0; float peak=0;
        int samples=0;
        // Count upward crossings per quarter second in the late part of this
        // pitched scene. An initial change followed by a fixed drone must fail.
        std::array<int,32> crossings{};
        float previous=0;
        for(int offset=0;offset<clip->frames(rate);offset+=256) {
            mixer->render(frame.data(),256,true);
            reference->render(dryFrame.data(),256,true);
            if(base[BusInsert]==NodeInsert::ReactivePhase) {
                for(int f=0;f<256;f++) {
                    const float mono=frame[2*f]+frame[2*f+1];
                    const int bin=(offset+f)/(rate/4);
                    if(previous<0 && mono>=0 && bin<32) ++crossings[bin];
                    previous=mono;
                }
            }
            for(size_t j=0;j<frame.size();j++) {
                const float v=frame[j],delta=v-dryFrame[j];
                difference+=double(delta)*delta;
                assert(std::isfinite(v) && std::abs(v)<=.881f);
                peak=std::max(peak,std::abs(v)); energy+=double(v)*v; samples++;
            }
        }
        double rms=std::sqrt(energy/samples);
        std::printf("Factory %d @ %d Hz: RMS %.5f, peak %.4f\n",i+1,rate,rms,peak);
        assert(rms>.0006 && peak>.003 && mixer->playingClipSlot()==i);
        assert(difference>.0004*energy);
        if(base[BusInsert]==NodeInsert::ReactivePhase) {
            for(int first:{8,20}) {
                auto range=std::minmax_element(crossings.begin()+first,crossings.begin()+first+12);
                assert(*range.first>5 && *range.second>1.5f*(*range.first));
            }
        }
    }
}

// Exercise extension controls through the matrix and complete node signal path.
static std::vector<float> extendedTake(int kind,int field,float value,int rate) {
    Patch p=starter(); std::fill_n(p.begin(),Routes,0.f); std::fill_n(p.begin()+Mute,Nodes,1.f);
    p[Shape]=0; p[Level]=.65f; p[Mute]=0; p[NodeOffset]=kind;
    p[NodeOffset+NodeStride]=RadioVoice::Pickup; p[radioControl(1,1)]=.85f; p[1]=.82f;
    p[extraControl(1,PacketLength)]=70;
    auto* f=p.data()+extraControl(0,0);
    f[PacketLength]=85; f[Word]=3; f[Repeat]=.2f; f[Reflex]=.7f; f[Recover]=.4f;
    f[Fatigue]=.4f; f[Recovery]=.4f; f[Debris]=.5f;
    f[field]=value;
    auto engine=std::make_unique<Engine>(); engine->prepare(rate); engine->startScene(p);
    std::vector<float> out(2*rate); engine->strike(1,true); engine->render(out.data(),rate,true);
    return out;
}

static void checkExtensions(int rate) {
    for(int field:{Reflex,Recover,PacketLength,Word,Repeat,Debris}) {
        int kind=field<=Recover ? 2 : field==Debris ? 1 : int(RadioVoice::Pickup);
        float minimum=field==PacketLength?4.f:0.f;
        float maximum=field==PacketLength?200.f:field==Word?7.f:1.f;
        auto a=extendedTake(kind,field,minimum,rate), b=extendedTake(kind,field,maximum,rate);
        double diff=0;
        for(size_t i=0;i<a.size();++i) diff+=std::abs(a[i]-b[i]);
        assert(diff/a.size()>.000001);
    }
    // Compare the first natural failure under identical sustained loads and noise.
    auto firstFailure=[rate](float fatigue,float recovery) {
        s3g::StructuralFailureModel model; model.prepare(rate,721);
        s3g::StructuralFailureParams p;
        p.drive=.7f; p.damage=.7f; p.motion=.8f; p.fatigueGain=fatigue; p.recoveryRate=recovery;
        for(int frame=0;frame<rate*40;frame++) {
            const auto o=model.process(p);
            if(o.crackTriggered || o.snapTriggered) return frame;
        }
        return rate*40;
    };
    assert(firstFailure(13,.125f)<firstFailure(1,.125f));
    assert(firstFailure(13,.125f)<firstFailure(13,8.f));
}

static void checkNetworkVoices(int rate) {
    std::array<float,ExtraStride> params{};
    params[Divide]=3; params[PulseWidth]=4; params[Holdoff]=2; params[DivThreshold]=.15f;
    NetworkVoice voice;
    voice.configure(Divider,0,params.data(),rate);
    auto peak=[&](float input,int frames) {
        float maximum=0;
        for(int i=0;i<frames;++i) maximum=std::max(maximum,std::abs(voice.process(i?0:input)));
        return maximum;
    };
    assert(peak(.9f,rate/33)==0);
    params[Holdoff]=4; voice.configure(Divider,0,params.data(),rate);
    voice.excite(false,1);
    assert(peak(0,rate/33)==0 && peak(.9f,rate/33)>.1f);
    voice.excite(true,1);
    assert(peak(.9f,rate/33)>.1f);

    params[CaptureRange]=.7f; params[Pull]=.99f; params[TunerHold]=50;
    voice.configure(Tuner,0,params.data(),rate);
    auto frequency=[&](float source,int frames) {
        int rises=0; float previous=0;
        for(int i=0;i<frames;i++) {
            float out=voice.process(source>0 ? .4f*std::sin(Tau*source*i/rate) : 0.f);
            if(i>=frames/2 && previous<=0 && out>0) rises++;
            previous=out;
        }
        return rises*2.f*rate/frames;
    };
    assert(std::abs(frequency(285,rate)-285)<5);
    assert(std::abs(frequency(0,rate*2)-220)<5);
    params[Imprint]=1; params[ImprintDecay]=.2f; params[Spread]=.4f;
    voice.configure(Remanence,0,params.data(),rate);
    assert(peak(0,rate/10)==0);
    for(int i=0;i<rate;i++) voice.process(.5f*std::sin(Tau*105.6f*i/rate));
    voice.excite(false,1);
    auto spectrum=[&](float hz) {
        double real=0,imag=0;
        for(int i=0;i<rate;i++) { float out=voice.process(0);
            real+=out*std::cos(Tau*hz*i/rate); imag+=out*std::sin(Tau*hz*i/rate); }
        return std::hypot(real,imag)/rate;
    };
    assert(spectrum(105.6f)>.04 && spectrum(900)<.004);
    params[Erase]=1; voice.configure(Remanence,0,params.data(),rate); peak(0,rate/4);
    assert(peak(0,rate/10)<.0001f);
    voice.excite(true,1); params[Erase]=0; voice.configure(Remanence,0,params.data(),rate);
    for(int i=0;i<rate/4;i++) voice.process(.6f*std::sin(Tau*105.6f*i/rate));
    assert(peak(0,rate/20)>.01f);

    auto engine=std::make_unique<Engine>(); engine->prepare(rate);
    Patch p=starter(); std::fill_n(p.begin(),Routes,1.f); p[Regen]=p[Level]=1.f;
    for(int b=0;b<120;b++) {
        for(int n=0;n<Nodes;n++) {
            p[NodeOffset+n*NodeStride]=1+(b/12+n)%11;
            std::copy(params.begin(),params.end(),p.begin()+extraControl(n,0));
        }
        engine->setPatch(p); engine->strike(255,b%2); block(*engine);
    }
    ControlClip c; ClipPacket packet{}; packet[0]=1500; packet[1]=2;
    for(int id:{Word,Divide}) {
        packet[2]=packet[5]=extraControl(7,id); packet[4]=2; packet[6]=2048; packet[7]=5;
        c.load(packet,1); c.apply(p,2047); assert(p[int(packet[2])]==2); c.apply(p,2048); assert(p[int(packet[2])]==5);
    }
}

static void checkInsertBay(int rate) {
    InsertBay bay;
    bay.prepare(rate);
    // A late-numbered source, a muted local signal, and an exact one-sample cross cable.
    bay.wire(0,32,.5f,true,true);
    assert(bay.process(0,.6f,true)==0);
    assert(bay.process(7,.4f,true)==.4f); bay.advance();
    assert(std::abs(bay.process(0,.6f,true)-.2f)<1.e-6f);
    bay.wire(0,32,.5f,false,true);
    assert(std::abs(bay.process(0,.6f,true)-.8f)<1.e-6f);
    bay.wire(0,0,0,false,true);
    std::array<float,NodeInsert::Stride> slot{};
    std::array<float,16> fx{20,0,0,1, 250,200,0,1, 10,100,.5f,25,1, 200,0,1};
    slot[0]=BayModule::Echo;
    bay.set(0,0,slot.data(),fx.data(),true);
    bay.set(0,1,slot.data(),fx.data(),true);
    int spacing=rate/50;
    for(int i=0;i<=3*spacing;i++) {
        float y=bay.process(0,i==0?.5f:0.f,true);
        assert(std::abs(y-(i==2*spacing?.5f:0.f))<.0002f);
    }
    bay.reset(); assert(!bay.ringing());
    for(int i=0;i<3*spacing;i++) assert(bay.process(0,0,false)==0);
    for(int type=BayModule::Comb;type<=BayModule::ModDelay;type++) {
        BayModule mod; mod.prepare(rate); slot[0]=float(type); mod.set(slot.data(),fx.data(),true);
        float sum=0;
        for(int i=0;i<rate/8;i++) { float y=mod.process(i==0?.8f:0.f); assert(std::isfinite(y)&&std::abs(y)<=1); if(i>0)sum+=std::abs(y); }
        assert(sum>.05f);
    }
    // Pause drains a wet-only echo through another node's return; no local dry feed is needed.
    bay.reset();
    slot[0]=BayModule::Echo; bay.set(3,1,slot.data(),fx.data(),true);
    bay.wire(0,0,0,false,true); bay.wire(7,15,1,true,true);
    bay.updateTopology();
    for(int i=0;i<8;i++) bay.process(i,i==3?.4f:0.f,true);
    bay.advance(); bay.startPause();
    float pausedPeak=0;
    for(int i=0;i<rate/10;i++) {
        for(int n=0;n<8;n++) {
            const float out=bay.process(n,0,false);
            if(n==1) pausedPeak=std::max(pausedPeak,std::abs(out));
        }
        bay.advance();
    }
    assert(pausedPeak>.35f && !bay.ringing());
    // The frequency shifter must select a sideband, rather than acting like a ring modulator.
    BayModule shift; shift.prepare(rate); slot[0]=BayModule::FrequencyShift; shift.set(slot.data(),fx.data(),true);
    double upX=0,upY=0,downX=0,downY=0;
    for(int i=0;i<rate;i++) {
        double t=2.*3.141592653589793*i/rate;
        float y=shift.process(.2f*std::sin(t*600));
        if(i>=rate/2) { upX+=y*std::cos(t*800);upY+=y*std::sin(t*800);downX+=y*std::cos(t*400);downY+=y*std::sin(t*400); }
    }
    assert(std::hypot(upX,upY)>5*std::hypot(downX,downY));
}

static void checkLiveGrains(int rate) {
    const float fx[16]{};
    std::array<float,NodeInsert::Stride> slot{};
    for(int type:{LiveGrains::Grains,LiveGrains::Pulsar,LiveGrains::Weave}) {
        BayModule module;
        module.prepare(rate,type==LiveGrains::Weave?4:BayModule::SlotHistorySeconds);
        slot[0]=float(type);
        std::array<float,8> p{};
        if(type==LiveGrains::Grains) p={80,23,7,1,110,.3f,1,0};
        else if(type==LiveGrains::Pulsar) p={.5f,.5f,100,1,0,0,0,50};
        else p={450,3,.6f,.5f,0};
        module.set(slot.data(),fx,true,nullptr,p.data());
        double energy=0,delta=0;
        for(int i=0;i<rate;i++) {
            float dry=.3f*std::sin(i*Tau*225/rate);
            float wet=module.process(dry);
            assert(std::isfinite(wet) && std::abs(wet)<=.301f);
            if(i>=rate/2) { energy+=wet*wet; delta+=(wet-dry)*(wet-dry); }
        }
        assert(energy>.01 && delta>.01);
        if(type!=LiveGrains::Pulsar) {
            p[type==LiveGrains::Weave?4:7]=1;
            module.set(slot.data(),fx,false,nullptr,p.data());
            energy=0;
            for(int i=0;i<2*rate;i++) {
                float wet=module.process(0);
                if(i>3*rate/2) energy+=wet*wet;
            }
            assert(energy>.01); // Recall of held, previously captured sound without new input.
        } else {
            p[5]=1; module.set(slot.data(),fx,false,nullptr,p.data());
            for(int i=0;i<rate/2;i++) module.process(.1f);
            assert(std::abs(module.process(.1f))<.00001f);
        }
        for(int i=0;i<rate;i++) module.process(0,false);
        assert(!module.ringing());
        module.reset();
        for(int i=0;i<rate/3;i++) assert(module.process(0)==0);
    }
    // Measure one isolated two-second window down to its last samples. Freeze
    // the Grains source so this also exercises the usable history at wrap.
    for(int type:{LiveGrains::Grains,LiveGrains::Pulsar}) {
        BayModule module;
        module.prepare(rate);
        slot[0]=float(type);
        std::array<float,8> settings=type==LiveGrains::Grains
                ? std::array<float,8>{2000,2,0,1,110,0,2,0}
                : std::array<float,8>{0,-.1f,2000,1,0,0,2,50};
        module.set(slot.data(),fx,true,nullptr,settings.data());
        for(int i=0;i<2*rate+50;i++) module.process(.25f,false);
        if(type==LiveGrains::Grains) {
            settings[7]=1;
            module.set(slot.data(),fx,false,nullptr,settings.data());
        }
        int lastAudible=-1;
        for(int i=0;i<=2*rate;i++) {
            float wet=module.process(type==LiveGrains::Grains?0.f:.25f,i==0);
            if(wet>.00001f) lastAudible=i;
            if(i==rate) assert(wet>.249f);
        }
        assert(lastAudible>2*rate-16 && lastAudible<2*rate-1 && !module.ringing());
    }
    // A held source and burst pattern are stepped in a clip; wet mix interpolates.
    Patch p{}; ClipPacket points{}; points[0]=500; points[1]=6;
    const int ids[]={GrainSlots+3,GrainSlots+12,WeaveReturn+4};
    for(int j=0;j<3;j++) {
        int i=2+6*j; points[i]=points[i+3]=ids[j]; points[i+4]=2048;points[i+5]=1;
    }
    ControlClip clip; clip.load(points,1); clip.apply(p,1024);
    assert(p[ids[0]]==.5f && p[ids[1]]==0 && p[ids[2]]==0);
    clip.apply(p,2048); assert(p[ids[1]]==1 && p[ids[2]]==1);
    std::printf("Live Grains, Pulsar, Weave: hold, windows, drain, recall and clip lanes at %d Hz passed\n",rate);
}

static void checkInsertFeedbackGuard(int rate) {
    InsertBay bay;
    bay.prepare(rate);
    for(bool replace:{false,true}) {
        bay.wire(0,2,1,replace,true); // N1 slot A output into its own input
        bay.updateTopology();
        bay.reset();
        assert(bay.guardStatus(0)==(replace?16:0));
        float out=0;
        for(int i=0;i<rate;i++) {
            out=bay.process(0,i<rate/100?.25f:0.f,true);
            assert(std::isfinite(out) && std::abs(out)<=1);
            if(i==0) assert(out==.25f);
            assert(bay.process(1,.23f,true)==.23f);
            bay.advance();
        }
        assert(std::abs(out)<.0001f && (bay.guardStatus(0)&1)==0);
    }

    // Drive a real, overloaded return through zero crossings until the breaker fades it out.
    for(int i=0;i<rate/2;i++) {
        float local=(i/(rate/200))%2?.65f:-.65f;
        float out=bay.process(0,local,true);
        if(i<rate/50) assert((bay.guardStatus(0)&1)==0);
        if(i>rate/4) assert(out==local);
        assert(bay.process(1,.16f,true)==.16f);
        bay.advance();
    }
    assert(bay.guardStatus(0)==17);
    // A normal parameter publication or pause cannot silently rearm the hot patch.
    bay.startPause();
    bay.wire(0,2,.65f,true,false); bay.updateTopology();
    assert(bay.guardStatus(0)==17);
    bay.wire(0,2,0,true,false); bay.updateTopology();
    assert((bay.guardStatus(0)&1)==0);
    bay.wire(0,2,.25f,true,false); bay.updateTopology();
    for(int i=0;i<rate/2;i++) { bay.process(0,0,true); bay.advance(); }
    bay.process(0,.2f,true); bay.advance();
    assert(bay.process(0,0,true)>.04f);
    assert(bay.guardStatus(0)==16);

    // Two REPLACE cables form a closed ring across nodes. Opening either end
    // restores ordinary REPLACE behavior on the remaining feed-forward cable.
    bay.wire(0,6,.4f,true,true); bay.wire(4,2,.4f,true,true);
    bay.updateTopology(); bay.reset();
    assert(bay.guardStatus(0)==16 && bay.guardStatus(1)==16);
    assert(bay.process(0,.24f,true)==.24f);
    bay.process(1,0,true); bay.advance();
    assert(bay.process(1,0,true)>.08f);
    bay.wire(4,0,0,false,true); bay.updateTopology(); bay.reset();
    assert(bay.guardStatus(0)==0 && bay.guardStatus(1)==0);
    assert(bay.process(0,.7f,true)==0);
    bay.process(1,.4f,true); bay.advance();
    assert(std::abs(bay.process(0,.7f,true)-.16f)<1.e-6f);
    // A final return is downstream of the source tap even at jack 32.
    bay.wire(31,32,1,true,true); bay.updateTopology();
    assert(bay.guardStatus(7)==0);
}

static void checkInsertRollAudio(const char* path, int rate) {
    std::ifstream in(path);
    int count=0;
    Patch patch{};
    auto engine=std::make_unique<Engine>();
    engine->prepare(rate);
    std::array<float,512> audio{};
    while(in >> patch[0]) {
        for(int i=1;i<Parameters;i++) { in >> patch[i]; assert(in.good()); }
        // Change a complete bay on the running renderer, including any prior effect tails.
        engine->setPatch(patch);
        engine->strike(255,false);
        double energy=0;
        for(int frame=0;frame<rate/2;frame+=256) {
            engine->render(audio.data(),256,true);
            for(float sample:audio) {
                assert(std::isfinite(sample) && std::abs(sample)<=.881f);
                energy+=sample*sample;
            }
        }
        assert(energy>.001);
        count++;
    }
    assert(count==8);
    std::printf("Random insert patches: %d live changes at %d Hz passed\n",count,rate);
}

static void checkWholePatchAudio(const char* path,int rate) {
    std::ifstream in(path);
    auto engine=std::make_unique<Engine>();
    engine->prepare(rate);
    Patch p{};
    int patches=0;
    while(in >> p[0]) {
        for(int i=1;i<Parameters;i++) { in >> p[i]; assert(in.good()); }
        if(patches==0) engine->startScene(p);
        else { engine->setPatch(p,rate/20,true); engine->reseed(); }
        double energy=0; float peak=0;
        std::array<float,512> frame{};
        for(int offset=0;offset<rate;offset+=256) {
            engine->render(frame.data(),256,true);
            for(float v:frame) {
                assert(std::isfinite(v) && std::abs(v)<=.881f);
                if(offset>=rate/4) { peak=std::max(peak,std::abs(v)); energy+=double(v)*v; }
            }
        }
        assert(peak>.002f && energy/rate>1.e-7);
        patches++;
    }
    assert(patches==12);
    std::printf("Whole patch audio: %d profile changes at %d Hz passed\n",patches,rate);
}

int main(int argc,char** argv) {
    checkCaptureTap();
    checkRingPan();
    for (int rate : {48000, 96000}) {
        checkNetworkVoices(rate);
        checkExtensions(rate);
        checkReactivePhase(rate);
        checkLiveGrains(rate);
        if(argc>=2) checkFactoryAudio(argv[1],rate);
        if(argc>=3) checkInsertRollAudio(argv[2],rate);
        if(argc>=4) checkWholePatchAudio(argv[3],rate);
        checkRadioNodes(rate);
        checkHeldRelay(rate);
        checkRelay(rate);
        checkFracturePucks(rate);
        checkPuckExpression(rate);
        checkGranularRouting(rate);
        checkBursts(rate);
        checkNetworkExtensions(rate);
        checkAnalysisTap(rate);
        checkNodeAnalysis(rate);
        checkMonitorMix(rate);
        checkInsertBay(rate);
        checkInsertFeedbackGuard(rate);
        checkNodeInserts(rate);
        checkSendEffects(rate);
        checkPausedReturns(rate);
        checkLongEcho(rate);
        checkReverbDrain(rate);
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
