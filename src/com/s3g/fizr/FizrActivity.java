package com.s3g.fizr;

import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.hardware.display.DisplayManager;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Display;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.LinearLayout;

import java.util.Arrays;
import java.util.Locale;
import java.util.Random;

import static com.s3g.fizr.FizrStyle.*;

public final class FizrActivity extends Activity implements DisplayManager.DisplayListener {
    static final int SCOPE_SAMPLES = 96;
    static final int DEFAULT_ROUTE_FADE_MS = 80, MAX_ROUTE_FADE_MS = 1000;
    final float[] telemetry = new float[FizrState.READOUT];
    final float[] wireSignals = new float[FizrState.ROUTES * SCOPE_SAMPLES];
    FizrState patch;
    FizrScore score;
    boolean sequencePage, mixPanPage;
    int sceneSlot, editStep, playingStep = -1;
    int recordClipSlot = -1;
    boolean wires, trim, editMotion, padEditsRoute, running, statusError;
    int brushGain, brushWeight, route, node, page, routeFadeMs;
    boolean matrixFocus = true;
    String status = "STEREO  ·  READY";

    private final Handler ui = new Handler(Looper.getMainLooper());
    private final Runnable tick = this::refresh;
    private final FizrController controller = new FizrController(this, ui);
    private final Random random = new Random();
    private String beforeRandom;
    private FizrState beforeSequence;
    private int activeScene = -1;
    private final int[] recordedValues = new int[FizrState.COUNT];
    private final int[] recordedTicks = new int[FizrState.COUNT];
    private final boolean[] requestedControls = new boolean[FizrState.COUNT];
    private final FizrState clipPreview = new FizrState();
    private boolean clipDirty, hasClipPreview;
    private final FizrClipUndo clipUndo = new FizrClipUndo();
    private final float[] sceneControls = new float[FizrState.COUNT];
    private FizrAudio audio;
    FizrFiles files;
    FizrRecording recording;
    String fileNotice = "";
    private long noticeUntil;
    private AudioManager audioManager;
    private AudioFocusRequest focus;
    private DisplayManager displays;
    private SharedPreferences prefs;
    private FizrPatchView graph;
    private FizrPanel fallback, deck;
    private Presentation lower;
    private boolean visible, focusHeld, analysisCapture;
    private boolean analysisPinned, sequenceAnalysisHidden;
    private long nextStatus;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        prefs = getSharedPreferences("patch", Context.MODE_PRIVATE);
        patch = FizrState.decode(prefs.getString("data", null));
        score = FizrScore.decode(prefs.getString("score", null));
        activeScene = prefs.getInt("activeScene", -1);
        if (activeScene < 0 || activeScene >= FizrScore.SCENES || score.scenes[activeScene] == null) activeScene = -1;
        sceneSlot = activeScene >= 0 ? activeScene : Math.max(0, score.firstSaved());
        beforeRandom = prefs.getString("beforeRandom", null);
        routeFadeMs = Math.max(0, Math.min(MAX_ROUTE_FADE_MS, prefs.getInt("routeFadeMs", DEFAULT_ROUTE_FADE_MS)));
        brushGain = Math.max(-100, Math.min(100, prefs.getInt("brush", 36)));
        brushWeight = Math.max(-100, Math.min(100, prefs.getInt("brushWeight", 62)));
        wires = prefs.getBoolean("wires", false);
        trim = prefs.getBoolean("trim", false);
        editMotion = prefs.getBoolean("editMotion", false);
        padEditsRoute = prefs.getBoolean("padEditsRoute", false);
        route = Math.max(0, Math.min(FizrState.ROUTES - 1, prefs.getInt("route", 0)));
        node = route / FizrState.NODES;
        audio = new FizrAudio();
        files = new FizrFiles(this);
        recording = new FizrRecording(this, audio, files, ui);
        for (int i = 0; i < FizrScore.SCENES; i++) audio.clip(i, score.clips[i]);
        audio.patch(patch, activeScene);
        audio.captureWires(wires);
        displays = getSystemService(DisplayManager.class);
        audioManager = getSystemService(AudioManager.class);
        focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
                .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).build())
                .setOnAudioFocusChangeListener(gain -> {
                    if (gain < 0 && focusHeld) pause(true);
                }, ui)
                .build();
        setVolumeControlStream(AudioManager.STREAM_MUSIC);

        LinearLayout root = column(this);
        graph = new FizrPatchView(this, this);
        graph.viewChanged();
        fallback = new FizrPanel(this, this, page);
        root.addView(graph, new LinearLayout.LayoutParams(-1, 0, 1.2f));
        root.addView(fallback, new LinearLayout.LayoutParams(-1, 0, 1f));
        immerse(getWindow());
        setContentView(root);
    }

    @Override protected void onStart() {
        super.onStart();
        visible = true;
        displays.registerDisplayListener(this, ui);
        placeControls();
        refresh();
    }

    @Override protected void onStop() {
        files.stopWebTransfer();
        recording.stop();
        recording.controls.clear();
        controller.reset();
        visible = false;
        ui.removeCallbacks(tick);
        displays.unregisterDisplayListener(this);
        closeControls();
        graph.finishGesture();
        savePatch();
        pause(true);
        super.onStop();
    }

    @Override protected void onDestroy() {
        files.close();
        audio.close();
        super.onDestroy();
    }

    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) immerse(getWindow());
    }

    private static void immerse(Window window) {
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        window.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }

    @Override public void onDisplayAdded(int id) { placeControls(); }
    @Override public void onDisplayChanged(int id) { placeControls(); }

    @Override public void onDisplayRemoved(int id) {
        if (lower != null && lower.getDisplay().getDisplayId() == id) {
            if (recording.bothScreens()) recording.stop();
            closeControls();
        }
        placeControls();
    }

    private void placeControls() {
        if (!visible || lower != null) return;
        for (Display display : displays.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)) {
            if (display.getDisplayId() == Display.DEFAULT_DISPLAY || !display.isValid()) continue;
            Presentation candidate = new Presentation(this, display) {
                @Override protected void onCreate(Bundle state) {
                    super.onCreate(state);
                    immerse(getWindow());
                    setVolumeControlStream(AudioManager.STREAM_MUSIC);
                    deck = new FizrPanel(getContext(), FizrActivity.this, page);
                    setContentView(deck);
                }

                @Override public boolean dispatchKeyEvent(KeyEvent event) {
                    return controls(event, deck) || super.dispatchKeyEvent(event);
                }

                @Override public boolean dispatchGenericMotionEvent(MotionEvent event) {
                    return motion(event, deck) || super.dispatchGenericMotionEvent(event);
                }
            };
            lower = candidate;
            candidate.setOnDismissListener(dialog -> {
                if (lower == candidate) {
                    deck = null;
                    lower = null;
                    fallback.show(page);
                    fallback.setVisibility(View.VISIBLE);
                }
            });
            try {
                candidate.show();
                fallback.setVisibility(View.GONE);
                deck.refresh();
                return;
            } catch (WindowManager.InvalidDisplayException unavailable) {
                lower = null;
                deck = null;
                candidate.dismiss();
            }
        }
    }

    private void closeControls() {
        Presentation old = lower;
        lower = null;
        deck = null;
        if (old != null) old.dismiss();
        fallback.show(page);
        fallback.setVisibility(View.VISIBLE);
    }

    private void refresh() {
        if (!visible) return;
        if (running && audio.error() != 0) {
            audio.stop();
            audio.patch(workingPatch(), activeScene);
            int result = audio.start();
            if (result != 0) {
                pause(true);
                showError(result);
            } else audio.run(true);
        }
        audio.meter(telemetry);
        updateControlPreview();
        if (wires && running) audio.readWires(wireSignals);
        if (recordClipSlot >= 0 || recording.active()) panel().status();
        panel().refreshMeters();
        long now = android.os.SystemClock.uptimeMillis();
        boolean analysis = analysisVisible();
        setAnalysisCapture(analysis && running);
        if (analysis) graph.updateAnalysis(audio, analysisCapture, now);
        if (!fileNotice.isEmpty() && now >= noticeUntil) {
            fileNotice = "";
            panel().status();
        }
        if (now >= nextStatus) {
            nextStatus = now + 700;
            if (audio.rate() > 0 && !statusError) {
                status = String.format(Locale.US, "AAUDIO  ·  %.1f kHz  ·  %d XRUN", audio.rate() / 1000f,
                        Math.max(0, audio.xruns()));
                panel().status();
            }
        }
        graph.invalidate();
        ui.postDelayed(tick, running || audio.rate() != 0 ? 33 : 125);
    }

    private void setAnalysisCapture(boolean enabled) {
        if (analysisCapture == enabled) return;
        analysisCapture = enabled;
        audio.captureAnalysis(enabled);
    }

    private void updateControlPreview() {
        if (isSequencing()) {
            hasClipPreview = false;
            int step = audio.readScene(sceneControls);
            if (step >= 0) {
                boolean changed = patch.unpack(sceneControls);
                if (playingStep != step || changed) {
                    playingStep = step;
                    panel().refresh();
                }
            }
        } else if (liveClipAvailable()) {
            if (audio.readScene(sceneControls, activeScene) == FizrAudio.LIVE_CLIP) {
                boolean changed = clipPreview.unpack(sceneControls);
                if (!hasClipPreview || changed) {
                    hasClipPreview = true;
                    panel().refresh();
                }
            }
        } else if (hasClipPreview) {
            hasClipPreview = false;
            panel().refresh();
        }
    }

    private boolean liveClipAvailable() {
        if (!running || activeScene < 0) return false;
        FizrClip clip = score.clips[activeScene];
        return clip.enabled && !clip.lanes.isEmpty();
    }

    int displayedValue(int index) {
        if (hasClipPreview && liveClipAvailable() && score.clips[activeScene].lanes.containsKey(index)
                && (recordClipSlot < 0 || recordedTicks[index] < 0)) return clipPreview.value[index];
        return patch.value[index];
    }

    int touchValue(int index) {
        return recordClipSlot >= 0 ? displayedValue(index) : patch.value[index];
    }

    boolean setParameter(int index, int value) {
        int previous = index < FizrState.ROUTES ? touchValue(index) : 0;
        boolean changed = patch.set(index, value);
        if (!changed && recordClipSlot >= 0 && displayedValue(index) != patch.value[index]) {
            requestedControls[index] = true;
            changed = true;
        }
        if (changed && index < FizrState.ROUTES) {
            graph.fadeRoute(index, previous, touchValue(FizrState.MOTION + index), patch.value[index]);
        }
        return changed;
    }

    void setRouteFadeMs(int milliseconds) {
        routeFadeMs = Math.max(0, Math.min(MAX_ROUTE_FADE_MS, milliseconds));
    }

    boolean setRouteValues(int route, int gain, int mod) {
        boolean changed = setParameter(route, gain);
        changed |= setParameter(FizrState.MOTION + route, mod);
        return changed;
    }

    View captureUpper() { return graph; }
    View captureLower() { return deck; }
    Window captureLowerWindow() { return lower == null ? null : lower.getWindow(); }

    void captureButton() {
        if (recording.active()) recording.stop();
        else panel().show(FizrPanel.PROJECT_PAGE);
    }

    void fileControlsChanged() {
        recording.updatePending();
        panel().refresh();
    }

    void fileMessage(String message) {
        fileNotice = message;
        noticeUntil = android.os.SystemClock.uptimeMillis() + 5500;
        panel().status();
    }

    String projectPreference(String key, String fallback) { return prefs.getString(key, fallback); }
    void setProjectPreference(String key, String value) { prefs.edit().putString(key, value).apply(); }

    FizrProject projectSnapshot() {
        return new FizrProject(workingPatch().copy(), FizrScore.decode(score.encode()), activeScene,
                brushGain, brushWeight, route, wires, trim, editMotion, padEditsRoute);
    }

    void loadProject(FizrProject project) {
        graph.finishGesture();
        controller.reset();
        stopClipRecord();
        finishSequence(true);
        setAnalysisCapture(false);
        graph.clearAnalysis();
        graph.clearRouteFades();
        score = project.score;
        patch = project.patch;
        activeScene = project.scene;
        sceneSlot = activeScene >= 0 ? activeScene : Math.max(0, score.firstSaved());
        editStep = 0;
        beforeRandom = null;
        hasClipPreview = false;
        brushGain = project.brushGain;
        brushWeight = project.brushMod;
        route = project.route;
        node = route / FizrState.NODES;
        wires = project.wires;
        trim = project.trim;
        editMotion = project.mod;
        padEditsRoute = project.padEditsRoute;
        Arrays.fill(wireSignals, 0);
        audio.captureWires(wires);
        for (int i = 0; i < FizrScore.SCENES; i++) audio.clip(i, score.clips[i]);
        audio.patch(patch, activeScene);
        savePatch();
        saveInterface();
        persistScore();
        graph.viewChanged();
        panel().refresh();
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == FizrFiles.CHOOSE_FOLDER) files.folderResult(result, data);
    }

    private FizrPanel panel() { return deck == null ? fallback : deck; }

    void setPanelPage(int next) {
        if (page != next) {
            graph.finishGesture();
            if (sequencePage && next == FizrPanel.SCENES_PAGE) controller.finishAdjustment();
        }
        if (next != FizrPanel.SCENES_PAGE) sequenceAnalysisHidden = false;
        page = next;
        graph.invalidate();
    }

    private boolean onSequencePage() { return page == FizrPanel.SCENES_PAGE && sequencePage; }

    boolean analysisVisible() {
        return analysisPinned || (onSequencePage() && !sequenceAnalysisHidden && recordClipSlot < 0);
    }

    void toggleAnalysis() {
        graph.finishGesture();
        controller.finishAdjustment();
        boolean show = !analysisVisible();
        analysisPinned = show;
        sequenceAnalysisHidden = !show && onSequencePage();
        graph.invalidate();
        panel().refresh();
    }

    void setSequencePage(boolean sequence) {
        graph.finishGesture();
        if (sequence) controller.finishAdjustment();
        sequencePage = sequence;
        if (!sequence) sequenceAnalysisHidden = false;
        graph.invalidate();
    }

    boolean panVisible() { return page == FizrPanel.MIX_PAGE && mixPanPage; }

    void setMixPanPage(boolean pan) {
        graph.finishGesture();
        mixPanPage = pan;
        graph.invalidate();
    }

    void rotatePan(int degrees) {
        boolean changed = setParameter(FizrState.PAN_MODE, 1);
        changed |= setParameter(FizrState.PAN_ROTATION, Math.floorMod(degrees, 360));
        if (changed) patchChanged(false);
    }

    void swapPan(int first, int second) {
        if (first == second) return;
        if (recordClipSlot >= 0 && hasClipPreview) {
            for (int i = FizrState.PAN_SLOT; i < FizrState.COUNT; i++) patch.value[i] = displayedValue(i);
        }
        if (patch.swapPan(first, second)) patchChanged(true);
    }

    void resetPan() {
        if (patch.resetPan()) patchChanged(true);
    }

    void selectRoute(int next) {
        if (route == next) return;
        route = next;
        node = next / FizrState.NODES;
        panel().refresh();
        graph.invalidate();
    }

    void selectNode(int next) {
        node = next;
        selectRoute(FizrState.route(next, route % FizrState.NODES));
        saveInterface();
    }

    void setWires(boolean enabled) {
        if (wires == enabled) return;
        wires = enabled;
        Arrays.fill(wireSignals, 0);
        audio.captureWires(wires);
        graph.viewChanged();
        panel().refresh();
        saveInterface();
    }

    void setTools(boolean trimming, boolean motion) {
        graph.finishGesture();
        controller.finishAdjustment();
        trim = trimming;
        editMotion = motion;
        panel().refresh();
        graph.invalidate();
        saveInterface();
    }

    void setPadEditsRoute(boolean enabled) {
        if (padEditsRoute == enabled) return;
        graph.finishGesture();
        controller.finishAdjustment();
        padEditsRoute = enabled;
        panel().refresh();
        graph.invalidate();
        saveInterface();
    }

    boolean setBrush(int gain, int weight) {
        gain = Math.max(-100, Math.min(100, gain));
        weight = Math.max(-100, Math.min(100, weight));
        if (brushGain == gain && brushWeight == weight) return false;
        brushGain = gain;
        brushWeight = weight;
        panel().refresh();
        graph.invalidate();
        return true;
    }

    void centerPad() {
        if (analysisVisible()) return;
        graph.finishGesture();
        controller.finishAdjustment();
        if (padEditsRoute) {
            if (setRouteValues(route, 0, 0)) patchChanged(true);
        } else if (setBrush(0, 0)) {
            savePatch();
        }
    }

    int activeParameter() { return route + (editMotion ? FizrState.MOTION : 0); }

    void toggleMatrixFocus() { setMatrixFocus(!matrixFocus); }

    void touchMatrix() {
        controller.finishAdjustment();
        setMatrixFocus(true);
    }

    private void setMatrixFocus(boolean enabled) {
        if (matrixFocus == enabled) return;
        matrixFocus = enabled;
        controller.reset();
        panel().focusControls(!enabled);
        panel().refresh();
        graph.invalidate();
    }

    void randomize() {
        graph.finishGesture();
        controller.finishAdjustment();
        FizrState previous = patch.copy();
        beforeRandom = previous.encode();
        patch.randomize(random);
        graph.fadeRoutes(previous, patch);
        patchChanged(true, true);
        if (running) audio.reseed();
    }

    boolean canUndoRandomize() { return beforeRandom != null; }

    void undoRandomize() {
        if (beforeRandom == null) return;
        graph.finishGesture();
        controller.finishAdjustment();
        FizrState previous = patch;
        patch = FizrState.decode(beforeRandom);
        beforeRandom = null;
        graph.fadeRoutes(previous, patch);
        patchChanged(true, true);
        if (running) audio.reseed();
    }

    void chooseScene(int slot) {
        stopClipRecord();
        sceneSlot = slot;
        FizrState scene = score.scenes[slot];
        if (scene == null) {
            panel().refresh();
            return;
        }
        graph.finishGesture();
        controller.finishAdjustment();
        int output = workingPatch().value[FizrState.OUT];
        graph.clearRouteFades();
        patch = scene.copy();
        hasClipPreview = false;
        activeScene = slot;
        patch.set(FizrState.OUT, output);
        int fade = running ? FizrScore.milliseconds(score.liveFade) : -1;
        if (!finishSequence(false, fade)) audio.recall(patch, fade, activeScene);
        panel().refresh();
        graph.invalidate();
        savePatch();
    }

    void saveScene() {
        if (isSequencing() && audio.readScene(sceneControls) >= 0) patch.unpack(sceneControls);
        score.scenes[sceneSlot] = patch.copy();
        if (!isSequencing() && activeScene != sceneSlot) {
            activeScene = sceneSlot;
            hasClipPreview = false;
            audio.patch(patch, activeScene);
            savePatch();
        }
        scoreChanged();
    }

    void duplicateScene() {
        int target = score.firstEmpty();
        if (target < 0 || score.scenes[sceneSlot] == null) return;
        score.scenes[target] = score.scenes[sceneSlot].copy();
        score.clips[target] = FizrClip.decode(score.clips[sceneSlot].encode());
        audio.clip(target, score.clips[target]);
        if (recordClipSlot >= 0) stopClipRecord();
        sceneSlot = target;
        scoreChanged();
    }

    FizrClip selectedClip() { return score.clips[sceneSlot]; }

    void toggleClipRecord() {
        if (recordClipSlot >= 0) {
            stopClipRecord();
            return;
        }
        if (score.scenes[sceneSlot] == null) return;
        graph.finishGesture();
        controller.finishAdjustment();
        if (isSequencing() || activeScene != sceneSlot) chooseScene(sceneSlot);
        if (!start()) return;
        recordClipSlot = sceneSlot;
        analysisPinned = false;
        clipUndo.clear();
        selectedClip().enabled = true;
        audio.clip(sceneSlot, selectedClip());
        audio.restartClip();
        System.arraycopy(patch.value, 0, recordedValues, 0, FizrState.COUNT);
        Arrays.fill(recordedTicks, -1);
        Arrays.fill(requestedControls, false);
        clipDirty = true;
        panel().refresh();
    }

    void toggleClipEnabled() {
        if (recordClipSlot >= 0) stopClipRecord();
        selectedClip().enabled = !selectedClip().enabled;
        clipSettingsChanged();
    }

    void clearClip() {
        stopClipRecord();
        selectedClip().lanes.clear();
        clipSettingsChanged();
    }

    void setClipLength(int length) {
        if (selectedClip().length == length) return;
        selectedClip().length = length;
        clipSettingsChanged();
    }

    String clipStatus() {
        FizrClip clip = score.clips[recordClipSlot];
        float duration = clip.length / 1000f;
        float time = duration * audio.clipTick() / FizrClip.TICKS;
        return String.format(Locale.US, "REC CLIP %02d  ·  %.2f / %.2f s  ·  SELECT UNDO", recordClipSlot + 1, time, duration);
    }

    private void clipSettingsChanged() {
        audio.clip(sceneSlot, selectedClip());
        if (!liveClipAvailable()) hasClipPreview = false;
        persistScore();
        panel().refresh();
    }

    private void stopClipRecord() {
        if (recordClipSlot < 0) return;
        recordClipSlot = -1;
        clipUndo.clear();
        saveClipTake();
        panel().refresh();
    }

    private void saveClipTake() {
        if (!clipDirty) return;
        persistScore();
        clipDirty = false;
    }

    private void captureControls() {
        if (recordClipSlot < 0) return;
        int time = Math.max(0, Math.min(FizrClip.TICKS - 1, audio.clipTick()));
        FizrClip clip = score.clips[recordClipSlot];
        boolean changed = false, order = false;
        for (int i = FizrState.PAN_SLOT; i < FizrState.COUNT; i++) order |= recordedValues[i] != patch.value[i];
        for (int i = 0; i < FizrState.COUNT; i++) {
            if (i == FizrState.OUT || (recordedValues[i] == patch.value[i] && !requestedControls[i]
                    && !(order && i >= FizrState.PAN_SLOT))) continue;
            boolean replaying = recordedTicks[i] < 0 && hasClipPreview && clip.lanes.containsKey(i);
            int previous = replaying ? clipPreview.value[i] : recordedValues[i];
            clipUndo.record(clip, i, time, recordedTicks[i], previous, recordedValues[i], patch.value[i]);
            requestedControls[i] = false;
            recordedTicks[i] = time;
            recordedValues[i] = patch.value[i];
            changed = true;
        }
        if (changed) {
            clipDirty = true;
            audio.clip(recordClipSlot, clip);
        }
    }

    void undoClipGesture() {
        if (recordClipSlot < 0) return;
        graph.finishGesture();
        controller.finishAdjustment();
        FizrClip clip = score.clips[recordClipSlot];
        if (!clipUndo.undo(clip, patch)) return;
        System.arraycopy(patch.value, 0, recordedValues, 0, FizrState.COUNT);
        Arrays.fill(recordedTicks, -1);
        Arrays.fill(requestedControls, false);
        clipDirty = true;
        hasClipPreview = false;
        audio.clip(recordClipSlot, clip);
        audio.patch(patch, activeScene);
        savePatch();
        panel().refresh();
        graph.invalidate();
    }

    void chooseStep(int step) {
        editStep = step;
        panel().refresh();
    }

    void assignStep(int slot) {
        if (score.assign(editStep, slot)) scoreChanged();
    }

    void addStep() {
        int slot = editStep < score.length ? score.sceneAt[editStep] : sceneSlot;
        if (score.scenes[slot] == null) slot = score.firstSaved();
        if (slot < 0 || score.length == FizrScore.STEPS) return;
        editStep = score.length;
        if (score.assign(editStep, slot)) scoreChanged();
    }

    void removeStep() {
        score.remove(editStep);
        editStep = Math.min(editStep, Math.max(0, score.length - 1));
        scoreChanged();
    }

    void setSequenceRate(int rate) {
        if (score.rate == rate) return;
        score.rate = rate;
        scoreChanged();
    }

    void setStepFade(int fade) {
        if (editStep >= score.length || score.fadeAt[editStep] == fade) return;
        score.fadeAt[editStep] = fade;
        scoreChanged();
    }

    void setLiveFade(int fade) {
        if (score.liveFade == fade) return;
        score.liveFade = fade;
        scoreChanged();
    }

    private void scoreChanged() {
        if (isSequencing()) {
            if (score.length == 0) finishSequence(true);
            else audio.program(score);
        }
        persistScore();
        panel().refresh();
    }

    private void persistScore() { prefs.edit().putString("score", score.encode()).apply(); }

    boolean isSequencing() { return beforeSequence != null; }

    void toggleSequence() {
        stopClipRecord();
        if (isSequencing()) {
            finishSequence(true);
        } else {
            if (score.length == 0) return;
            graph.finishGesture();
            controller.finishAdjustment();
            if (!start()) return;
            graph.clearRouteFades();
            beforeSequence = patch.copy();
            hasClipPreview = false;
            audio.program(score);
            audio.sequence(true);
        }
        panel().refresh();
        graph.invalidate();
    }

    private boolean finishSequence(boolean restore) {
        return finishSequence(restore, restore && running ? FizrScore.milliseconds(score.liveFade) : -1);
    }

    private boolean finishSequence(boolean restore, int fade) {
        return finishSequence(restore, fade, -1, false);
    }

    private boolean finishSequence(boolean restore, int fade, int routeFade, boolean fadeChangedRoutes) {
        if (!isSequencing()) return false;
        if (restore) patch = beforeSequence;
        beforeSequence = null;
        playingStep = -1;
        if (routeFade >= 0) audio.editPatch(patch, activeScene, routeFade, fadeChangedRoutes);
        else audio.recall(patch, fade, activeScene);
        audio.sequence(false);
        return true;
    }

    private FizrState workingPatch() { return isSequencing() ? beforeSequence : patch; }

    void edit(int index, int value, boolean commit) {
        if (!setParameter(index, value)) return;
        if (index == FizrState.OUT && isSequencing()) {
            beforeSequence.set(index, value);
            audio.patch(beforeSequence, activeScene);
            panel().refresh();
            if (commit) savePatch();
        } else patchChanged(commit);
    }

    void patchChanged(boolean commit) { patchChanged(commit, false); }

    private void patchChanged(boolean commit, boolean fadeChangedRoutes) {
        captureControls();
        if (!finishSequence(false, -1, routeFadeMs, fadeChangedRoutes)) {
            audio.editPatch(patch, activeScene, routeFadeMs, fadeChangedRoutes);
        }
        panel().refresh();
        graph.invalidate();
        if (commit) savePatch();
    }

    void savePatch() {
        if (recordClipSlot >= 0) {
            clipUndo.finishGesture();
            saveClipTake();
            Arrays.fill(recordedTicks, -1);
        }
        prefs.edit().putString("data", workingPatch().encode()).putString("beforeRandom", beforeRandom)
                .putInt("activeScene", activeScene)
                .putInt("route", route).putInt("brush", brushGain).putInt("brushWeight", brushWeight)
                .putInt("routeFadeMs", routeFadeMs).apply();
    }

    private void saveInterface() {
        prefs.edit().putBoolean("wires", wires).putBoolean("trim", trim)
                .putBoolean("editMotion", editMotion).putBoolean("padEditsRoute", padEditsRoute)
                .putInt("route", route).apply();
    }

    void toggle() {
        if (running) pause(false);
        else start();
    }

    private boolean start() {
        if (running) return true;
        if (audioManager.requestAudioFocus(focus) != AudioManager.AUDIOFOCUS_REQUEST_GRANTED) {
            showError(0);
            return false;
        }
        focusHeld = true;
        audio.patch(patch, activeScene);
        int result = audio.start();
        if (result != 0) {
            pause(true);
            showError(result);
            return false;
        }
        running = true;
        statusError = false;
        status = String.format(Locale.US, "AAUDIO  ·  %.1f kHz", audio.rate() / 1000f);
        audio.run(true);
        panel().refresh();
        return true;
    }

    private void pause(boolean close) {
        setAnalysisCapture(false);
        stopClipRecord();
        running = false;
        hasClipPreview = false;
        Arrays.fill(wireSignals, 0);
        audio.run(false);
        finishSequence(true);
        if (close) audio.stop();
        if (focusHeld) audioManager.abandonAudioFocusRequest(focus);
        focusHeld = false;
        statusError = false;
        status = close ? "STEREO  ·  READY" : "STEREO  ·  PAUSED";
        panel().refresh();
    }

    private void showError(int error) {
        statusError = true;
        status = error == 0 ? "AUDIO FOCUS UNAVAILABLE" : "AUDIO OUTPUT  ·  " + error;
        panel().status();
    }

    void strike(boolean fracture) {
        if (start()) audio.strike(node, fracture);
    }

    void panic() {
        audio.clear();
        pause(false);
        audio.patch(patch, activeScene);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        return controls(event, panel()) || super.dispatchKeyEvent(event);
    }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent event) {
        return motion(event, panel()) || super.dispatchGenericMotionEvent(event);
    }

    private boolean motion(MotionEvent event, FizrPanel controls) {
        if (event.isFromSource(InputDevice.SOURCE_JOYSTICK) && event.getActionMasked() == MotionEvent.ACTION_MOVE) {
            recording.controls.motion(event.getAxisValue(MotionEvent.AXIS_X), event.getAxisValue(MotionEvent.AXIS_Y),
                    event.getAxisValue(MotionEvent.AXIS_Z), event.getAxisValue(MotionEvent.AXIS_RZ),
                    Math.round(event.getAxisValue(MotionEvent.AXIS_HAT_X)),
                    Math.round(event.getAxisValue(MotionEvent.AXIS_HAT_Y)), event.getEventTime());
        }
        return controller.motion(event, controls);
    }

    private boolean controls(KeyEvent event, FizrPanel controls) {
        recording.controls.key(event);
        if (recordClipSlot >= 0 && event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_SELECT) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) undoClipGesture();
            return true;
        }
        if (event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_L2) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) toggleAnalysis();
            return true;
        }
        if (controller.key(event)) return true;
        int code = event.getKeyCode();
        if (code != KeyEvent.KEYCODE_BUTTON_START && code != KeyEvent.KEYCODE_BUTTON_L1
                && code != KeyEvent.KEYCODE_BUTTON_R1) {
            return !matrixFocus && controls != null && controls.navigate(event);
        }
        if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
            switch (code) {
                case KeyEvent.KEYCODE_BUTTON_START: toggle(); break;
                case KeyEvent.KEYCODE_BUTTON_L1: strike(false); break;
                case KeyEvent.KEYCODE_BUTTON_R1: strike(true); break;
                default: break;
            }
        }
        return true;
    }

}
