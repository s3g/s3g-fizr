package com.s3g.fizr;

import java.util.Arrays;
import java.util.Random;

/** The saved patch. Each matrix element is indexed by destination row, then source column. */
final class FizrState {
    static final int NODES = 8, ROUTES = NODES * NODES, STRIDE = 5;
    static final int MOTION = ROUTES, NODE = MOTION + ROUTES, GLOBAL = NODE + STRIDE * NODES;
    static final int OUT = GLOBAL, REGEN = OUT + 1, DEPTH = OUT + 2, RATE = OUT + 3;
    static final int SHAPE = OUT + 4, HOLD = OUT + 5, RESPONSE = OUT + 6, FAST = OUT + 7;
    static final int PAN_ROTATION = OUT + 8, PAN_MODE = OUT + 9, PAN_SLOT = OUT + 10;
    static final int PAN_END = PAN_SLOT + NODES, MUTE = PAN_END, SOLO = MUTE + NODES;
    static final int FILTER = SOLO + NODES, CUTOFF = FILTER + 1, WET = FILTER + 2, COUNT = WET + 1;
    static final int KIND = 0, LEVEL = 1, DRIVE = 2, TUNE = 3, MATERIAL = 4;
    static final int PHASE = ROUTES, METER = PHASE + 1, MASTER = METER + NODES, READOUT = MASTER + 2;
    static final String[] ENGINES = {"CIRCUIT", "FISSURE", "SHIFT", "RING"};
    static final String[] SHAPES = {"OFF", "FLOW", "CHASE", "SCATTER"};
    static final String[] RESPONSES = {"LEVEL", "SWING", "GATE"};
    final int[] value = new int[COUNT];

    FizrState() {
        Arrays.fill(value, MOTION, NODE, 62);
        for (int index = 0; index < NODES; index++) {
            value[route(index, index)] = 76;
            value[route(index, (index + NODES - 1) % NODES)] = (index & 1) == 0 ? 23 : -23;
            value[node(index, KIND)] = index % ENGINES.length;
            value[node(index, LEVEL)] = 66;
            value[node(index, DRIVE)] = 49;
            value[node(index, TUNE)] = (index - 4) * 9;
            value[node(index, MATERIAL)] = 52;
        }
        value[CUTOFF] = 65;
        value[WET] = 100;
        value[OUT] = 33;
        value[REGEN] = 61;
        value[DEPTH] = 43;
        value[RATE] = 44;
        value[SHAPE] = 1;
        value[PAN_MODE] = 1;
        for (int i = 0; i < NODES; i++) value[PAN_SLOT + i] = i;
    }

    void randomize(Random random) {
        Arrays.fill(value, 0, MOTION, 0);
        Arrays.fill(value, MOTION, NODE, 0);
        int engineOffset = random.nextInt(ENGINES.length);
        for (int dest = 0; dest < NODES; dest++) {
            int diagonal = route(dest, dest);
            value[diagonal] = 54 + random.nextInt(30);
            value[MOTION + diagonal] = random.nextInt(91) - 45;

            // Keep a ring of connections so a strike at any node can reach the full patch.
            int sources = (1 << dest) | (1 << ((dest + NODES - 1) % NODES));
            randomRoute(random, route(dest, (dest + NODES - 1) % NODES));
            int extra = random.nextInt(3);
            for (int n = 0; n < extra; n++) {
                int src;
                do { src = random.nextInt(NODES); } while ((sources & (1 << src)) != 0);
                sources |= 1 << src;
                randomRoute(random, route(dest, src));
            }

            value[node(dest, KIND)] = (dest + engineOffset) % ENGINES.length;
            value[node(dest, LEVEL)] = 48 + random.nextInt(24);
            value[node(dest, DRIVE)] = 33 + random.nextInt(34);
            value[node(dest, TUNE)] = random.nextInt(151) - 75;
            value[node(dest, MATERIAL)] = 20 + random.nextInt(61);
        }
    }

    private void randomRoute(Random random, int route) {
        value[route] = (random.nextBoolean() ? 1 : -1) * (16 + random.nextInt(36));
        value[MOTION + route] = random.nextInt(181) - 90;
    }

    static int route(int destination, int source) { return destination * NODES + source; }
    static int node(int index, int field) { return NODE + index * STRIDE + field; }

    static int minimum(int index) {
        return index < NODE || (index < GLOBAL && (index - NODE) % STRIDE == TUNE) ? -100 : 0;
    }

    static int maximum(int index) {
        if (index == SHAPE) return SHAPES.length - 1;
        if (index == RESPONSE) return RESPONSES.length - 1;
        if (index == HOLD || index == FAST || index == PAN_MODE) return 1;
        if (index == PAN_ROTATION) return 359;
        if (index >= PAN_SLOT && index < PAN_END) return NODES - 1;
        if (index >= MUTE && index < FILTER) return 1;
        if (index == FILTER) return 2;
        if (index >= NODE && index < GLOBAL && (index - NODE) % STRIDE == KIND) return ENGINES.length - 1;
        return 100;
    }

    boolean set(int index, int next) {
        next = Math.max(minimum(index), Math.min(maximum(index), next));
        if (value[index] == next) return false;
        value[index] = next;
        return true;
    }

    boolean setRoute(int route, int gain, int weight) {
        boolean changed = set(route, gain);
        changed |= set(MOTION + route, weight);
        return changed;
    }

    boolean rotatePan(int degrees) {
        boolean changed = set(PAN_MODE, 1);
        changed |= set(PAN_ROTATION, Math.floorMod(degrees, 360));
        return changed;
    }

    boolean swapPan(int first, int second) {
        if (first == second) return false;
        int slot = value[PAN_SLOT + first];
        value[PAN_SLOT + first] = value[PAN_SLOT + second];
        value[PAN_SLOT + second] = slot;
        set(PAN_MODE, 1);
        return true;
    }

    boolean resetPan() {
        boolean changed = set(PAN_ROTATION, 0);
        for (int i = 0; i < NODES; i++) changed |= set(PAN_SLOT + i, i);
        return changed;
    }

    FizrState copy() {
        FizrState copy = new FizrState();
        System.arraycopy(value, 0, copy.value, 0, COUNT);
        return copy;
    }

    void pack(float[] output) { pack(output, 0); }

    void pack(float[] output, int offset) {
        for (int i = 0; i < COUNT; i++) {
            output[offset + i] = maximum(i) == 100 ? value[i] * .01f : value[i];
        }
    }

    boolean unpack(float[] controls) {
        boolean changed = false;
        for (int i = 0; i < COUNT; i++) {
            changed |= set(i, Math.round(controls[i] * (maximum(i) == 100 ? 100f : 1f)));
        }
        return changed;
    }

    String encode() {
        StringBuilder result = new StringBuilder("1");
        for (int v : value) result.append(',').append(v);
        return result.toString();
    }

    static FizrState decode(String data) {
        FizrState state = new FizrState();
        if (data == null) return state;
        String[] items = data.split(",", -1);
        int size = items.length - 1;
        if ((size != COUNT && size != PAN_END && size != PAN_ROTATION && size != RESPONSE) || !items[0].equals("1")) return state;
        try {
            for (int i = 0; i < size; i++) state.set(i, Integer.parseInt(items[i + 1]));
            if (size < PAN_END) state.value[PAN_MODE] = 0;
            int occupied = 0;
            for (int i = 0; i < NODES; i++) occupied |= 1 << state.value[PAN_SLOT + i];
            if (occupied != (1 << NODES) - 1) state.resetPan();
            return state;
        } catch (NumberFormatException failure) {
            return new FizrState();
        }
    }

    static String signed(int value) { return value > 0 ? "+" + value + "%" : value + "%"; }
}
