package com.s3g.fizr;

import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.content.SharedPreferences;
import android.hardware.display.DisplayManager;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Display;
import android.view.KeyEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.LinearLayout;

import java.util.Locale;

import static com.s3g.fizr.FizrStyle.*;

public final class FizrActivity extends Activity implements DisplayManager.DisplayListener {
    final float[] telemetry = new float[FizrState.READOUT];
    FizrState patch;
    boolean wires, trim, editMotion, running, statusError;
    int brush, route, node, page;
    String status = "STEREO  ·  READY";

    private final Handler ui = new Handler(Looper.getMainLooper());
    private final Runnable tick = this::refresh;
    private FizrAudio audio;
    private AudioManager audioManager;
    private AudioFocusRequest focus;
    private DisplayManager displays;
    private SharedPreferences prefs;
    private FizrPatchView graph;
    private FizrPanel fallback, deck;
    private Presentation lower;
    private boolean visible, focusHeld;
    private long nextStatus;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        prefs = getSharedPreferences("patch", Context.MODE_PRIVATE);
        patch = FizrState.decode(prefs.getString("data", null));
        brush = Math.max(-100, Math.min(100, prefs.getInt("brush", 36)));
        wires = prefs.getBoolean("wires", false);
        trim = prefs.getBoolean("trim", false);
        editMotion = prefs.getBoolean("editMotion", false);
        route = Math.max(0, Math.min(FizrState.ROUTES - 1, prefs.getInt("route", 0)));
        node = route / FizrState.NODES;
        audio = new FizrAudio();
        audio.patch(patch);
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
        if (lower != null && lower.getDisplay().getDisplayId() == id) closeControls();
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
            audio.patch(patch);
            int result = audio.start();
            if (result != 0) {
                pause(true);
                showError(result);
            } else audio.run(true);
        }
        audio.meter(telemetry);
        long now = android.os.SystemClock.uptimeMillis();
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

    private FizrPanel panel() { return deck == null ? fallback : deck; }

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
        graph.viewChanged();
        panel().refresh();
        saveInterface();
    }

    void setTools(boolean trimming, boolean motion) {
        graph.finishGesture();
        trim = trimming;
        editMotion = motion;
        panel().refresh();
        graph.invalidate();
        saveInterface();
    }

    void setBrush(int value) { brush = value; }

    void edit(int index, int value, boolean commit) {
        if (patch.set(index, value)) patchChanged(commit);
    }

    void patchChanged(boolean commit) {
        audio.patch(patch);
        panel().refresh();
        graph.invalidate();
        if (commit) savePatch();
    }

    void savePatch() {
        prefs.edit().putString("data", patch.encode()).putInt("route", route).putInt("brush", brush).apply();
    }

    private void saveInterface() {
        prefs.edit().putBoolean("wires", wires).putBoolean("trim", trim)
                .putBoolean("editMotion", editMotion).putInt("route", route).apply();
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
        audio.patch(patch);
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
        running = false;
        audio.run(false);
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
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        return controls(event, panel()) || super.dispatchKeyEvent(event);
    }

    private boolean controls(KeyEvent event, FizrPanel controls) {
        int code = event.getKeyCode();
        if (code != KeyEvent.KEYCODE_BUTTON_START && code != KeyEvent.KEYCODE_BUTTON_L1
                && code != KeyEvent.KEYCODE_BUTTON_R1) return controls != null && controls.navigate(event);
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
