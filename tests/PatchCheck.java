package com.s3g.fizr;

import java.util.Arrays;

public final class PatchCheck {
    public static void main(String[] args) {
        FizrState patch = new FizrState();
        int slot = FizrState.route(6, 2);
        patch.set(slot, -74);
        patch.set(FizrState.MOTION + slot, 31);
        patch.set(FizrState.node(6, FizrState.KIND), 3);
        patch.set(FizrState.HOLD, 1);
        FizrState recall = FizrState.decode(patch.encode());
        if (!Arrays.equals(recall.value, patch.value)) throw new AssertionError("Patch recall");
        float[] frame = new float[FizrState.COUNT];
        recall.pack(frame);
        if (Math.abs(frame[slot] + .74f) > .00001f
                || Math.abs(frame[FizrState.MOTION + slot] - .31f) > .00001f
                || frame[FizrState.node(6, FizrState.KIND)] != 3
                || frame[FizrState.HOLD] != 1) throw new AssertionError("Audio parameters");
        if (!Arrays.equals(FizrState.decode(patch.encode().replace(",-74,", ",broken,")).value, new FizrState().value)) {
            throw new AssertionError("Invalid saved patch did not restore defaults");
        }
        System.out.println("Patch round trip · signed route and motion weight, node mode, malformed input");
    }
}
