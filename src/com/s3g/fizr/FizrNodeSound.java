package com.s3g.fizr;

import java.util.Random;
import java.util.function.IntUnaryOperator;

import static com.s3g.fizr.FizrState.*;

/** A snapshot of the assigned engine's controls, addressed relative to a node. */
final class FizrNodeSound {
    static final int DEFAULT_RANGE = 8, MAX_RANGE = 25;
    final int source, kind;
    private final int[] values;
    private final boolean independent;

    FizrNodeSound(int source, IntUnaryOperator read) {
        this.source = source;
        kind = read.applyAsInt(node(source, KIND));
        int[] ids = controls(source, kind);
        values = new int[ids.length];
        for (int i = 0; i < ids.length; i++) values[i] = read.applyAsInt(ids[i]);
        independent = kind >= 1 && kind <= 3 && read.applyAsInt(detail(source, kind == 1 ? FISSURE_FREE : SHIFT_FREE)) != 0;
    }

    interface Writer { boolean set(int id, int value); }

    boolean paste(int target, int percent, Random random, Writer writer) {
        if (target < 0 || target >= NODES || target == source) return false;
        int range = Math.max(0, Math.min(MAX_RANGE, percent));
        boolean changed = writer.set(node(target, KIND), kind);
        int[] ids = controls(target, kind);
        for (int i = 0; i < ids.length; i++) {
            int id = ids[i], value = values[i];
            if (range > 0 && canVary(target, id)) {
                int min = minimum(id), max = maximum(id);
                int radius = (max - min) * range / 100;
                int lo = Math.max(min, value - radius), hi = Math.min(max, value + radius);
                value = lo + random.nextInt(hi - lo + 1);
            }
            changed |= writer.set(id, value);
        }
        return changed;
    }

    private boolean canVary(int n, int id) {
        if ((kind == 2 || kind == 3) && independent && id == node(n, TUNE)) return false;
        if (id == ext(n, WORD) || id == ext(n, DIVIDE)) return false;
        if (id >= DETAIL && id < BUS_SEND)
            return independent && id != detail(n, FISSURE_FREE) && id != detail(n, SHIFT_FREE) && id != detail(n, BODY_TYPE);
        return true;
    }

    private static int[] controls(int n, int kind) {
        int[] base = baseControls(n,kind), extra = ENGINE_FIELDS[kind];
        int[] ids = java.util.Arrays.copyOf(base,base.length+extra.length);
        for(int i=0;i<extra.length;i++) ids[base.length+i]=ext(n,extra[i]);
        return ids;
    }

    private static int[] baseControls(int n,int kind) {
        int drive = node(n, DRIVE), tune = node(n, TUNE), color = node(n, MATERIAL);
        switch (kind) {
            case 1: return new int[]{drive, tune, color, detail(n,FISSURE_FREE), detail(n,BODY_TYPE),
                    detail(n,RING_TIME), detail(n,HARDNESS), detail(n,SENSITIVITY)};
            case 2: case 3: return new int[]{drive, tune, color, detail(n,SHIFT_FREE), detail(n,SHIFT_HZ),
                    detail(n,SHIFT_BODY), detail(n,SHIFT_REGEN)};
            case PICKUP: case VLF: case BLEED:
                int index = kind - PICKUP;
                return new int[]{drive, tune, color, radio(n,2*index), radio(n,2*index+1), nature(n,index)};
            case DAWN: case HISS:
                int start = kind == DAWN ? 3 : 7;
                return new int[]{drive, tune, color, nature(n,start), nature(n,start+1), nature(n,start+2), nature(n,start+3)};
            default: return new int[]{drive, tune, color};
        }
    }
}
