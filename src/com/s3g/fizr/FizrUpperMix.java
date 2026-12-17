package com.s3g.fizr;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;
import java.util.Locale;
import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

/** Wide strip and monitor panels in the same 960 x 540 coordinates as the patch. */
final class FizrUpperMix {
    private static final int LEFT = 30, WIDTH = 100, TOP = 78, BOTTOM = 522, FADER_TOP = 176, FADER_END = 419;
    private static final int CLOSE = 2, NODE_METERS = 3, MIX_METERS = 4, OPEN_PAN = 5;
    private static final int MUTE_BUTTON = 8, SOLO_BUTTON = MUTE_BUTTON + NODES, SELECT_NODE = SOLO_BUTTON + NODES;
    private static final int HEADER_WIDTH = 150, PAN_X = 624, BACK_X = 780;
    private static final float HEADER_TOP = 20.5f, HEADER_BOTTOM = 73.5f;
    private static final float SWITCH_TOP = 458.5f, SWITCH_BOTTOM = 507;
    private static final int METER_TAB_X = 620, METER_TAB_STRIDE = 156;
    private static final FizrState DEFAULTS = new FizrState();
    private final FizrActivity app;
    private final View host;
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final BoxTouch field;
    private final String[] values = new String[101], nodeTitles = new String[NODES];
    private final FizrCanvasButton panKey, backKey, nodesTab, mixTab;
    private final FizrCanvasButton[] mute = new FizrCanvasButton[NODES], solo = new FizrCanvasButton[NODES];
    private int active = -1, pressed = -1;
    private boolean inside;
    private float scale, offset;
    private boolean edited;
    private int shownReduction = -1;
    private String reductionLabel = "";

    FizrUpperMix(View host, FizrActivity app) {
        this.host = host;
        this.app = app;
        field = new BoxTouch(host);
        for (int i = 0; i <= 100; i++) values[i] = i + "%";
        panKey = FizrCanvasButton.command(host, "PAN");
        backKey = FizrCanvasButton.command(host, "BACK");
        nodesTab = FizrCanvasButton.tab(host, "NODES");
        mixTab = FizrCanvasButton.tab(host, "MIX");
        for (int i = 0; i < NODES; i++) {
            nodeTitles[i] = "N" + (i + 1);
            mute[i] = FizrCanvasButton.mixerSwitch(host, "M", RECORD);
            solo[i] = FizrCanvasButton.mixerSwitch(host, "S", HIT);
        }
    }

    private void box(Canvas c, float l, float t, float r, float b, int color) {
        p.setColor(color);
        c.drawRect(l, t, r, b, p);
    }

    private void text(Canvas c, String value, float x, float y, int size, int color, boolean center) {
        p.setTypeface(mono(host.getContext(), true));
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
        for (int i = 0; i < 2; i++) {
            int x = METER_TAB_X + i * METER_TAB_STRIDE;
            FizrCanvasButton tab = i == 0 ? nodesTab : mixTab;
            tab.selectTab(app.meterMix == (i == 1));
            tab.draw(c, x, HEADER_TOP, x + HEADER_WIDTH, 77, viewScale, pressed(i == 0 ? NODE_METERS : MIX_METERS));
        }
        if (app.meterMix) {
            display.draw(c, app.running, 0);
            float gain = app.running ? app.telemetry[MASTER + 1] : 1f;
            int tenths = (int) Math.round(-200 * Math.log10(Math.max(.001f, Math.min(1f, gain))));
            if (tenths != shownReduction) {
                shownReduction = tenths;
                reductionLabel = String.format(Locale.US, "LIMITER   %.1f dB reduction", tenths * .1f);
            }
            text(c, reductionLabel, 68, 519, 14, DIM, false);
        } else {
            int save = c.save();
            c.translate(30, 96);
            bars.drawBars(c, 900, 410);
            c.restoreToCount(save);
        }
    }

    void mixer(Canvas c, float viewScale) {
        text(c, "MIX   /   NODES", 30, 53, 19, TEXT, false);
        command(c, panKey, OPEN_PAN, PAN_X, viewScale);
        command(c, backKey, CLOSE, BACK_X, viewScale);
        box(c, LEFT, 76, BACK_X + HEADER_WIDTH, 77, LINE);
        for (int i = 0; i <= NODES; i++) {
            int l = LEFT + i * WIDTH, r = l + WIDTH - 5, mid = (l + r) / 2;
            boolean out = i == NODES;
            int value = app.displayedValue(out ? OUT : node(i, LEVEL));
            box(c, l, TOP, r, BOTTOM, out ? ACTIVE : PANEL);
            text(c, out ? "MAIN" : nodeTitles[i], mid, 110, 17, i == app.node ? HIT : TEXT, true);
            text(c, out ? "OUTPUT" : ENGINES[app.displayedValue(node(i, KIND))], mid, 137, 11, DIM, true);
            box(c, l + 7, 147, r - 7, 149, i == app.node ? HIT : LINE);
            if (!out) {
                float balance = FizrPanRing.rightFraction(app, i);
                float marker = l + 8 + (r - l - 16) * balance;
                box(c, marker - 2, 144, marker + 2, 152, HIT);
            }
            int end = out ? 484 : FADER_END;
            int y = end - (end - FADER_TOP) * value / 100;
            for (int k = 0; k <= 10; k++) {
                int mark = end - (end - FADER_TOP) * k / 10;
                box(c, mid - 16, mark, mid + 16, mark + 1, LINE);
            }
            box(c, mid - 2, FADER_TOP, mid + 2, end, LINE);
            box(c, mid - 2, y, mid + 2, end, HIT);
            box(c, mid - 14, y - 4, mid + 14, y + 4, TEXT);
            float peak = app.running ? app.telemetry[out ? MASTER : METER + i] : 0;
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

    private static int strip(float x) {
        if (x < LEFT || x >= LEFT + 9 * WIDTH)
            return -1;
        int i = (int) (x - LEFT) / WIDTH;
        return x < LEFT + (i + 1) * WIDTH - 5 ? i : -1;
    }

    // Header and toggle commands commit on release in the original target.
    private int commandAt(float x, float y) {
        if (app.mixerOpen && y >= HEADER_TOP && y < HEADER_BOTTOM) {
            if (x >= PAN_X && x < PAN_X + HEADER_WIDTH) return OPEN_PAN;
            if (x >= BACK_X && x < BACK_X + HEADER_WIDTH) return CLOSE;
        } else if (!app.mixerOpen && y >= HEADER_TOP && y < 77) {
            float tab = x - METER_TAB_X;
            if (tab >= 0 && tab < HEADER_WIDTH) return NODE_METERS;
            if (tab >= METER_TAB_STRIDE && tab < METER_TAB_STRIDE + HEADER_WIDTH) return MIX_METERS;
        }
        int i = strip(x);
        if (app.mixerOpen && i >= 0 && i < NODES) {
            if (y >= TOP && y < 150)
                return SELECT_NODE + i;
            if (y >= SWITCH_TOP && y < SWITCH_BOTTOM) {
                int l = LEFT + i * WIDTH, r = l + WIDTH - 5, mid = (l + r) / 2;
                if (x >= l + 2 && x < mid - 3) return MUTE_BUTTON + i;
                if (x >= mid + 3 && x < r - 2) return SOLO_BUTTON + i;
            }
        }
        return -1;
    }

    boolean touch(MotionEvent e, float x, float y, float viewScale, float viewTop) {
        int action = e.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            pressed = commandAt(x, y);
            if (pressed >= 0) {
                inside = true;
                host.invalidate();
                return true;
            }
            int i = strip(x);
            if (!app.mixerOpen || i < 0 || y < 151 || y > (i == NODES ? 511 : 455))
                return false;
            active = i;
            scale = viewScale;
            offset = viewTop;
            final FizrState patch = app.patch;
            int param = i == NODES ? OUT : node(i, LEVEL);
            if (i < NODES)
                app.selectNode(i);
            field.begin(e, patch, param, () -> app.mixerOpen && app.patch == patch && (i == NODES || app.node == i),
                    () -> app.edit(param, DEFAULTS.value[param], true), event -> editFader(event, param, i));
            return true;
        }
        if (active >= 0) {
            field.event(e);
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL)
                active = -1;
            return true;
        }
        if (pressed < 0)
            return false;
        if (action == MotionEvent.ACTION_UP) {
            int command = pressed;
            pressed = -1;
            if (command == commandAt(x, y))
                activate(command);
        } else if (action == MotionEvent.ACTION_CANCEL) {
            pressed = -1;
        } else if (action == MotionEvent.ACTION_MOVE) {
            inside = pressed == commandAt(x, y);
        }
        host.invalidate();
        return true;
    }

    private void editFader(MotionEvent event, int param, int i) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_MOVE
            || action == MotionEvent.ACTION_UP) {
            int end = i == NODES ? 484 : FADER_END;
            int value = Math.round((end - (event.getY() - offset) / scale) * 100 / (end - FADER_TOP));
            app.edit(param, Math.max(0, Math.min(100, value)), false);
            edited = true;
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL)
            finishEdit();
    }
    private void finishEdit() {
        if (edited) {
            edited = false;
            app.savePatch();
        }
    }

    private void activate(int command) {
        if (command == CLOSE) app.setMixerOpen(false);
        else if (command == NODE_METERS || command == MIX_METERS) app.setMeterMix(command == MIX_METERS);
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
        field.clear();
        active = pressed = -1;
        finishEdit();
    }
}
