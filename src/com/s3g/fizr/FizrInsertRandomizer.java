package com.s3g.fizr;

import java.util.Random;
import static com.s3g.fizr.FizrState.*;

/** A sparse patch built outwards from the player's selected node. */
final class FizrInsertRandomizer {
    private static final int[] TRANSIENT = {BAY_ECHO, BAY_COMB, BAY_MOD_DELAY, BAY_THROAT};
    private static final int[] TONAL = {BAY_PHASE, BAY_REACTIVE, BAY_MOD_DELAY, BAY_FREQ_SHIFT};
    private static final int[] TEXTURE = {BAY_RELAY, BAY_THROAT, BAY_WOOL, BAY_REACTIVE};
    private static final int[] SPACE = {BAY_ECHO, BAY_COMB, BAY_MOD_DELAY};
    private static final int[] COLOUR = {BAY_THROAT, BAY_WOOL, BAY_PHASE, BAY_REACTIVE, BAY_FREQ_SHIFT};

    // Min/max pairs follow the panel's parameter order. Keep regeneration and wet levels moderate.
    private static final int[][] RANGES = {
        {},
        {12,38, 28,72, 24,52},                  // Wool
        {12,32, 36,75, 8,30},                   // Relay
        {32,70, 12,48, -40,40},                 // Phase
        {26,56, 18,84, -32,32},                 // Throat
        {45,310, 12,34, 36,74, 22,45},          // Echo
        {70,450, 80,430, 30,70, 20,44},         // Comb
        {4,19, 14,125, 23,65, 8,30, 24,52},     // Modulated delay
        {-50,50, -75,75, 22,48},                // Frequency shifter
        {22,68, 38,77, 16,55, 34,75}            // Reactive phase
    };

    private FizrState owner;
    private int[] before, after;

    void roll(FizrState patch, int selected, Random random) {
        before = patch.value.clone();
        owner = patch;
        int rows = between(random, 4, 6);
        generate(patch, selected, random, rows, between(random, 2, Math.min(4, rows-1)));
        if(random.nextInt(3)==0) granularAccent(patch,selected,random.nextBoolean()?BAY_GRAINS:BAY_PULSAR,random);
        after = patch.value.clone();
    }

    // Whole-patch profiles use the same feed-forward cable builder without claiming bay undo.
    static void generate(FizrState patch, int selected, Random random, int rows, int cables) {
        int[] order = new int[NODES];
        int[] depth = new int[NODES];
        for (int n = 0; n < NODES; n++) {
            order[n] = n;
            for (int s = 0; s < 3; s++) patch.set(baySlot(n,s), 0);
            for (int j = 0; j < 4; j++) patch.set(bayWire(n,j), 0);
        }
        swap(order, 0, selected);
        for (int i = 0; i < rows; i++) {
            if (i > 0) {
                // Prefer nodes already contributing to this patch, but any node is eligible.
                int total = 0, choice = i;
                for (int k = i; k < NODES; k++) {
                    int weight = 12 + patch.value[node(order[k], LEVEL)];
                    total += weight;
                    if (random.nextInt(total) < weight) choice = k;
                }
                swap(order, i, choice);
            }
            int n = order[i];
            depth[n] = (i == 0 ? 2 : 1) + (random.nextInt(3) == 0 ? 1 : 0);
            fillRow(patch, n, depth[n], random);
        }

        int remaining = cables;
        for (int i = 1; i < rows; i++) {
            // The first cable always leaves the selected node. Later sources precede their destinations.
            if (i > 1 && random.nextInt(rows-i) >= remaining) continue;
            int dest = order[i], source = order[0], total = 0;
            for (int k = 0; k < i; k++) {
                int weight = 15 + Math.abs(patch.value[route(dest,order[k])]);
                total += weight;
                if (random.nextInt(total) < weight) source = order[k];
            }
            int jack = bayWire(dest, random.nextInt(depth[dest]));
            int tap = between(random, 1, depth[source]);
            patch.set(jack, 1 + source*4 + tap);
            patch.set(jack+1, between(random, 16, 34));
            patch.set(jack+2, 0); // Add to the engine feeding this row.
            remaining--;
        }
    }

    static void granularAccent(FizrState patch,int n,int type,Random random) {
        patch.set(baySlot(n,0),type);
        int base=bayControlBase(n,0,type);
        if(type==BAY_GRAINS) {
            patch.set(base,between(random,42,130));
            patch.set(base+1,between(random,12,27));
            patch.set(base+4,between(random,75,250));
            patch.set(base+5,between(random,14,46));
            patch.set(base+7,0);
        } else {
            patch.set(base,between(random,37,68));
            patch.set(base+1,between(random,37,59));
            patch.set(base+4,between(random,0,3));
            patch.set(base+5,between(random,0,18));
        }
        patch.set(base+3,between(random,38,62));
    }

    private static void fillRow(FizrState patch, int n, int depth, Random random) {
        int[] pool;
        switch (patch.value[node(n,KIND)]) {
            case 1: case PICKUP: case DIVIDER: pool = TRANSIENT; break; // Fissure and pulse engines
            case 2: case 3: case BLEED: case TUNER: pool = TONAL; break; // Shift, Ring and carriers
            default: pool = TEXTURE;
        }
        int used = 0;
        for (int s = 0; s < depth; s++) {
            int type = 0, choices = 0;
            for (int candidate : pool) {
                if ((used & (1 << candidate)) != 0) continue;
                choices++;
                if (random.nextInt(choices) == 0) type = candidate;
            }
            used |= 1 << type;
            int slot = baySlot(n,s);
            patch.set(slot, type);
            patch.set(slot+INSERT_BYPASS, 0);
            patch.set(slot+INSERT_TRIM, between(random, -3, 0));
            int first = bayControlBase(n,s,type);
            int[] range = RANGES[type];
            for (int i = 0; i < range.length; i += 2)
                patch.set(first+i/2, between(random, range[i], range[i+1]));
            pool = type >= BAY_ECHO && type <= BAY_MOD_DELAY ? COLOUR : SPACE;
        }
    }

    private static int between(Random random, int low, int high) {
        return low + random.nextInt(high-low+1);
    }

    private static void swap(int[] a, int i, int j) {
        int old = a[i]; a[i] = a[j]; a[j] = old;
    }

    boolean canUndo(FizrState patch) { return owner == patch && before != null; }

    // Keep manual changes made since the roll. A processor or cable is restored as one unit.
    boolean undo(FizrState patch) {
        if (!canUndo(patch)) return false;
        for (int n = 0; n < NODES; n++) {
            for (int s = 0; s < 3; s++) {
                int slot = baySlot(n,s), fx = bayFx(n,s), reactive = reactiveSlot(n,s);
                if (unchanged(slot, INSERT_STRIDE) && unchanged(fx, 16) && unchanged(reactive, 4) && unchanged(grainSlot(n,s),GRAIN_STRIDE)) {
                    restore(slot, INSERT_STRIDE); restore(fx, 16); restore(reactive, 4); restore(grainSlot(n,s),GRAIN_STRIDE);
                }
            }
            for (int j = 0; j < 4; j++) {
                int wire = bayWire(n,j);
                if (unchanged(wire, 3)) restore(wire, 3);
            }
        }
        before = after = null;
        owner = null;
        return true;
    }

    private boolean unchanged(int start, int length) {
        for (int i = start; i < start+length; i++) if (owner.value[i] != after[i]) return false;
        return true;
    }

    private void restore(int start, int length) {
        System.arraycopy(before, start, owner.value, start, length);
    }
}
