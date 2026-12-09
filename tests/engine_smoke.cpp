#include "../native/fizr_engine.h"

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

int main() {
    for (int rate : {48000, 96000}) {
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
        std::printf("%d Hz · signed routes, field motion, hold, reseed, fracture, pause and bounded output\n", rate);
    }
}
