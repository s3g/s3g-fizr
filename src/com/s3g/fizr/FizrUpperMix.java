package com.s3g.fizr;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;
import java.util.Arrays;
import java.util.Locale;
import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

/** Wide strip and monitor panels in the same 960 x 540 coordinates as the patch. */
final class FizrUpperMix {
    private static final int LEFT = 30, WIDTH = 100, TOP = 78, BOTTOM = 522, FADER_TOP = 176, FADER_END = 419;
    private static final int CLOSE = 2, OPEN_PAN = 3, OTHER_STRIPS = 4, FIRST_METER_TAB = 5;
    private static final int MUTE_BUTTON = 8, SOLO_BUTTON = MUTE_BUTTON + NODES, SELECT_NODE = SOLO_BUTTON + NODES;
    private static final int HEADER_WIDTH = 150, PAN_X = 624, BACK_X = 780;
    private static final float HEADER_TOP = 20.5f, HEADER_BOTTOM = 73.5f;
    private static final float SWITCH_TOP = 458.5f, SWITCH_BOTTOM = 507;
    private static final int METER_TAB_X = 464, METER_TAB_STRIDE = 156;
    private static final FizrState DEFAULTS = new FizrState();
    private final FizrActivity app;
    private final View host;
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final BoxTouch[] faders = new BoxTouch[2 * (NODES + 1)];
    private final int[] owners = new int[faders.length], levels = new int[faders.length];
    private final String[] values = new String[101], nodeTitles = new String[NODES];
    private final FizrCanvasButton panKey, backKey, sendsKey, mixerKey;
    private final FizrCanvasButton[] meterTabs = new FizrCanvasButton[3];
    private final FizrCanvasButton[] mute = new FizrCanvasButton[NODES], solo = new FizrCanvasButton[NODES];
    private int commandPointer = -1, pressed = -1;
    private boolean inside, dispatching, pending, edited;
    private int shownReduction = -1;
    private String reductionLabel = "";

    FizrUpperMix(View host, FizrActivity app) {
        this.host = host;
        this.app = app;
        Arrays.fill(owners, -1);
        Arrays.fill(levels, -1);
        for (int i = 0; i < faders.length; i++) faders[i] = new BoxTouch(host);
        for (int i = 0; i <= 100; i++) values[i] = i + "%";
        sendsKey = FizrCanvasButton.command(host, "SENDS");
        mixerKey = FizrCanvasButton.command(host, "MIXER");
        panKey = FizrCanvasButton.command(host, "PAN");
        backKey = FizrCanvasButton.command(host, "BACK");
        meterTabs[0] = FizrCanvasButton.tab(host, "LEVEL");
        meterTabs[1] = FizrCanvasButton.tab(host, "SPECTRUM");
        meterTabs[2] = FizrCanvasButton.tab(host, "MIX");
        for (int i = 0; i < NODES; i++) {
            nodeTitles[i] = "N" + (i + 1);
            mute[i] = FizrCanvasButton.mixerSwitch(host, "M", RECORD);
            solo[i] = FizrCanvasButton.mixerSwitch(host, "S", HIT);
        }
    }

    private void stripBackground(Canvas c, int l, int r, boolean output) {
        box(c, l, TOP, r, BOTTOM, output ? PANEL : 0xff181c19);
        box(c, l, TOP, l + .75f, BOTTOM, LINE);
    }

    private void box(Canvas c, float l, float t, float r, float b, int color) {
        p.setColor(color);
        c.drawRect(l, t, r, b, p);
    }

    private void text(Canvas c, String value, float x, float y, int size, int color, boolean center) {
        p.setTypeface(mono(host.getContext(), false));
        p.setTextAlign(center ? Paint.Align.CENTER : Paint.Align.LEFT);
        p.setColor(color);
        p.setTextSize(size);
        c.drawText(value, x, y, p);
    }

    private boolean pressed(int command) { return inside && pressed == command; }

    private void command(Canvas c, FizrCanvasButton key, int id, int x, float viewScale) {
        key.draw(c, x, HEADER_TOP, x + HEADER_WIDTH, HEADER_BOTTOM, viewScale, pressed(id));
    }

    void meters(Canvas c, FizrAnalysisDisplay display, FizrNodeMeters bars, float viewScale) {
        text(c, "METERS", 30, 53, 19, TEXT, false);
        for (int i = 0; i < meterTabs.length; i++) {
            int x = METER_TAB_X + i * METER_TAB_STRIDE;
            FizrCanvasButton tab = meterTabs[i];
            tab.selectTab(app.meterPage == i);
            tab.draw(c, x, HEADER_TOP, x + HEADER_WIDTH, 77, viewScale, pressed(FIRST_METER_TAB + i));
        }
        if (app.meterPage == FizrActivity.MIX_METERS) {
            display.draw(c, app.outputActive(), 0);
            float gain = app.outputActive() ? app.telemetry[MASTER + 1] : 1f;
            int tenths = (int) Math.round(-200 * Math.log10(Math.max(.001f, Math.min(1f, gain))));
            if (tenths != shownReduction) {
                shownReduction = tenths;
                reductionLabel = String.format(Locale.US, "LIMITER   %.1f dB reduction", tenths * .1f);
            }
            text(c, reductionLabel, 68, 519, 14, DIM, false);
        } else if (app.meterPage == FizrActivity.SPECTRUM_METERS) {
            display.drawNodes(c, app.outputActive(), app.node);
        } else {
            int save = c.save();
            c.translate(30, 96);
            bars.drawBars(c, 900, 410, display);
            c.restoreToCount(save);
        }
    }

    void mixer(Canvas c, float viewScale) {
        text(c, app.mixSends ? "SENDS   /   NODES" : "MIX   /   NODES", 30, 53, 19, TEXT, false);
        command(c, app.mixSends ? mixerKey : sendsKey, OTHER_STRIPS, PAN_X - 156, viewScale);
        command(c, panKey, OPEN_PAN, PAN_X, viewScale);
        command(c, backKey, CLOSE, BACK_X, viewScale);
        box(c, LEFT, 76, BACK_X + HEADER_WIDTH, 77, LINE);
        for (int i = 0; i <= NODES; i++) {
            int l = LEFT + i * WIDTH, r = l + WIDTH - 5, mid = (l + r) / 2;
            boolean out = i == NODES;
            if (app.mixSends) {
                drawSendStrip(c, i, l, r, mid);
                continue;
            }
            int value = app.displayedValue(out ? OUT : node(i, LEVEL));
            stripBackground(c, l, r, out);
            text(c, out ? "MAIN" : nodeTitles[i], mid, 110, 17, i == app.node ? HIT : TEXT, true);
            text(c, out ? "OUTPUT" : ENGINES[app.displayedValue(node(i, KIND))], mid, 137, 11, DIM, true);
            box(c, l + 7, 147, r - 7, 148, i == app.node ? HIT : LINE);
            if (!out) {
                float balance = FizrPanRing.rightFraction(app, i);
                float marker = l + 8 + (r - l - 16) * balance;
                box(c, marker - 1, 144, marker + 1, 151, HIT);
            }
            int end = out ? 484 : FADER_END;
            int y = end - (end - FADER_TOP) * value / 100;
            drawFader(c, mid, end, y, 13, HIT);
            float peak = out ? app.telemetry[MASTER] : app.running ? app.telemetry[METER + i] : 0;
            float height = (float) Math.max(0, Math.min(1, 1 + Math.log10(Math.max(.001, peak)) / 3));
            box(c, r - 9, end - height * (end - FADER_TOP), r - 6, end, 0xff8ee6ce);
            text(c, values[value], mid, out ? 510 : 449, 14, TEXT, true);
            if (!out) {
                mute[i].switchOn(app.displayedValue(MUTE + i) != 0);
                solo[i].switchOn(app.displayedValue(SOLO + i) != 0);
                mute[i].draw(c, l + 2, SWITCH_TOP, mid - 3, SWITCH_BOTTOM, viewScale, pressed(MUTE_BUTTON + i));
                solo[i].draw(c, mid + 3, SWITCH_TOP, r - 2, SWITCH_BOTTOM, viewScale, pressed(SOLO_BUTTON + i));
            }
        }
    }

    static int sendParameter(int fader) {
        int strip = fader / 2;
        boolean reverb = (fader & 1) != 0;
        if (strip == NODES) return reverb ? VERB_RETURN : DELAY_RETURN;
        return (reverb ? VERB_SEND : DELAY_SEND) + strip;
    }

    private void drawSendStrip(Canvas c, int i, int l, int r, int mid) {
        boolean returns = i == NODES;
        stripBackground(c, l, r, returns);
        text(c, returns ? "RETURNS" : nodeTitles[i], mid, 110, 16, i == app.node ? HIT : TEXT, true);
        box(c, l + 7, 147, r - 7, 148, i == app.node ? HIT : LINE);
        for (int side = 0; side < 2; side++) {
            int x = side == 0 ? (l + mid) / 2 : (r + mid) / 2;
            int color = side == 0 ? HIT : 0xff8ee6ce;
            int value = app.displayedValue(sendParameter(2 * i + side));
            int y = 466 - (466 - FADER_TOP) * value / 100;
            text(c, side == 0 ? "DLY" : "REV", x, 137, 11, color, true);
            if (app.sendFocus == i * 2 + side) box(c, x - 12, 146.5f, x + 12, 148.5f, color);
            drawFader(c, x, 466, y, 9, color);
            text(c, values[value], x, 501, 13, TEXT, true);
        }
    }

    private void drawFader(Canvas c, int x, int end, int y, int halfWidth, int accent) {
        for (int tick = 0; tick <= 10; tick++) {
            int mark = end - (end - FADER_TOP) * tick / 10;
            int reach = tick % 5 == 0 ? halfWidth : halfWidth / 2;
            box(c, x - reach, mark, x + reach, mark + .75f, LINE);
        }
        box(c, x - .6f, FADER_TOP, x + .6f, end, LINE);
        box(c, x - .8f, y, x + .8f, end, accent);
        box(c, x - halfWidth, y - 1.4f, x + halfWidth, y + 1.4f, TEXT);
    }

    private static int strip(float x) {
        if (x < LEFT || x >= LEFT + 9 * WIDTH)
            return -1;
        int i = (int) (x - LEFT) / WIDTH;
        return x < LEFT + (i + 1) * WIDTH - 5 ? i : -1;
    }

    // Header and toggle commands commit on release in the original target.
    private int commandAt(float x, float y) {
        if (app.mixerOpen && y >= HEADER_TOP && y < HEADER_BOTTOM) {
            if (x >= PAN_X - 156 && x < PAN_X - 156 + HEADER_WIDTH) return OTHER_STRIPS;
            if (x >= PAN_X && x < PAN_X + HEADER_WIDTH) return OPEN_PAN;
            if (x >= BACK_X && x < BACK_X + HEADER_WIDTH) return CLOSE;
        } else if (!app.mixerOpen && y >= HEADER_TOP && y < 77) {
            float tab = x - METER_TAB_X;
            if (tab >= 0 && tab < meterTabs.length * METER_TAB_STRIDE && tab % METER_TAB_STRIDE < HEADER_WIDTH)
                return FIRST_METER_TAB + (int)(tab / METER_TAB_STRIDE);
        }
        int i = strip(x);
        if (app.mixerOpen && i >= 0 && i < NODES) {
            if (y >= TOP && y < 150)
                return SELECT_NODE + i;
            if (!app.mixSends && y >= SWITCH_TOP && y < SWITCH_BOTTOM) {
                int l = LEFT + i * WIDTH, r = l + WIDTH - 5, mid = (l + r) / 2;
                if (x >= l + 2 && x < mid - 3) return MUTE_BUTTON + i;
                if (x >= mid + 3 && x < r - 2) return SOLO_BUTTON + i;
            }
        }
        return -1;
    }

    boolean touch(MotionEvent event, float left, float top, float scale) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_CANCEL) {
            finish();
            return true;
        }
        int activateOnRelease = -1;
        dispatching = true;
        for (int index = 0; index < event.getPointerCount(); index++) {
            int id = event.getPointerId(index);
            float x = (event.getX(index) - left) / scale;
            float y = (event.getY(index) - top) / scale;
            boolean changed = index == event.getActionIndex();
            if (changed && (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN)) {
                beginPointer(event, index, x, y, top, scale);
                continue;
            }
            boolean release = changed && (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP);
            if (id == commandPointer) {
                inside = commandAt(x, y) == pressed;
                if (release) {
                    if (inside) activateOnRelease = pressed;
                    commandPointer = pressed = -1;
                }
                host.invalidate();
                continue;
            }
            for (int i = 0; i < owners.length; i++) {
                if (owners[i] != id) continue;
                MotionEvent point = singlePointer(event, index, release ? MotionEvent.ACTION_UP : MotionEvent.ACTION_MOVE);
                faders[i].event(point);
                point.recycle();
                if (release) owners[i] = -1;
                break;
            }
        }
        dispatching = false;
        flushLevels();
        if (activateOnRelease >= 0) activate(activateOnRelease);
        return true;
    }

    private void beginPointer(MotionEvent event, int index, float x, float y, float top, float scale) {
        int id = event.getPointerId(index);
        int command = commandAt(x, y);
        if (command >= 0) {
            if (commandPointer < 0) {
                commandPointer = id;
                pressed = command;
                inside = true;
                host.invalidate();
            }
            return;
        }
        int i = strip(x);
        boolean sends = app.mixSends;
        if (!app.mixerOpen || i < 0 || y < 151 || y > (sends || i == NODES ? 511 : 455)) return;
        int fader = sends ? i * 2 + (x < LEFT + i * WIDTH + (WIDTH - 5) / 2 ? 0 : 1) : i;
        if (owners[fader] >= 0) return;
        owners[fader] = id;
        if (sends) app.selectSend(fader);
        else if (i < NODES) app.selectNode(i);
        FizrState patch = app.patch;
        int param = sends ? sendParameter(fader) : i == NODES ? OUT : node(i, LEVEL);
        int end = sends ? 466 : i == NODES ? 484 : FADER_END;
        MotionEvent down = singlePointer(event, index, MotionEvent.ACTION_DOWN);
        faders[fader].begin(down, patch, param, () -> app.mixerOpen && sends == app.mixSends && app.patch == patch,
                () -> queueLevel(fader, DEFAULTS.value[param]), point -> {
                    if (point.getActionMasked() == MotionEvent.ACTION_CANCEL) return;
                    float position = (point.getY() - top) / scale;
                    queueLevel(fader, Math.round(100 * (end - position) / (end - FADER_TOP)));
                });
        down.recycle();
    }

    // Each strip's tap/drag recognizer sees only the finger that owns that strip.
    private static MotionEvent singlePointer(MotionEvent source, int index, int action) {
        return MotionEvent.obtain(source.getDownTime(), source.getEventTime(), action,
                source.getX(index), source.getY(index), source.getMetaState());
    }

    private void queueLevel(int strip, int value) {
        levels[strip] = Math.max(0, Math.min(100, value));
        pending = true;
        if (!dispatching) flushLevels(); // A single tap is confirmed after the double-tap interval.
    }

    private void flushLevels() {
        if (pending) {
            edited |= app.mixSends ? app.editSendLevels(levels) : app.editMixerLevels(levels);
            Arrays.fill(levels, -1);
            pending = false;
        }
        if (!edited) return;
        for (int id : owners) if (id >= 0) return;
        edited = false;
        app.savePatch();
    }

    private void activate(int command) {
        if (command == CLOSE) app.setMixerOpen(false);
        else if (command >= FIRST_METER_TAB && command < FIRST_METER_TAB + meterTabs.length) app.setMeterPage(command-FIRST_METER_TAB);
        else if (command == OTHER_STRIPS) app.openStrips(!app.mixSends);
        else if (command == OPEN_PAN) app.openPan();
        else if (command >= SELECT_NODE) app.selectNode(command - SELECT_NODE);
        else {
            boolean mute = command < SOLO_BUTTON;
            int i = command - (mute ? MUTE_BUTTON : SOLO_BUTTON);
            int param = (mute ? MUTE : SOLO) + i;
            app.selectNode(i);
            app.edit(param, 1 - app.displayedValue(param), true);
        }
    }

    void finish() {
        for (BoxTouch fader : faders) fader.clear();
        Arrays.fill(owners, -1);
        commandPointer = pressed = -1;
        flushLevels();
        host.invalidate();
    }
}
