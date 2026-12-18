package com.s3g.fizr;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.util.Arrays;
import java.util.Random;

import static com.s3g.fizr.FizrState.*;

public final class PatchCheck {
    public static void main(String[] args) throws IOException {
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
        int insertNode = NODES - 1;
        patch.set(insert(insertNode, INSERT_TYPE), 4);
        patch.set(insertMacro(insertNode, 4, 2), -64);
        patch.set(insert(insertNode, INSERT_TRIM), -7);
        patch.set(insertMacro(insertNode, 1, 0), 36);
        patch.pack(frame);
        FizrState unpacked = new FizrState();
        unpacked.unpack(frame);
        if (!Arrays.equals(unpacked.value, patch.value) || frame[insert(insertNode, INSERT_TYPE)] != 4
                || frame[insert(insertNode, INSERT_TRIM)] != -7 || Math.abs(frame[insertMacro(insertNode, 4, 2)] + .64f) > .00001f)
            throw new AssertionError("Insert macro packing, type or trim");
        FizrState old = decode(String.join(",", Arrays.copyOf(patch.encode().split(","), INSERT + 1)));
        if (!Arrays.equals(Arrays.copyOf(old.value, INSERT), Arrays.copyOf(patch.value, INSERT))
                || !Arrays.equals(Arrays.copyOfRange(old.value, INSERT, COUNT), Arrays.copyOfRange(new FizrState().value, INSERT, COUNT)))
            throw new AssertionError("Prior scenes must keep exact controls and start with dry inserts");
        randomization(patch);
        sceneScore(patch);
        largeLibrary();
        FizrState settings = new FizrState();
        String[] previous = Arrays.copyOf(settings.encode().split(","), DELAY_TONE + 1);
        previous[DECAY + 1] = "55";
        previous[VERB_TONE + 1] = "80";
        previous[FEEDBACK + 1] = "100";
        FizrState migrated = FizrState.decode(String.join(",", previous));
        FizrClip oldClip = FizrClip.decode("4000,1;" + DECAY + ",0,55;" + VERB_TONE + ",20,80");
        if (oldClip.lanes.get(DECAY).get(0) != migrated.value[DECAY] || migrated.value[DECAY] < 800
                || oldClip.lanes.get(VERB_TONE).get(20) != 20 || migrated.value[FEEDBACK] != 88)
            throw new AssertionError("test.7 send migration");
        if (!oldClip.encode().equals(FizrClip.decode(oldClip.encode()).encode()))
            throw new AssertionError("Send clip migrated twice");
        controlClip();
        undoTake();
        projectRoundTrip(patch);
        panState(patch);
        sequenceSpectrum();
        System.out.println("Patch round trip · signed route and motion weight, node mode, malformed input");
    }

    private static void sequenceSpectrum() {
        FizrSpectrum spectrum = new FizrSpectrum();
        for (int rate : new int[]{48000, 96000}) {
            int count = rate == 48000 ? 2048 : 4096;
            float[] stereo = new float[count * 2];
            float frequency = 2_343.75f;
            for (int i = 0; i < count; i++) {
                float sample = .16f * (float) Math.sin(2 * Math.PI * frequency * i / rate);
                stereo[i * 2] = sample;
                stereo[i * 2 + 1] = -sample / 2;
            }
            spectrum.analyze(stereo, count, rate);
            int band = 0;
            for (int i = 1; i < FizrSpectrum.BANDS; i++) {
                if (spectrum.levels[i] > spectrum.levels[band]) band = i;
            }
            double center = FizrSpectrum.LOW_HZ * Math.pow(FizrSpectrum.highHz(rate) / FizrSpectrum.LOW_HZ,
                    (band + .5) / FizrSpectrum.BANDS);
            if (Math.abs(center - frequency) > frequency * .05 || spectrum.levels[band] < 225
                    || Math.abs(.16f - spectrum.leftPeak) > .0001f || Math.abs(.08f - spectrum.rightPeak) > .0001f) {
                throw new AssertionError("Stereo analysis did not preserve tone or separate peaks at " + rate);
            }
            Arrays.fill(stereo, 0);
            spectrum.analyze(stereo, count, rate);
            if (spectrum.leftPeak != 0 || spectrum.rightPeak != 0
                    || Arrays.stream(spectrum.levels).anyMatch(value -> value != 0)) throw new AssertionError("Analyzed silence");
        }
        System.out.println("SEQ waterfall · stereo spectrum and independent peaks at 48/96 kHz");
    }

    private static void panState(FizrState patch) {
        FizrState pan = patch.copy();
        if (!pan.rotatePan(-90) || pan.value[PAN_ROTATION] != 270 || !pan.swapPan(1, 5)) {
            throw new AssertionError("Ring rotation or swap");
        }
        FizrState recall = decode(pan.encode());
        if (recall.value[PAN_SLOT + 1] != 5 || recall.value[PAN_SLOT + 5] != 1 || !Arrays.equals(pan.value, recall.value)) {
            throw new AssertionError("Pan order persistence");
        }
        String[] fields = patch.encode().split(",");
        FizrState old = decode(String.join(",", Arrays.copyOf(pan.encode().split(","), PAN_END+1)));
        if (old.value[PAN_MODE] != 1 || old.value[PAN_ROTATION] != 270 || old.value[PAN_SLOT+1] != 5
                || old.value[FILTER] != 0 || old.value[MUTE] != 0) throw new AssertionError("Legacy ring or filter migration");
        for (int length : new int[]{RESPONSE, PAN_ROTATION}) {
            String legacy = String.join(",", Arrays.copyOf(fields, length + 1));
            FizrState migrated = decode(legacy);
            if (migrated.value[PAN_MODE] != 0 || migrated.value[0] != patch.value[0] || migrated.value[PAN_SLOT + 7] != 7) {
                throw new AssertionError("Legacy linear pan migration");
            }
        }
    }

    private static void largeLibrary() throws IOException {
        FizrScore score = new FizrScore();
        for (int i = 0; i < 81; i++) {
            int slot = score.firstEmpty();
            if (slot != i) throw new AssertionError("Free slot on the next page");
            score.ensureSlot(slot);
            score.scenes[slot] = new FizrState();
            score.names[slot] = "Scene " + (slot + 1);
        }
        FizrState last = score.scenes[80];
        last.set(DELAY_SEND + 7, 79);
        last.set(DELAY_MS, 1973);
        score.clips[80].record(VERB_SEND + 3, 1024, -1, 0, 45);
        score.assign(0, 80);
        score.delete(4);
        FizrProject project = new FizrProject(last, score, 80, 0, 0, 0, false, false, false, false);
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        project.write(bytes);
        FizrProject restored = FizrProject.read(new ByteArrayInputStream(bytes.toByteArray()));
        if (restored.scene != 80 || restored.score.sceneAt[0] != 80 || restored.score.firstEmpty() != 4
                || restored.score.scenes[80].value[DELAY_SEND + 7] != 79 || restored.patch.value[DELAY_MS] != 1973
                || !restored.score.clips[80].encode().equals(score.clips[80].encode()))
            throw new AssertionError("Project lost scene, send or clip beyond first page");
        String oldPatch = String.join(",", Arrays.copyOf(last.encode().split(","), DELAY_SEND + 1));
        String legacy = "4|400|100|" + oldPatch + "~4000,1~T2xk" + "||||||||0,100";
        FizrScore old = FizrScore.decode(legacy);
        if (old.length != 1 || !"Old".equals(old.names[0]) || old.scenes[0].value[DELAY_MS] != 320
                || old.scenes[0].value[DELAY_SEND + 7] != 0)
            throw new AssertionError("Eight-slot project migration");
    }

    private static void sceneScore(FizrState patch) {
        FizrScore score = new FizrScore();
        score.scenes[0] = patch.copy();
        score.scenes[3] = patch.copy();
        score.scenes[3].set(0, -37);
        score.scenes[3].set(RESPONSE, 1);
        score.scenes[3].set(FAST, 1);
        score.rate = 640;
        score.liveFade = 225;
        if (!score.assign(0, 0) || !score.assign(1, 3) || score.assign(2, 1)) throw new AssertionError("Sequence scene references");
        if (score.fadeAt[0] != score.liveFade) throw new AssertionError("New scenes do not inherit the crossfade");
        score.fadeAt[1] = 77;
        if (!score.move(1, 0) || score.sceneAt[0] != 3 || score.fadeAt[0] != 77
                || score.move(0, -1) || score.move(1, 2) || !score.move(0, 1))
            throw new AssertionError("Reordering must carry the scene and its entry fade together");
        score.clips[3].length = 800;
        score.clips[3].record(0, 512, -1, -37, -60);
        score.names[3] = "ø | ~ patch";
        score.scenes[3].set(FILTER, 2);
        score.scenes[3].set(CUTOFF, 38);
        score.scenes[3].set(SOLO+2, 1);
        FizrScore restored = FizrScore.decode(score.encode());
        if (!score.names[3].equals(restored.title(3)) || restored.scenes[3].value[SOLO+2] != 1
                || restored.scenes[3].value[FILTER] != 2 || restored.scenes[3].value[CUTOFF] != 38)
            throw new AssertionError("Named scene mixer and filter recall");
        FizrScore library = FizrScore.decode(score.encode());
        library.delete(3);
        if (library.length != 1 || library.sceneAt[0] == 3 || library.scenes[3] != null
                || !library.clips[3].lanes.isEmpty() || library.names[3] != null)
            throw new AssertionError("Deleted scene still referenced");
        if (!restored.encode().equals(score.encode()) || restored.firstEmpty() != 1
                || restored.clips[3].length != 800 || restored.clips[3].lanes.get(0).get(512) != -60
                || FizrScore.milliseconds(restored.liveFade) != 625) throw new AssertionError("Scene library recall");
        String previous = score.encode().replaceFirst("4\\|640\\|225\\|", "1|640|").replaceAll("~[^|]*", "");
        if (FizrScore.decode(previous).length != score.length) throw new AssertionError("Legacy score migration");
        float[] audio = new float[FizrScore.PACKED_SIZE];
        restored.pack(audio);
        int second = 2 + 2 + COUNT;
        if (audio[0] != 8f || audio[1] != 2f || audio[second] != 77f || audio[second + 1] != 3f
                || Math.abs(audio[second + 2] + .37f) > .00001f
                || audio[second + 2 + RESPONSE] != 1f || audio[second + 2 + FAST] != 1f) {
            throw new AssertionError("Scene audio command");
        }
        restored.remove(0);
        if (restored.length != 1 || restored.sceneAt[0] != 3 || restored.fadeAt[0] != 77) {
            throw new AssertionError("Sequence step removal");
        }
        System.out.println("Scenes · snapshots, persistent scene references, rate and millisecond fades");
    }

    private static void controlClip() {
        FizrClip clip = new FizrClip();
        clip.length = 1000;
        clip.record(0, 100, -1, 0, 44);
        clip.record(0, 200, 100, 44, 48);
        clip.record(1, 300, -1, 0, -22);
        clip.record(0, 500, -1, 48, -41);
        if (clip.lanes.get(0).containsKey(100) || clip.lanes.get(0).containsKey(200)
                || clip.lanes.get(0).get(500) != -41 || clip.lanes.get(1).get(300) != -22) {
            throw new AssertionError("Replacing a take affected the wrong control");
        }
        clip.record(0, 20, 500, -41, 22);
        if (clip.lanes.get(0).containsKey(0) || clip.lanes.get(0).get(20) != 22) {
            throw new AssertionError("Recording across the loop did not overwrite the old interval");
        }
        float[] audio = new float[FizrClip.PACKED_SIZE];
        FizrClip restored = FizrClip.decode(clip.encode());
        restored.pack(audio);
        if (audio[0] != 1000f || audio[1] != 6f || audio[2] != 0f || audio[3] != 20f) {
            throw new AssertionError("Clip packet did not preserve loop and ordered points");
        }
        System.out.println("Control clips · loop timing, per-control replacement and persistent tracks");
    }

    private static void undoTake() {
        FizrClip clip = new FizrClip();
        FizrState patch = new FizrState();
        FizrClipUndo history = new FizrClipUndo();
        clip.record(0, 30, -1, 76, -18);
        String before = clip.encode();
        history.record(clip, 0, 200, -1, -18, 76, 17);
        patch.set(0, 17);
        history.record(clip, 0, 300, 200, 17, 17, 29);
        patch.set(0, 29);
        history.finishGesture();
        for (int i = 0; i < 1024; i++) {
            int next = (i & 1) == 0 ? 40 : -50;
            history.record(clip, 1, i, -1, patch.value[1], patch.value[1], next);
            patch.set(1, next);
            history.finishGesture();
        }
        int undos = 0;
        while (history.undo(clip, patch)) undos++;
        if (undos != 1025 || !clip.encode().equals(before) || patch.value[0] != 76 || patch.value[1] != 0) {
            throw new AssertionError("Undo did not recover the first recording state");
        }
        System.out.println("Clip undo · multi-point gestures, replacement restoration and deep history");
    }

    private static void projectRoundTrip(FizrState patch) throws IOException {
        FizrScore score = new FizrScore();
        score.scenes[2] = patch.copy();
        score.assign(0, 2);
        score.rate = 440;
        score.clips[2].record(3, 300, -1, 0, -17);
        score.clips[2].length = 1850;
        score.scenes[2].rotatePan(95);
        FizrProject original = new FizrProject(patch, score, 2, -63, 45, 9, true, false, true, true);
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        original.write(out);
        byte[] bytes = out.toByteArray();
        FizrProject restored = FizrProject.read(new ByteArrayInputStream(bytes));
        if (!restored.patch.encode().equals(patch.encode()) || !restored.score.encode().equals(score.encode())
                || restored.scene != 2 || restored.brushGain != -63 || restored.brushMod != 45 || restored.route != 9
                || !restored.wires || restored.trim || !restored.mod || !restored.padEditsRoute) {
            throw new AssertionError("Project did not restore performance state");
        }
        String oldPatch = String.join(",", Arrays.copyOf(score.scenes[2].encode().split(","), PAN_END+1));
        String[] oldScore = {"3", "440", "100", "", "", oldPatch + "~" + score.clips[2].encode(),
                "", "", "", "", "", "2,100"};
        byte[] payload = (oldPatch + "\n" + String.join("|", oldScore) + "\n2,-63,45,9,1,0,1,1")
                .getBytes(java.nio.charset.StandardCharsets.UTF_8);
        java.util.zip.CRC32 checksum = new java.util.zip.CRC32();
        checksum.update(payload);
        java.nio.ByteBuffer legacy = java.nio.ByteBuffer.allocate(16 + payload.length);
        legacy.putInt(0x46495a52).putInt(1).putInt(payload.length).put(payload).putInt((int)checksum.getValue());
        FizrProject migrated = FizrProject.read(new ByteArrayInputStream(legacy.array()));
        if (migrated.scene != 2 || migrated.score.length != 1 || migrated.patch.value[PAN_ROTATION] != 95 ||
                migrated.score.scenes[2].value[PAN_ROTATION] != 95 || migrated.score.scenes[2].value[FILTER] != 0 ||
                !migrated.score.clips[2].encode().equals(score.clips[2].encode()))
            throw new AssertionError("Prior project lost its ring, sequence or clip");
        bytes[50] ^= 1;
        try {
            FizrProject.read(new ByteArrayInputStream(bytes));
            throw new AssertionError("Project accepted a damaged checksum");
        } catch (IOException expected) { }
        System.out.println("Project · scenes, clips, sequence, pan and corruption detection");
    }

    private static void randomization(FizrState original) {
        FizrState patch = decode(original.encode());
        for (int seed = 0; seed < 128; seed++) {
            patch.randomize(new Random(seed));
            int[] values = patch.value;
            for (int global = GLOBAL; global < COUNT; global++) {
                if (values[global] != original.value[global]) throw new AssertionError("Randomized mix or motion");
            }
            for (int dest = 0; dest < NODES; dest++) {
                int adjacent = route(dest, (dest + NODES - 1) % NODES);
                if (values[route(dest, dest)] <= 0 || values[adjacent] == 0) {
                    throw new AssertionError("Randomized patch must keep a feedback path through every node");
                }
                int crossRoutes = 0;
                for (int source = 0; source < NODES; source++) {
                    int id = route(dest, source);
                    int gain = values[id];
                    if (gain == 0 && values[MOTION + id] != 0) throw new AssertionError("Stray weight");
                    if (dest == source || gain == 0) continue;
                    if (Math.abs(gain) > 51) throw new AssertionError("Excess cross-route gain");
                    crossRoutes++;
                }
                if (crossRoutes < 1 || crossRoutes > 3) throw new AssertionError("Randomized patch density");
            }
        }
        if (!Arrays.equals(patch.value, decode(patch.encode()).value)) throw new AssertionError("Randomized recall");
        System.out.println("Randomize · connected, bounded routes and preserved output and motion settings");
    }
}
