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
import android.widget.FrameLayout;

import java.util.Arrays;
import java.util.Locale;
import java.util.Random;

import static com.s3g.fizr.FizrStyle.*;

public final class FizrActivity extends Activity implements DisplayManager.DisplayListener {
    static final int SCOPE_SAMPLES = 96;
    static final int DEFAULT_BRUSH_GAIN = 36, DEFAULT_BRUSH_MOD = 62;
    static final int DEFAULT_ROUTE_FADE_MS = 80, MAX_ROUTE_FADE_MS = 1000;
    final float[] telemetry = new float[FizrState.READOUT];
    final float[] wireSignals = new float[FizrState.ROUTES * SCOPE_SAMPLES];
    FizrState patch;
    FizrScore score;
    int scoreRevision;
    boolean sequencePaused, mixPanPage, mixSends, controlClipPage;
    int clipEditPage;
    int sendFocus;
    int scenePage, sceneSlot, editStep, playingStep = -1, playingSlot = -1;
    int recordClipSlot = -1;
    boolean wires, editMotion, padEditsRoute, running, statusError;
    int brushGain, brushWeight, route, node, page, routeFadeMs;
    boolean matrixFocus = true;
    String status = "STEREO  ·  READY";

    private final Handler ui = new Handler(Looper.getMainLooper());
    private final Runnable tick = this::refresh;
    private final Runnable saveEditedTiming = this::persistScore;
    private boolean timingDirty;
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
    private FrameLayout upper;
    private FizrSequenceEditor arrangement;
    private FizrSoundEditor soundEditor;
    FizrInsertBay insertBay;
    int baySlot, bayJack=-1;
    boolean choosingInsert;

    void openInsertBay() {
        if(insertBay!=null) return;
        graph.finishGesture(); controller.reset();
        insertBay=new FizrInsertBay(this);
        upper.addView(insertBay,new FrameLayout.LayoutParams(-1,-1));
        graph.setVisibility(View.GONE);
        audio.captureWires(false);
    }
    void closeInsertBay() {
        if(insertBay==null) return;
        upper.removeView(insertBay); insertBay=null; bayJack=-1; choosingInsert=false;
        graph.setVisibility(View.VISIBLE); audio.captureWires(showWireScope());
    }
    void exitBay() { panel().exitBay(); }
    void baySelect(int n,int slot,int jack) { baySelect(n,slot,jack,false); }
    void baySelect(int n,int slot,int jack,boolean openEmpty) {
        choosingInsert=openEmpty && jack<0 && displayedValue(FizrState.baySlot(n,slot))==0;
        baySlot=slot; bayJack=jack;
        if(n!=node) selectNode(n);
        else panel().baySelectionChanged();
        if(insertBay!=null) insertBay.refresh();
    }
    boolean topologyEditable() {
        if(recordClipSlot<0) return true;
        fileMessage("FINISH CLIP RECORDING TO REPATCH"); return false;
    }
    private final FizrInsertRandomizer insertRandomizer = new FizrInsertRandomizer();
    boolean canUndoBayRoll() { return insertRandomizer.canUndo(patch); }
    void rollInsertBay(boolean undo) {
        if(!topologyEditable() || (undo && !canUndoBayRoll())) return;
        graph.finishGesture();
        controller.finishAdjustment();
        if(undo) insertRandomizer.undo(patch);
        else insertRandomizer.roll(patch,node,random);
        if(insertBay!=null) insertBay.cancelAction();
        // A new chain starts at A. Show its controls as soon as the patch is published.
        baySelect(node,undo ? baySlot : 0,-1);
        patchChanged(true);
    }
    void editBayWire(int id,int value) {
        if(!topologyEditable()) return;
        edit(id,value,true);
        if(insertBay!=null) insertBay.cancelAction();
    }

    int soundVariationPercent = FizrNodeSound.DEFAULT_RANGE;
    private FizrPanel fallback, deck;
    private Presentation lower;
    static final int LEVEL_METERS = 0, SPECTRUM_METERS = 1, MIX_METERS = 2;
    int meterPage = MIX_METERS;
    private int analysisChannels;
    private boolean visible, focusHeld;
    boolean meterSurface, relaySurface, mixerOpen, helpers = true;
    boolean clipEditMixer;
    private long nextStatus;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        prefs = getSharedPreferences("patch", Context.MODE_PRIVATE);
        patch = FizrState.decode(prefs.getString("data", null));
        score = FizrScore.decode(prefs.getString("score", null));
        activeScene = prefs.getInt("activeScene", -1);
        if (activeScene < 0 || activeScene >= score.scenes.length || score.scenes[activeScene] == null) activeScene = -1;
        sceneSlot = activeScene >= 0 ? activeScene : Math.max(0, score.firstSaved());
        scenePage = sceneSlot / FizrScore.PAGE_SIZE;
        beforeRandom = prefs.getString("beforeRandom", null);
        routeFadeMs = Math.max(0, Math.min(MAX_ROUTE_FADE_MS, prefs.getInt("routeFadeMs", DEFAULT_ROUTE_FADE_MS)));
        brushGain = Math.max(-100, Math.min(100, prefs.getInt("brush", DEFAULT_BRUSH_GAIN)));
        brushWeight = Math.max(-100, Math.min(100, prefs.getInt("brushWeight", DEFAULT_BRUSH_MOD)));
        wires = prefs.getBoolean("wires", false);
        meterSurface = prefs.getBoolean("meterSurface", false);
        relaySurface = !meterSurface && prefs.getBoolean("relaySurface", prefs.getBoolean("puckSurface",false));
        helpers = prefs.getBoolean("helpers", true);
        meterPage = Math.max(LEVEL_METERS, Math.min(MIX_METERS, prefs.getInt("meterPage",
                prefs.getBoolean("meterMix", true) ? MIX_METERS : LEVEL_METERS)));
        editMotion = prefs.getBoolean("editMotion", false);
        padEditsRoute = prefs.getBoolean("padEditsRoute", false) || prefs.getBoolean("trim", false);
        route = Math.max(0, Math.min(FizrState.ROUTES - 1, prefs.getInt("route", 0)));
        node = route / FizrState.NODES;
        audio = new FizrAudio();
        files = new FizrFiles(this);
        recording = new FizrRecording(this, audio, files, ui);
        audio.replaceClips(score);
        audio.patch(patch, activeScene);
        audio.captureWires(showWireScope());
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
        upper = new FrameLayout(this);
        upper.addView(graph);
        root.addView(upper, new LinearLayout.LayoutParams(-1, 0, 1.2f));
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
        if (timingDirty) persistScore();
        files.stopWebTransfer();
        recording.stop();
        recording.controls.clear();
        controller.reset();
        visible = false;
        ui.removeCallbacks(tick);
        displays.unregisterDisplayListener(this);
        closeInsertBay();
        closeSoundEditor();
        closeSequenceEditor();
        graph.relay.finish();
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
                    placeSoundPanels();
                }
            });
            try {
                candidate.show();
                placeSoundPanels();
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
        placeSoundPanels();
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
        if (!running && focusHeld && (audio.pauseComplete() || audio.error() != 0)) releaseFocus();
        audio.meter(telemetry);
        if (relaySurface && !mixerOpen) graph.relay.sampleMeters();
        updateControlPreview();
        if (soundEditor!=null) soundEditor.refresh();
        if (insertBay!=null) insertBay.refresh();
        if (running && showWireScope()) audio.readWires(wireSignals);
        if (recordClipSlot >= 0 || recording.active() || controlClipPage) panel().status();
        long now = android.os.SystemClock.uptimeMillis();
        boolean analysis = meterSurface && !mixerOpen && arrangement == null && soundEditor == null && insertBay == null;
        int channels = meterPage == LEVEL_METERS ? (FizrState.NODES | 2) : meterPage == MIX_METERS ? 2 : FizrState.NODES;
        setAnalysisCapture(analysis && outputActive() ? channels : 0);
        if (analysis) graph.updateAnalysis(audio, analysisChannels != 0, now);
        if (!fileNotice.isEmpty() && now >= noticeUntil) {
            fileNotice = "";
            panel().status();
        }
        if (now >= nextStatus) {
            nextStatus = now + 700;
            panel().refreshOutput();
            if (audio.rate() > 0 && !statusError) {
                status = String.format(Locale.US, "AAUDIO  ·  %.1f kHz  ·  %d XRUN", audio.rate() / 1000f,
                        Math.max(0, audio.xruns()));
                panel().status();
            }
        }
        graph.invalidate();
        ui.postDelayed(tick, running || audio.rate() != 0 ? 33 : 125);
    }

    private void setAnalysisCapture(int channels) {
        if (analysisChannels == channels) return;
        analysisChannels = channels;
        audio.captureAnalysis(channels);
    }

    private void updateControlPreview() {
        if (isSequencing()) {
            hasClipPreview = false;
            int position = audio.readScene(sceneControls);
            if (position >= 0) {
                int step = position % FizrScore.STEPS, slot = position / FizrScore.STEPS;
                boolean changed = patch.unpack(sceneControls);
                if (playingStep != step || playingSlot != slot || changed) {
                    playingSlot = slot;
                    playingStep = step;
                    panel().refresh();
                }
            }
        } else if (liveClipAvailable()) {
            if (audio.readScene(sceneControls, activeScene, score.selectedClipIndex[activeScene]) == FizrAudio.LIVE_CLIP) {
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
        FizrClip clip = score.selectedClip(activeScene);
        return clip.enabled && !clip.lanes.isEmpty();
    }

    int displayedValue(int index) {
        if (index>=FizrState.RELAY_HOLD && index<FizrState.RELAY_HOPS && patch.value[index]!=0) return 1;
        if (hasClipPreview && liveClipAvailable() && score.selectedClip(activeScene).lanes.containsKey(index)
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

    View captureUpper() { return upper; }
    View captureLower() { return deck; }
    Window captureLowerWindow() { return lower == null ? null : lower.getWindow(); }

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
                brushGain, brushWeight, route, wires, padEditsRoute, editMotion, padEditsRoute);
    }

    void loadProject(FizrProject project) {
        graph.relay.finish();
        if(insertBay!=null) exitBay();
        closeSequenceEditor();
        graph.finishGesture();
        controller.reset();
        stopClipRecord();
        finishSequence(true);
        setAnalysisCapture(0);
        graph.clearAnalysis();
        graph.clearRouteFades();
        score = project.score;
        patch = project.patch;
        activeScene = project.scene;
        sceneSlot = activeScene >= 0 ? activeScene : Math.max(0, score.firstSaved());
        scenePage = sceneSlot / FizrScore.PAGE_SIZE;
        editStep = 0;
        beforeRandom = null;
        hasClipPreview = false;
        brushGain = project.brushGain;
        brushWeight = project.brushMod;
        route = project.route;
        node = route / FizrState.NODES;
        wires = project.wires;
        editMotion = project.mod;
        padEditsRoute = project.padEditsRoute || project.trim;
        Arrays.fill(wireSignals, 0);
        audio.captureWires(showWireScope());
        audio.replaceClips(score);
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
            graph.finishOtherGestures();
            closeInsertBay();
            closeSoundEditor();
            closeSequenceEditor();
        }
        if (next != FizrPanel.MIX_PAGE && mixerOpen) setMixerOpen(false);
        page = next;
        graph.invalidate();
    }

    int surfaceIndex() { return relaySurface ? 3 : meterSurface ? 2 : wires ? 1 : 0; }

    boolean analysisVisible() { return meterSurface && !mixerOpen; }

    void toggleAnalysis() { selectSurface(meterSurface && !mixerOpen ? (wires ? 1 : 0) : 2); }

    void selectSurface(int target) {
        if(insertBay!=null) exitBay();
        closeSoundEditor();
        closeSequenceEditor();
        if (!mixerOpen && target == surfaceIndex()) return;
        graph.finishGesture();
        controller.reset();
        mixerOpen = false;
        meterSurface = target == 2;
        relaySurface = target == 3;
        if (target < 2) wires = target == 1;
        Arrays.fill(wireSignals, 0);
        audio.captureWires(showWireScope());
        graph.viewChanged();
        panel().refresh();
        saveInterface();
    }

    void setMeterPage(int page) {
        int next = Math.max(LEVEL_METERS, Math.min(MIX_METERS, page));
        if (meterPage == next) return;
        setAnalysisCapture(0);
        meterPage = next;
        graph.clearAnalysis();
        graph.viewChanged();
        saveInterface();
        graph.invalidate();
        panel().refresh();
    }

    void setMixerOpen(boolean open) {
        if (mixerOpen == open) return;
        graph.finishGesture();
        controller.reset();
        mixerOpen = open;
        audio.captureWires(showWireScope());
        graph.viewChanged();
        if (panel() != null) panel().refresh();
    }

    void toggleHelpers() {
        helpers = !helpers;
        prefs.edit().putBoolean("helpers", helpers).apply();
        panel().refresh();
        graph.invalidate();
    }

    boolean outputActive() { return running || (focusHeld && !audio.pauseComplete()); }

    int audioRate() { return audio.rate(); }
    int audioXruns() { return audio.xruns(); }

    void openPan() { panel().openPan(); }
    void openStrips(boolean sends) { panel().openStrips(sends); }

    boolean sequenceEditorOpen() { return arrangement != null; }

    boolean soundClipControls() { return controlClipPage && (soundEditor!=null || insertBay!=null); }

    private void placeSoundPanels() {
        boolean clipAlone=deck==null && soundClipControls();
        upper.setVisibility(clipAlone ? View.GONE : View.VISIBLE);
        boolean showLower=deck==null && (clipAlone || (arrangement==null && soundEditor==null));
        fallback.setVisibility(showLower ? View.VISIBLE : View.GONE);
    }

    void toggleSoundClip() { panel().openControlClip(); }

    void soundClipChanged() {
        if (soundEditor==null && insertBay==null) return;
        controller.reset();
        placeSoundPanels();
        panel().focusControls(controlClipPage || !matrixFocus);
        if (controlClipPage) panel().focusClipAction();
        else if(soundEditor!=null) soundEditor.focusEntry();
        if(soundEditor!=null) soundEditor.refresh();
        else insertBay.refresh();
    }

    void openSoundEditor(boolean browse) {
        closeInsertBay();
        closeSequenceEditor();
        if (soundEditor!=null) { soundEditor.open(browse); return; }
        graph.finishGesture();
        controller.reset();
        soundEditor=new FizrSoundEditor(this,browse);
        graph.setVisibility(View.GONE);
        audio.captureWires(false);
        placeSoundPanels();
        upper.addView(soundEditor,new FrameLayout.LayoutParams(-1,-1));
        soundEditor.focusEntry();
    }

    void closeSoundEditor() {
        if(soundEditor==null) return;
        upper.removeView(soundEditor);
        soundEditor=null;
        graph.setVisibility(View.VISIBLE);
        audio.captureWires(showWireScope());
        placeSoundPanels();
        panel().focusControls(!matrixFocus);
        panel().refresh();
    }

    void openSequenceEditor() {
        closeInsertBay();
        closeSoundEditor();
        if (arrangement != null) return;
        graph.finishGesture();
        controller.reset();
        arrangement = new FizrSequenceEditor(this);
        graph.setVisibility(View.GONE);
        audio.captureWires(false);
        if (deck == null) fallback.setVisibility(View.GONE);
        upper.addView(arrangement, new FrameLayout.LayoutParams(-1, -1));
        arrangement.focusFirst();
        panel().refresh();
    }

    void closeSequenceEditor() {
        if (arrangement == null) return;
        upper.removeView(arrangement);
        arrangement = null;
        graph.setVisibility(View.VISIBLE);
        audio.captureWires(showWireScope());
        if (deck == null) placeSoundPanels();
        panel().refresh();
    }

    void refreshSequenceEditor() {
        if (arrangement != null) arrangement.refresh();
    }

    boolean reactiveReturnVisible() { return panel()!=null && panel().showingReturn() && displayedValue(FizrState.BUS_INSERT)==FizrState.BUS_REACTIVE; }
    float phaseMarker(int base,int meter) {
        float rest=displayedValue(base)*(.0425f/7.f);
        return running && telemetry[meter]>0 ? telemetry[meter] : rest;
    }
    boolean panVisible() { return page == FizrPanel.MIX_PAGE && mixPanPage && !mixerOpen && !meterSurface && !relaySurface; }

    void setMixPanPage(boolean pan) {
        setMixerOpen(false);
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
            for (int i = FizrState.PAN_SLOT; i < FizrState.PAN_END; i++) patch.value[i] = displayedValue(i);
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

    void selectSend(int fader) {
        if (fader < 0 || fader >= 2 * (FizrState.NODES + 1)) return;
        sendFocus = fader;
        if (fader / 2 < FizrState.NODES) selectNode(fader / 2);
        graph.invalidate();
    }

    void selectNode(int next) {
        if (mixSends) sendFocus = next * 2 + (sendFocus & 1);
        node = next;
        selectRoute(FizrState.route(next, route % FizrState.NODES));
        saveInterface();
    }

    boolean showWireScope() {
        return wires && !editMotion && !meterSurface && !relaySurface && !mixerOpen && arrangement == null && soundEditor == null && insertBay == null;
    }

    void setEditMotion(boolean motion) {
        if (motion == editMotion) return;
        graph.finishGesture();
        controller.finishAdjustment();
        editMotion = motion;
        Arrays.fill(wireSignals, 0);
        audio.captureWires(showWireScope());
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
        if (meterSurface || relaySurface || mixerOpen || panVisible()) return;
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

    private FizrState structureOwner;
    private int[] structureBefore,structureAfter;
    void applyStructure(int shape,int amount) {
        if(amount<=0) return;
        graph.finishGesture();
        controller.finishAdjustment();
        FizrState previous=patch.copy();
        patch.structure(shape,node,amount);
        if(Arrays.equals(previous.value,patch.value)) return;
        structureBefore=Arrays.copyOf(previous.value,FizrState.ROUTES);
        structureAfter=Arrays.copyOf(patch.value,FizrState.ROUTES);
        graph.fadeRoutes(previous,patch);
        structureOwner=patch;
        patchChanged(true,true);
    }
    boolean canUndoStructure() { return structureOwner==patch && structureBefore!=null; }
    void undoStructure() {
        if(!canUndoStructure()) return;
        FizrState previous=patch.copy();
        for(int i=0;i<FizrState.ROUTES;i++) if(patch.value[i]==structureAfter[i]) patch.value[i]=structureBefore[i];
        structureBefore=null; structureOwner=null;
        graph.fadeRoutes(previous,patch);
        patchChanged(true,true);
    }

    void randomizeRoutes() {
        applyRoll(current -> {
            FizrState next = current.copy();
            next.randomize(random);
            return next;
        });
    }

    void randomizeInstrument(FizrPatchProfile profile) {
        if (topologyEditable()) applyRoll(current -> profile.generate(current,random));
    }

    private void applyRoll(java.util.function.UnaryOperator<FizrState> generate) {
        graph.finishGesture();
        controller.finishAdjustment();
        FizrState previous = patch;
        beforeRandom = previous.encode();
        patch = generate.apply(previous);
        publishRoll(previous);
    }

    private void publishRoll(FizrState previous) {
        hasClipPreview = false;
        graph.fadeRoutes(previous, patch);
        patchChanged(true, true);
        if (running) audio.reseed();
    }

    boolean canUndoRandomize() { return beforeRandom != null && !isSequencing() && recordClipSlot < 0; }

    void undoRandomize() {
        if (!canUndoRandomize()) return;
        graph.finishGesture();
        controller.finishAdjustment();
        FizrState previous = patch;
        patch = FizrState.decode(beforeRandom);
        patch.keepMonitorSettings(previous);
        beforeRandom = null;
        publishRoll(previous);
    }

    void chooseScene(int slot) { chooseScene(slot, false); }

    private void chooseScene(int slot, boolean keepRelay) {
        if (!keepRelay && score.scenes[slot]!=null) graph.relay.finish();
        stopClipRecord();
        sceneSlot = slot;
        scenePage = slot / FizrScore.PAGE_SIZE;
        FizrState scene = score.scenes[slot];
        if (scene == null) {
            panel().refresh();
            return;
        }
        graph.finishOtherGestures();
        controller.finishAdjustment();
        int held = keepRelay ? graph.relay.active() : 0;
        FizrState previous = patch;
        int output = workingPatch().value[FizrState.OUT];
        graph.clearRouteFades();
        beforeRandom = null;
        patch = scene.copy();
        if (held!=0) {
            // Record may recall its destination. Carry the actual live performance over that boundary.
            for (int n=0; n<FizrState.NODES; ++n) if ((held & (1<<n))!=0) {
                patch.set(FizrState.RELAY_HOLD+n,1);
                patch.set(FizrState.RELAY_MODE+n,previous.value[FizrState.RELAY_MODE+n]);
            }
            patch.set(FizrState.RELAY_HOPS,previous.value[FizrState.RELAY_HOPS]);
            patch.set(FizrState.RELAY_DELAY,previous.value[FizrState.RELAY_DELAY]);
        }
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
        score.scenes[sceneSlot].set(FizrState.PUCK_TOUCH, 0);
        Arrays.fill(score.scenes[sceneSlot].value,FizrState.RELAY_HOLD,FizrState.RELAY_HOPS,0);
        if (!isSequencing() && activeScene != sceneSlot) {
            activeScene = sceneSlot;
            hasClipPreview = false;
            audio.patch(patch, activeScene);
            savePatch();
        }
        scoreChanged();
    }

    void addFactory(int first,int last) {
        int firstSlot=-1;
        for(int index=first;index<=last;index++) {
            int slot=FizrFactory.add(score,index,sceneSlot);
            audio.clip(slot, score);
            if(firstSlot<0) firstSlot=slot;
        }
        scenePage=firstSlot/FizrScore.PAGE_SIZE;
        persistScore();
        panel().refresh();
    }

    void duplicateScene() {
        int target = score.firstEmpty();
        if (score.scenes[sceneSlot] == null) return;
        stopClipRecord();
        score.ensureSlot(target);
        score.scenes[target] = score.scenes[sceneSlot].copy();
        score.names[target] = score.title(sceneSlot) + " copy";
        score.copyClips(sceneSlot, target);
        audio.clip(target, score);
        scoreChanged();
        chooseScene(target);
    }

    void storeScene(int slot, String title) {
        score.ensureSlot(slot);
        scenePage = slot / FizrScore.PAGE_SIZE;
        if (score.scenes[slot] != null) return;
        if (slot != sceneSlot) {
            stopClipRecord();
            score.copyClips(sceneSlot, slot);
            audio.clip(slot, score);
            sceneSlot = slot;
        }
        score.names[slot] = title;
        saveScene();
    }

    void renameScene(int slot, String name) {
        score.names[slot] = name;
        persistScore();
        panel().refresh();
    }

    void deleteScene(int slot) {
        if (activeScene==slot) graph.relay.finish();
        stopClipRecord();
        finishSequence(true);
        if (activeScene == slot) {
            beforeRandom = null;
            activeScene = -1;
            hasClipPreview = false;
            audio.patch(patch, -1);
        }
        score.delete(slot);
        audio.clip(slot, score);
        editStep = Math.min(editStep, Math.max(0, score.length - 1));
        savePatch();
        scoreChanged();
    }

    FizrClip selectedClip() { return score.selectedClip(sceneSlot); }

    void selectClip(int index) {
        if (index < 0 || index >= FizrScore.CLIPS_PER_SCENE || recordClipSlot >= 0
                || score.scenes[sceneSlot] == null || index == score.selectedClipIndex[sceneSlot]) return;
        score.selectedClipIndex[sceneSlot] = index;
        hasClipPreview = false;
        clipSettingsChanged();
    }

    void relayHit(int node,int ms) {
        if (!start()) return;
        int event=FizrClip.RELAY_BASE+ms;
        audio.playGesture(event,1<<node);
        if (recordClipSlot>=0 && recordRelay(event,node,Math.max(0,audio.clipTick())))
            audio.clip(recordClipSlot, score);
    }

    private boolean recordRelay(int event,int node,int tick) {
        if (clipUndo.relay(selectedClip(),event,tick,1<<node)) {
            clipDirty=true;
            return true;
        }
        if (selectedClip().hits()>=FizrClip.MAX_HITS || selectedClip().pointCount()>=FizrClip.POINTS)
            fileMessage("CLIP FULL");
        return false;
    }

    void toggleClipRecord() {
        if (recordClipSlot >= 0) {
            stopClipRecord();
            return;
        }
        if (score.scenes[sceneSlot] == null) return;
        graph.finishOtherGestures();
        controller.finishAdjustment();
        if (isSequencing() || activeScene != sceneSlot) chooseScene(sceneSlot, true);
        if (!start()) return;
        recordClipSlot = sceneSlot;
        clipUndo.clear();
        selectedClip().enabled = true;
        System.arraycopy(patch.value, 0, recordedValues, 0, FizrState.COUNT);
        Arrays.fill(recordedTicks, -1);
        Arrays.fill(requestedControls, false);
        int held = graph.relay.active();
        if (held!=0) {
            for (int id=FizrState.RELAY_MODE; id<FizrState.RELAY_HOLD; ++id)
                requestedControls[id]=!selectedClip().lanes.containsKey(id);
            requestedControls[FizrState.RELAY_HOPS]=!selectedClip().lanes.containsKey(FizrState.RELAY_HOPS);
            requestedControls[FizrState.RELAY_DELAY]=!selectedClip().lanes.containsKey(FizrState.RELAY_DELAY);
            for (int n=0; n<FizrState.NODES; ++n) if ((held & (1<<n))!=0) {
                requestedControls[FizrState.RELAY_HOLD+n]=true;
                recordRelay(FizrClip.RELAY_BASE+graph.relay.duration(n),n,0);
            }
            captureControls(0);
        } else audio.clip(sceneSlot, score);
        audio.restartClip();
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

    int clipPosition() {
        return running && !isSequencing() && activeScene == sceneSlot && selectedClip().enabled
                && (recordClipSlot >= 0 || !selectedClip().lanes.isEmpty()) ? audio.clipTick() : -1;
    }

    String clipStatus() {
        FizrClip clip = selectedClip();
        float duration = clip.length / 1000f;
        int position = clipPosition();
        int number = score.selectedClipIndex[sceneSlot] + 1;
        if (recordClipSlot >= 0 || position >= 0) {
            return String.format(Locale.US, "%s %d  ·  %d HITS  ·  %.2f / %.2f s", recordClipSlot >= 0 ? "REC CLIP" : "CLIP",
                    number, clip.hits(), duration * Math.max(0, position) / FizrClip.TICKS, duration);
        }
        return String.format(Locale.US, "CLIP %d  ·  %d HITS  ·  %.2f s", number, clip.hits(), duration);
    }

    void rewindClip() {
        if (clipPosition() >= 0 && recordClipSlot < 0) audio.restartClip();
    }

    private void clipSettingsChanged() {
        audio.clip(sceneSlot, score);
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
        captureControls(Math.max(0, Math.min(FizrClip.TICKS - 1, audio.clipTick())));
    }

    private void captureControls(int time) {
        FizrClip clip = score.selectedClip(recordClipSlot);
        boolean changed = false, order = false;
        for (int i = FizrState.PAN_SLOT; i < FizrState.PAN_END; i++) order |= recordedValues[i] != patch.value[i];
        for (int i = 0; i < FizrState.COUNT; i++) {
            if (i == FizrState.OUT || (recordedValues[i] == patch.value[i] && !requestedControls[i]
                    && !(order && i >= FizrState.PAN_SLOT && i < FizrState.PAN_END))) continue;
            boolean replaying = recordedTicks[i] < 0 && hasClipPreview && clip.lanes.containsKey(i);
            int previous = replaying ? clipPreview.value[i] : recordedValues[i];
            int priorTick=recordedTicks[i];
            clipUndo.record(clip, i, time, priorTick, previous, recordedValues[i], patch.value[i]);
            requestedControls[i] = false;
            recordedTicks[i] = time;
            recordedValues[i] = patch.value[i];
            changed = true;
        }
        if (changed) {
            clipDirty = true;
            audio.clip(recordClipSlot, score);
        }
    }

    void undoClipGesture() {
        if (recordClipSlot < 0) return;
        graph.finishGesture();
        controller.finishAdjustment();
        FizrClip clip = score.selectedClip(recordClipSlot);
        if (!clipUndo.undo(clip, patch)) return;
        for (int n=0; n<FizrState.NODES; ++n) patch.set(FizrState.RELAY_HOLD+n,(graph.relay.active()>>n)&1);
        System.arraycopy(patch.value, 0, recordedValues, 0, FizrState.COUNT);
        Arrays.fill(recordedTicks, -1);
        Arrays.fill(requestedControls, false);
        clipDirty = true;
        hasClipPreview = false;
        audio.clip(recordClipSlot, score);
        audio.patch(patch, activeScene);
        savePatch();
        panel().refresh();
        graph.invalidate();
    }

    void chooseStep(int step) {
        if (step < 0 || step >= score.length) return;
        editStep = step;
        refreshSequenceEditor();
    }

    void assignStep(int step, int slot) {
        if (score.assign(step, slot)) {
            editStep = step;
            scoreChanged();
        }
    }

    void moveStep(int step, int distance) {
        if (score.move(step, step + distance)) {
            editStep = step + distance;
            scoreChanged();
        }
    }

    void removeStep() {
        score.remove(editStep);
        editStep = Math.min(editStep, Math.max(0, score.length - 1));
        scoreChanged();
    }

    void setSequenceRate(int rate) {
        if (score.rate == rate) return;
        score.rate = rate;
        scoreChanged(true);
    }

    void setStepFade(int step, int fade) {
        if (step < 0 || step >= score.length || score.fadeAt[step] == fade) return;
        score.fadeAt[step] = fade;
        scoreChanged(true);
    }

    void setLiveFade(int fade) {
        if (score.liveFade == fade) return;
        score.liveFade = fade;
        scoreChanged();
    }

    private void scoreChanged() { scoreChanged(false); }

    private void scoreChanged(boolean timingGesture) {
        if (isSequencing()) {
            if (score.length == 0) finishSequence(true);
            else audio.program(score);
        }
        if (timingGesture) {
            scoreRevision++;
            timingDirty = true;
            ui.removeCallbacks(saveEditedTiming);
            ui.postDelayed(saveEditedTiming, 250);
        } else persistScore();
        panel().refresh();
    }

    private void persistScore() {
        ui.removeCallbacks(saveEditedTiming);
        timingDirty = false;
        scoreRevision++;
        prefs.edit().putString("score", score.encode()).apply();
    }

    boolean isSequencing() { return beforeSequence != null; }

    void playSequence() {
        if (isSequencing()) {
            if (sequencePaused) {
                sequencePaused = false;
                audio.holdSequence(false);
                panel().refresh();
            }
            return;
        }
        if (score.length == 0) return;
        graph.relay.finish();
        stopClipRecord();
        graph.finishGesture();
        controller.finishAdjustment();
        if (!start()) return;
        graph.clearRouteFades();
        beforeSequence = patch.copy();
        hasClipPreview = false;
        sequencePaused = false;
        audio.program(score);
        audio.sequence(true);
        panel().refresh();
    }

    void pauseSequence() {
        if (!isSequencing() || sequencePaused) return;
        sequencePaused = true;
        audio.holdSequence(true);
        panel().refresh();
    }

    void rewindSequence() {
        if (!isSequencing()) return;
        sequencePaused = false;
        audio.sequence(true);
        playingStep = playingSlot = -1;
        panel().refresh();
    }

    void stopSequence() {
        if (finishSequence(true)) panel().refresh();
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
        sequencePaused = false;
        beforeSequence = null;
        playingStep = playingSlot = -1;
        if (routeFade >= 0) audio.editPatch(patch, activeScene, routeFade, fadeChangedRoutes);
        else audio.recall(patch, fade, activeScene);
        audio.sequence(false);
        return true;
    }

    private FizrState workingPatch() { return isSequencing() ? beforeSequence : patch; }

    void edit(int index, int value, boolean commit) {
        if (!setParameter(index, value)) return;
        publishEdit(index == FizrState.OUT, commit);
    }

    // Publish one patch and one clip tick for all faders that moved in this touch event.
    boolean editSendLevels(int[] levels) {
        boolean changed = false;
        for (int i = 0; i < levels.length; i++) {
            if (levels[i] >= 0) changed |= setParameter(FizrUpperMix.sendParameter(i), levels[i]);
        }
        if (changed) publishEdit(false, false);
        return changed;
    }

    boolean editMixerLevels(int[] levels) {
        boolean nodesChanged = false;
        for (int i = 0; i < FizrState.NODES; i++) {
            if (levels[i] >= 0) nodesChanged |= setParameter(FizrState.node(i, FizrState.LEVEL), levels[i]);
        }
        int main = levels[FizrState.NODES];
        boolean mainChanged = main >= 0 && setParameter(FizrState.OUT, main);
        if (nodesChanged || mainChanged) publishEdit(!nodesChanged, false);
        return nodesChanged || mainChanged;
    }

    private void publishEdit(boolean outputOnly, boolean commit) {
        if (outputOnly && isSequencing()) {
            beforeSequence.set(FizrState.OUT, patch.value[FizrState.OUT]);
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
            // Relay gates share their timeline across strokes in the same take.
            Arrays.fill(recordedTicks,0,FizrState.RELAY_HOLD,-1);
            Arrays.fill(recordedTicks,FizrState.RELAY_HOPS,FizrState.COUNT,-1);
        }
        prefs.edit().putString("data", workingPatch().encode()).putString("beforeRandom", beforeRandom)
                .putInt("activeScene", activeScene)
                .putInt("route", route).putInt("brush", brushGain).putInt("brushWeight", brushWeight)
                .putInt("routeFadeMs", routeFadeMs).apply();
    }

    private void saveInterface() {
        prefs.edit().putBoolean("relaySurface", relaySurface).putBoolean("meterSurface", meterSurface).putInt("meterPage", meterPage).putBoolean("wires", wires).putBoolean("trim", padEditsRoute)
                .putBoolean("editMotion", editMotion).putBoolean("padEditsRoute", padEditsRoute)
                .putInt("route", route).apply();
    }

    void toggle() {
        if (running) pause(false);
        else start();
    }

    private boolean start() {
        if (running) return true;
        if (!focusHeld && audioManager.requestAudioFocus(focus) != AudioManager.AUDIOFOCUS_REQUEST_GRANTED) {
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
        audio.run(false);
        graph.relay.finish();
        if (relaySurface) graph.finishGesture();
        setAnalysisCapture(0);
        stopClipRecord();
        running = false;
        hasClipPreview = false;
        Arrays.fill(wireSignals, 0);
        finishSequence(true);
        if (close) audio.stop();
        if (close) releaseFocus();
        statusError = false;
        status = close ? "STEREO  ·  READY" : "STEREO  ·  PAUSED";
        panel().refresh();
    }

    private void releaseFocus() {
        if (focusHeld) audioManager.abandonAudioFocusRequest(focus);
        focusHeld = false;
    }

    private void showError(int error) {
        statusError = true;
        status = error == 0 ? "AUDIO FOCUS UNAVAILABLE" : "AUDIO OUTPUT  ·  " + error;
        panel().status();
    }

    private void playGesture(int event, int mask) {
        if (mask == 0) return;
        if (!start()) return;
        audio.playGesture(event, mask);
        captureHit(event, mask);
    }



    private void captureHit(int event,int mask) {
        if(recordClipSlot<0) return;
        FizrClip clip=score.selectedClip(recordClipSlot);
        if (clipUndo.hit(clip,event,Math.max(0,audio.clipTick()),mask)) {
            clipDirty=true;
            audio.clip(recordClipSlot, score);
        } else if(clip.hits()>=FizrClip.MAX_HITS || clip.pointCount()>=FizrClip.POINTS) {
            fileMessage("CLIP FULL");
        }
    }

    void strike(boolean fracture) {
        playGesture(fracture ? FizrClip.FRACTURE_EVENT : FizrClip.STRIKE_EVENT, 1 << node);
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
        if (soundEditor!=null && !controlClipPage) return soundEditor.motion(event);
        if (arrangement != null && !controlClipPage) return arrangement.motion(event);
        return controller.motion(event, controls);
    }

    private boolean controls(KeyEvent event, FizrPanel controls) {
        recording.controls.key(event);
        if(insertBay!=null && !controlClipPage && (event.getKeyCode()==KeyEvent.KEYCODE_BACK || event.getKeyCode()==KeyEvent.KEYCODE_BUTTON_B)) {
            if(event.getAction()==KeyEvent.ACTION_UP) { if(choosingInsert) baySelect(node,baySlot,-1); else if(!insertBay.cancelAction()) exitBay(); }
            return true;
        }
        if (soundEditor!=null && !controlClipPage) return soundEditor.keyEvent(event);
        if (arrangement != null && !controlClipPage) return arrangement.key(event);
        if (recordClipSlot >= 0 && matrixFocus && !controlClipPage && event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_SELECT) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) undoClipGesture();
            return true;
        }
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK
                || event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B && (!matrixFocus || controlClipPage)) {
            if (controls != null && controls.detailOpen()) {
                if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled()) controls.backFromDetail();
                return true;
            }
        }
        if (event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_L2) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) toggleAnalysis();
            return true;
        }
        if (controller.key(event)) return true;
        int code = event.getKeyCode();
        if (code != KeyEvent.KEYCODE_BUTTON_START && code != KeyEvent.KEYCODE_BUTTON_L1
                && code != KeyEvent.KEYCODE_BUTTON_R1) {
            return (!matrixFocus || soundClipControls()) && controls != null && controls.navigate(event);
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
