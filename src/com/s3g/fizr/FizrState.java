package com.s3g.fizr;

import java.util.Arrays;

/** The saved patch. Each matrix element is indexed by destination row, then source column. */
final class FizrState {
    static final int NODES = 8, ROUTES = NODES * NODES, STRIDE = 5;
    static final int MOTION = ROUTES, NODE = MOTION + ROUTES, GLOBAL = NODE + STRIDE * NODES;
    static final int OUT = GLOBAL, REGEN = OUT + 1, DEPTH = OUT + 2, RATE = OUT + 3;
    static final int SHAPE = OUT + 4, HOLD = OUT + 5, COUNT = OUT + 6;
    static final int KIND = 0, LEVEL = 1, DRIVE = 2, TUNE = 3, MATERIAL = 4;
    static final int PHASE = ROUTES, METER = PHASE + 1, MASTER = METER + NODES, READOUT = MASTER + 2;
    static final String[] ENGINES = {"CIRCUIT", "FISSURE", "SHIFT", "RING"};
    static final String[] SHAPES = {"OFF", "FLOW", "CHASE", "SCATTER"};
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
        value[OUT] = 33;
        value[REGEN] = 61;
        value[DEPTH] = 43;
        value[RATE] = 44;
        value[SHAPE] = 1;
    }

    static int route(int destination, int source) { return destination * NODES + source; }
    static int node(int index, int field) { return NODE + index * STRIDE + field; }

    static int minimum(int index) {
        return index < NODE || (index < GLOBAL && (index - NODE) % STRIDE == TUNE) ? -100 : 0;
    }

    static int maximum(int index) {
        if (index == SHAPE) return SHAPES.length - 1;
        if (index == HOLD) return 1;
        if (index >= NODE && index < GLOBAL && (index - NODE) % STRIDE == KIND) return ENGINES.length - 1;
        return 100;
    }

    boolean set(int index, int next) {
        next = Math.max(minimum(index), Math.min(maximum(index), next));
        if (value[index] == next) return false;
        value[index] = next;
        return true;
    }

    void pack(float[] output) {
        for (int i = 0; i < output.length; i++) {
            output[i] = maximum(i) == 100 ? value[i] * .01f : value[i];
        }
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
        if (items.length != COUNT + 1 || !items[0].equals("1")) return state;
        try {
            for (int i = 0; i < COUNT; i++) state.set(i, Integer.parseInt(items[i + 1]));
            return state;
        } catch (NumberFormatException failure) {
            return new FizrState();
        }
    }

    static String signed(int value) { return value > 0 ? "+" + value + "%" : value + "%"; }
}
