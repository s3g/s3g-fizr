package com.s3g.fizr;

import java.util.Arrays;

// All buffers belong to the display thread. Retain signed sample pairs so a change
// in display gain rescales the whole trace, including its short afterglow.
final class FizrStereoScope {
    static final int SIZE = 193;
    private static final int BLOCKS = 3, CENTER = SIZE / 2;
    private static final float MIN_RANGE = 1f / 16; // Up to +24 dB of display gain.
    private static final long EXPIRE_MS = 180;
    private final float[][] xy = new float[BLOCKS][2 * FizrSpectrum.MAX_FRAMES];
    private final int[] lengths = new int[BLOCKS];
    private final float[] peaks = new float[BLOCKS];
    final int[] pixels = new int[SIZE * SIZE];
    private int head;
    private long lastBlock;
    private float range = MIN_RANGE;
    private boolean dirty, visible;

    void clear() {
        Arrays.fill(lengths, 0);
        Arrays.fill(peaks, 0);
        range = MIN_RANGE;
        dirty = visible;
        lastBlock = 0;
    }

    void add(float[] stereo, int frames, int sampleRate, long now) {
        if (now - lastBlock > EXPIRE_MS) clear();
        head = (head + 1) % BLOCKS;
        float[] points = xy[head];
        int used = 0;
        float peak = 0;
        for (int i = 0; i < frames * 2; i += 2) {
            float left = stereo[i], right = stereo[i + 1];
            float mid = (left + right) * .5f, side = (right - left) * .5f;
            float extent = Math.max(Math.abs(left), Math.abs(right));
            if (!Float.isFinite(extent) || extent < .0001f) continue;
            points[used++] = side;
            points[used++] = -mid; // Screen Y increases downwards.
            peak = Math.max(peak, extent);
        }
        lengths[head] = used;
        peaks[head] = peak;
        float floor = MIN_RANGE;
        for (float p : peaks) floor = Math.max(floor, p);
        range = Math.max(floor, range * (float) Math.exp(-frames / (double) sampleRate));
        lastBlock = now;
        dirty = true;
    }

    boolean updatePixels(long now) {
        if (now - lastBlock > EXPIRE_MS && (dirty || visible)) clear();
        if (!dirty) return false;
        Arrays.fill(pixels, 0);
        dirty = false;
        visible = false;
        float scale = (CENTER - 1) / range;
        for (int age = 0; age < BLOCKS; age++) {
            int slot = (head + BLOCKS - age) % BLOCKS;
            int strength = 84 >> age;
            float[] points = xy[slot];
            for (int i = 0; i < lengths[slot]; i += 2) {
                int x = CENTER + Math.round(points[i] * scale);
                int y = CENTER + Math.round(points[i + 1] * scale);
                int index = y * SIZE + x;
                int alpha = Math.min(255, (pixels[index] >>> 24) + strength);
                pixels[index] = (alpha << 24) | 0x97e8ad;
            }
            visible |= lengths[slot] > 0;
        }
        return true;
    }
}
