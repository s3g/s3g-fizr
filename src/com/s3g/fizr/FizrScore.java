package com.s3g.fizr;

import java.util.Arrays;

final class FizrScore {
    static final int SCENES = 8, STEPS = 16;
    static final int RATE_MAX = 880, FADE_MAX = 1000;
    static final int PACKED_SIZE = 2 + STEPS * (2 + FizrState.COUNT);

    final FizrState[] scenes = new FizrState[SCENES];
    final FizrClip[] clips = new FizrClip[SCENES];
    final int[] sceneAt = new int[STEPS];
    final int[] fadeAt = new int[STEPS];
    int length, rate = 400, liveFade = 100;

    FizrScore() {
        for (int i = 0; i < SCENES; i++) clips[i] = new FizrClip();
    }

    int firstEmpty() {
        for (int i = 0; i < SCENES; i++) if (scenes[i] == null) return i;
        return -1;
    }

    int firstSaved() {
        for (int i = 0; i < SCENES; i++) if (scenes[i] != null) return i;
        return -1;
    }

    boolean assign(int step, int scene) {
        if (step < 0 || step >= STEPS || step > length || scenes[scene] == null) return false;
        if (step == length) {
            fadeAt[step] = liveFade;
            length++;
        }
        sceneAt[step] = scene;
        return true;
    }

    void remove(int step) {
        if (step < 0 || step >= length) return;
        int following = --length - step;
        System.arraycopy(sceneAt, step + 1, sceneAt, step, following);
        System.arraycopy(fadeAt, step + 1, fadeAt, step, following);
        fadeAt[length] = 0;
    }

    static double hertz(int control) { return .03125 * Math.pow(2, control / 80.0); }

    static int milliseconds(int control) {
        if (control <= 125) return control;
        if (control <= 500) return 125 + (control - 125) * 5;
        return 2000 + (control - 500) * 16;
    }

    void pack(float[] target) {
        target[0] = (float) hertz(rate);
        target[1] = length;
        int offset = 2;
        for (int step = 0; step < length; step++) {
            target[offset++] = milliseconds(fadeAt[step]);
            target[offset++] = sceneAt[step];
            scenes[sceneAt[step]].pack(target, offset);
            offset += FizrState.COUNT;
        }
        Arrays.fill(target, offset, target.length, 0);
    }

    String encode() {
        StringBuilder text = new StringBuilder("3|").append(rate).append('|').append(liveFade);
        for (int slot = 0; slot < SCENES; slot++) {
            text.append('|');
            if (scenes[slot] != null) text.append(scenes[slot].encode()).append('~').append(clips[slot].encode());
        }
        for (int step = 0; step < length; step++) {
            text.append('|').append(sceneAt[step]).append(',').append(fadeAt[step]);
        }
        return text.toString();
    }

    static FizrScore decode(String text) {
        FizrScore score = new FizrScore();
        if (text == null) return score;
        String[] parts = text.split("\\|", -1);
        boolean hasClips = parts[0].equals("3");
        boolean hasLiveFade = hasClips || parts[0].equals("2");
        int firstScene = hasLiveFade ? 3 : 2, firstStep = firstScene + SCENES;
        if (parts.length < firstStep || parts.length > firstStep + STEPS
                || (!hasLiveFade && !parts[0].equals("1"))) return score;
        try {
            score.rate = Math.max(0, Math.min(RATE_MAX, Integer.parseInt(parts[1])));
            if (hasLiveFade) score.liveFade = Math.max(0, Math.min(FADE_MAX, Integer.parseInt(parts[2])));
            for (int slot = 0; slot < SCENES; slot++) {
                String stored = parts[firstScene + slot];
                if (stored.isEmpty()) continue;
                int divider = hasClips ? stored.indexOf('~') : -1;
                score.scenes[slot] = FizrState.decode(divider < 0 ? stored : stored.substring(0, divider));
                if (divider >= 0) score.clips[slot] = FizrClip.decode(stored.substring(divider + 1));
            }
            for (int i = firstStep; i < parts.length; i++) {
                String[] step = parts[i].split(",", -1);
                if (step.length != 2) continue;
                int slot = Integer.parseInt(step[0]);
                int fade = Integer.parseInt(step[1]);
                if (slot >= 0 && slot < SCENES && score.assign(score.length, slot)) {
                    score.fadeAt[score.length - 1] = Math.max(0, Math.min(FADE_MAX, fade));
                }
            }
            return score;
        } catch (NumberFormatException failure) {
            return new FizrScore();
        }
    }
}
