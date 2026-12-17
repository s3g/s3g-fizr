package com.s3g.fizr;

import java.util.Arrays;
import java.nio.charset.StandardCharsets;
import java.util.Base64;

final class FizrScore {
    static final int SCENES = 8, STEPS = 16;
    static final int RATE_MAX = 880, FADE_MAX = 1000;
    static final int PACKED_SIZE = 2 + STEPS * (2 + FizrState.COUNT);

    static final int DEFAULT_RATE = 400, DEFAULT_FADE = 100;
    final FizrState[] scenes = new FizrState[SCENES];
    final String[] names = new String[SCENES];
    final FizrClip[] clips = new FizrClip[SCENES];
    final int[] sceneAt = new int[STEPS];
    final int[] fadeAt = new int[STEPS];
    int length, rate = DEFAULT_RATE, liveFade = DEFAULT_FADE;

    FizrScore() {
        for (int i = 0; i < SCENES; i++) clips[i] = new FizrClip();
    }

    String title(int slot) { return names[slot] == null ? "Scene " + (slot + 1) : names[slot]; }

    void delete(int slot) {
        for (int step = length - 1; step >= 0; step--) if (sceneAt[step] == slot) remove(step);
        scenes[slot] = null;
        names[slot] = null;
        clips[slot] = new FizrClip();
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
        if (step < 0 || step >= STEPS || step > length || scene < 0 || scene >= SCENES || scenes[scene] == null) return false;
        if (step == length) {
            fadeAt[step] = liveFade;
            length++;
        }
        sceneAt[step] = scene;
        return true;
    }

    boolean move(int from, int to) {
        if (from < 0 || from >= length || to < 0 || to >= length || Math.abs(from - to) != 1) return false;
        int scene = sceneAt[from], fade = fadeAt[from];
        sceneAt[from] = sceneAt[to];
        fadeAt[from] = fadeAt[to];
        sceneAt[to] = scene;
        fadeAt[to] = fade;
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
        StringBuilder text = new StringBuilder("4|").append(rate).append('|').append(liveFade);
        for (int slot = 0; slot < SCENES; slot++) {
            text.append('|');
            if (scenes[slot] != null) {
                text.append(scenes[slot].encode()).append('~').append(clips[slot].encode());
                if (names[slot] != null) text.append('~').append(Base64.getUrlEncoder().withoutPadding()
                        .encodeToString(names[slot].getBytes(StandardCharsets.UTF_8)));
            }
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
        boolean hasNames = parts[0].equals("4");
        boolean hasClips = hasNames || parts[0].equals("3");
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
                if (divider >= 0) {
                    int name = hasNames ? stored.indexOf('~', divider + 1) : -1;
                    score.clips[slot] = FizrClip.decode(stored.substring(divider + 1, name < 0 ? stored.length() : name));
                    if (name >= 0) score.names[slot] = new String(Base64.getUrlDecoder().decode(stored.substring(name + 1)), StandardCharsets.UTF_8);
                }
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
        } catch (IllegalArgumentException failure) {
            return new FizrScore();
        }
    }
}
