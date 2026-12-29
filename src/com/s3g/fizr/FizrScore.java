package com.s3g.fizr;

import java.util.Arrays;
import java.nio.charset.StandardCharsets;
import java.util.Base64;

final class FizrScore {
    static final int PAGE_SIZE = 8, STEPS = 16, CLIPS_PER_SCENE = 4;
    static final int RATE_MAX = 880, FADE_MAX = 1000;
    static final int PACKED_SIZE = 2 + STEPS * (2 + FizrState.COUNT);

    static final int DEFAULT_RATE = 400, DEFAULT_FADE = 100;
    FizrState[] scenes = new FizrState[PAGE_SIZE];
    String[] names = new String[PAGE_SIZE];
    FizrClip[][] clips = new FizrClip[PAGE_SIZE][];
    int[] selectedClipIndex = new int[PAGE_SIZE];
    final int[] sceneAt = new int[STEPS];
    final int[] fadeAt = new int[STEPS];
    int length, rate = DEFAULT_RATE, liveFade = DEFAULT_FADE;

    FizrScore() {
        for (int i = 0; i < scenes.length; i++) clips[i] = emptyClips();
    }

    void ensureSlot(int slot) {
        if (slot < scenes.length) return;
        int previous = scenes.length;
        int capacity = (slot / PAGE_SIZE + 1) * PAGE_SIZE;
        scenes = Arrays.copyOf(scenes, capacity);
        names = Arrays.copyOf(names, capacity);
        clips = Arrays.copyOf(clips, capacity);
        selectedClipIndex = Arrays.copyOf(selectedClipIndex, capacity);
        for (int i = previous; i < capacity; i++) clips[i] = emptyClips();
    }

    private static FizrClip[] emptyClips() {
        FizrClip[] bank = new FizrClip[CLIPS_PER_SCENE];
        for (int i = 0; i < bank.length; i++) bank[i] = new FizrClip();
        return bank;
    }

    FizrClip selectedClip(int scene) { return clips[scene][selectedClipIndex[scene]]; }

    void copyClips(int from, int to) {
        for (int i = 0; i < CLIPS_PER_SCENE; i++)
            clips[to][i] = FizrClip.decode(clips[from][i].encode());
        selectedClipIndex[to] = selectedClipIndex[from];
    }

    String title(int slot) { return names[slot] == null ? "Scene " + (slot + 1) : names[slot]; }

    void delete(int slot) {
        for (int step = length - 1; step >= 0; step--) if (sceneAt[step] == slot) remove(step);
        scenes[slot] = null;
        names[slot] = null;
        clips[slot] = emptyClips();
        selectedClipIndex[slot] = 0;
    }

    int firstEmpty() {
        for (int i = 0; i < scenes.length; i++) if (scenes[i] == null) return i;
        return scenes.length;
    }

    int firstSaved() {
        for (int i = 0; i < scenes.length; i++) if (scenes[i] != null) return i;
        return -1;
    }

    boolean assign(int step, int scene) {
        if (step < 0 || step >= STEPS || step > length || scene < 0 || scene >= scenes.length || scenes[scene] == null) return false;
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
        StringBuilder text = new StringBuilder("6|").append(rate).append('|').append(liveFade).append('|').append(scenes.length);
        for (int slot = 0; slot < scenes.length; slot++) {
            text.append('|');
            if (scenes[slot] != null) {
                text.append(scenes[slot].encode()).append('~').append(selectedClipIndex[slot]);
                for (FizrClip clip : clips[slot]) text.append('~').append(clip.encode());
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
        boolean fourClips = parts[0].equals("6");
        boolean paged = fourClips || parts[0].equals("5");
        boolean hasNames = paged || parts[0].equals("4");
        boolean hasClips = hasNames || parts[0].equals("3");
        boolean hasLiveFade = hasClips || parts[0].equals("2");
        int firstScene = paged ? 4 : hasLiveFade ? 3 : 2;
        if (parts.length < firstScene) return score;
        int count;
        try { count = paged ? Integer.parseInt(parts[3]) : PAGE_SIZE; }
        catch (NumberFormatException invalid) { return score; }
        if (count < 1 || count > parts.length - firstScene) return score;
        int firstStep = firstScene + count;
        if (parts.length < firstStep || parts.length > firstStep + STEPS
                || (!hasLiveFade && !parts[0].equals("1"))) return score;
        try {
            score.ensureSlot(count - 1);
            score.rate = Math.max(0, Math.min(RATE_MAX, Integer.parseInt(parts[1])));
            if (hasLiveFade) score.liveFade = Math.max(0, Math.min(FADE_MAX, Integer.parseInt(parts[2])));
            for (int slot = 0; slot < count; slot++) {
                String stored = parts[firstScene + slot];
                if (stored.isEmpty()) continue;
                int divider = hasClips ? stored.indexOf('~') : -1;
                score.scenes[slot] = FizrState.decode(divider < 0 ? stored : stored.substring(0, divider));
                if (fourClips) {
                    String[] fields = stored.split("~", -1);
                    if (fields.length != CLIPS_PER_SCENE + 2 && fields.length != CLIPS_PER_SCENE + 3)
                        throw new IllegalArgumentException("Incomplete scene clip bank");
                    int selected = Integer.parseInt(fields[1]);
                    if (selected < 0 || selected >= CLIPS_PER_SCENE) throw new IllegalArgumentException("Invalid clip selection");
                    score.selectedClipIndex[slot] = selected;
                    for (int i = 0; i < CLIPS_PER_SCENE; i++) score.clips[slot][i] = FizrClip.decode(fields[2+i]);
                    if (fields.length == CLIPS_PER_SCENE + 3) score.names[slot] = new String(
                            Base64.getUrlDecoder().decode(fields[2+CLIPS_PER_SCENE]), StandardCharsets.UTF_8);
                } else if (divider >= 0) {
                    int name = hasNames ? stored.indexOf('~', divider + 1) : -1;
                    score.clips[slot][0] = FizrClip.decode(stored.substring(divider + 1, name < 0 ? stored.length() : name));
                    if (name >= 0) score.names[slot] = new String(Base64.getUrlDecoder().decode(stored.substring(name + 1)), StandardCharsets.UTF_8);
                }
            }
            for (int i = firstStep; i < parts.length; i++) {
                String[] step = parts[i].split(",", -1);
                if (step.length != 2) continue;
                int slot = Integer.parseInt(step[0]);
                int fade = Integer.parseInt(step[1]);
                if (slot >= 0 && slot < count && score.assign(score.length, slot)) {
                    score.fadeAt[score.length - 1] = Math.max(0, Math.min(FADE_MAX, fade));
                }
            }
            return score;
        } catch (IllegalArgumentException failure) {
            return new FizrScore();
        }
    }
}
