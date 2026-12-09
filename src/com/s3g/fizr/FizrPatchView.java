package com.s3g.fizr;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.view.MotionEvent;
import android.view.View;

import java.util.Locale;

import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

final class FizrPatchView extends View {
    private static final float WIDTH = 960, HEIGHT = 540;
    private static final float GRID_X = 66, GRID_Y = 81, CELL = 50;
    private static final float SOURCE_X = 69, DEST_X = 457, PORT_Y = 111, PORT_GAP = 48;
    private static final float DETAIL_X = 519;
    private final FizrActivity app;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path cable = new Path();
    private final boolean[] visited = new boolean[ROUTES];
    private float scale = 1, left, top, downX, downY, lastX, lastY;
    private int pointer = -1, startRoute = -1, cableSource = -1, trimBase;
    private boolean dragging, edited;

    FizrPatchView(Context context, FizrActivity activity) {
        super(context);
        app = activity;
        setClickable(true);
        setBackgroundColor(BACK);
        setContentDescription("Feedback matrix. Sources are columns, destinations are rows.");
    }

    void viewChanged() {
        finishGesture();
        setContentDescription(app.wires ? "Feedback wires. Drag from source to destination."
                : "Feedback matrix. Sources are columns, destinations are rows.");
        invalidate();
    }

    @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        scale = Math.max(.01f, Math.min(w / WIDTH, h / HEIGHT));
        left = (w - WIDTH * scale) * .5f;
        top = (h - HEIGHT * scale) * .5f;
    }

    @Override protected void onDraw(Canvas canvas) {
        int save = canvas.save();
        canvas.translate(left, top);
        canvas.scale(scale, scale);
        text(canvas, app.wires ? "WIRES" : "MATRIX", 30, 32, TEXT, 20, true);
        text(canvas, "s3g FIZR", 930, 32, DIM, 16, false, Paint.Align.RIGHT);
        line(canvas, 30, 45, 930, 45, LINE, 1);
        line(canvas, 492, 60, 492, 506, LINE, 1);
        if (app.wires) drawWires(canvas);
        else drawGrid(canvas);
        drawRoute(canvas);
        canvas.restoreToCount(save);
    }

    private void drawGrid(Canvas canvas) {
        text(canvas, "SOURCE", 66, 63, DIM, 11, false);
        text(canvas, "DEST", 19, 72, DIM, 10, false);
        for (int i = 0; i < NODES; i++) {
            text(canvas, Integer.toString(i + 1), GRID_X + (i + .5f) * CELL, 74, DIM, 15, true, Paint.Align.CENTER);
            text(canvas, Integer.toString(i + 1), 45, GRID_Y + (i + .57f) * CELL, DIM, 15, true, Paint.Align.CENTER);
        }
        for (int id = 0; id < ROUTES; id++) {
            float x = GRID_X + (id % NODES) * CELL, y = GRID_Y + (id / NODES) * CELL;
            int value = app.patch.value[(app.editMotion ? MOTION : 0) + id];
            int polarity = color(value);
            rect(canvas, x, y, x + CELL - 2, y + CELL - 2, PLOT);
            if (id / NODES == id % NODES) rect(canvas, x + 1, y + 1, x + CELL - 3, y + CELL - 3, PANEL);
            if (value != 0) {
                int alpha = 32 + Math.abs(value) * 106 / 100;
                rect(canvas, x + 1, y + 1, x + CELL - 3, y + CELL - 3, alpha(polarity, alpha));
                text(canvas, value > 0 ? "+" + value : Integer.toString(value), x + 24, y + 24,
                        TEXT, 14, true, Paint.Align.CENTER);
                float actual = Math.min(1, Math.abs(app.telemetry[id]));
                if (app.running) rect(canvas, x + 5, y + 36, x + 5 + actual * 38, y + 39, polarity);
            } else {
                line(canvas, x + 22, y + 24, x + 27, y + 24, LINE, 1);
            }
            if (app.route == id) stroke(canvas, x, y, x + CELL - 2, y + CELL - 2, HIT, 2);
        }
        text(canvas, app.editMotion ? "MOTION WEIGHT" : app.trim ? "DRAG TO TRIM" : "SIGNED GAIN", 66, 505, DIM, 13, false);
    }

    private void drawWires(Canvas canvas) {
        text(canvas, "SOURCE", 31, 73, DIM, 13, false);
        text(canvas, "DEST", 464, 73, DIM, 13, false, Paint.Align.RIGHT);
        for (int route = 0; route < ROUTES; route++) {
            if (route != app.route && app.patch.value[route] != 0) drawWire(canvas, route, false);
        }
        if (app.patch.value[app.route] != 0) drawWire(canvas, app.route, true);
        else {
            makeCable(portY(app.route % NODES), portY(app.route / NODES), DEST_X);
            paint.setStyle(Paint.Style.STROKE);
            paint.setColor(0x60465347);
            paint.setStrokeWidth(1.2f);
            canvas.drawPath(cable, paint);
        }
        if (cableSource >= 0 && pointer >= 0 && dragging) {
            makeCable(portY(cableSource), lastY, Math.max(SOURCE_X, lastX));
            paint.setStyle(Paint.Style.STROKE);
            paint.setColor(HIT);
            paint.setStrokeWidth(3);
            canvas.drawPath(cable, paint);
        }
        for (int i = 0; i < NODES; i++) {
            float y = portY(i);
            boolean source = i == app.route % NODES || i == cableSource;
            boolean destination = i == app.route / NODES;
            rect(canvas, SOURCE_X - 9, y - 9, SOURCE_X + 9, y + 9, source ? HIT : PANEL);
            rect(canvas, DEST_X - 9, y - 9, DEST_X + 9, y + 9, destination ? HIT : PANEL);
            stroke(canvas, SOURCE_X - 9, y - 9, SOURCE_X + 9, y + 9, source ? HIT : DIM, 1.1f);
            stroke(canvas, DEST_X - 9, y - 9, DEST_X + 9, y + 9, destination ? HIT : DIM, 1.1f);
            text(canvas, Integer.toString(i + 1), SOURCE_X - 28, y + 5, source ? HIT : TEXT, 16, true);
            text(canvas, Integer.toString(i + 1), DEST_X + 18, y + 5, destination ? HIT : TEXT, 16, true);
        }
    }

    private static float portY(int i) { return PORT_Y + PORT_GAP * i; }

    private void makeCable(float y0, float y1, float x1) {
        float bend = .38f * (x1 - SOURCE_X);
        cable.rewind();
        cable.moveTo(SOURCE_X, y0);
        cable.cubicTo(SOURCE_X + bend, y0, x1 - bend, y1, x1, y1);
    }

    private void drawWire(Canvas canvas, int route, boolean selected) {
        int sign = app.patch.value[route];
        int polarity = color(sign);
        float live = Math.min(1, Math.abs(app.telemetry[route]));
        float energy = Math.min(1, 2.5f * live * app.telemetry[METER + route % NODES]);
        makeCable(portY(route % NODES), portY(route / NODES), DEST_X);
        paint.setStyle(Paint.Style.STROKE);
        if (selected) {
            paint.setColor(0xc5d8f1a6);
            paint.setStrokeWidth(5.0f + .034f * Math.abs(sign));
            canvas.drawPath(cable, paint);
        }
        paint.setColor(alpha(polarity, selected ? 255 : 87 + (int) (75 * live + 80 * energy)));
        paint.setStrokeWidth(1.1f + .028f * Math.abs(sign) + 3.2f * live);
        canvas.drawPath(cable, paint);
    }

    private void drawRoute(Canvas canvas) {
        int route = app.route;
        int dest = route / NODES, source = route % NODES;
        int stored = app.patch.value[route];
        text(canvas, "ROUTE", DETAIL_X, 75, DIM, 13, true);
        text(canvas, "S" + (source + 1) + "  →  D" + (dest + 1), DETAIL_X, 110, TEXT, 30, true);
        rect(canvas, DETAIL_X, 126, 930, 194, PANEL);
        number(canvas, "GAIN", FizrState.signed(stored), DETAIL_X + 12, color(stored));
        number(canvas, "MOTION", FizrState.signed(app.patch.value[MOTION + route]), DETAIL_X + 145, TEXT);
        number(canvas, "LIVE", app.running ? FizrState.signed(Math.round(app.telemetry[route] * 100)) : "—",
                DETAIL_X + 278, HIT);

        text(canvas, "NODE", DETAIL_X, 229, DIM, 13, true);
        text(canvas, ENGINES[app.patch.value[node(dest, KIND)]], 929, 229, DIM, 13, false, Paint.Align.RIGHT);
        for (int i = 0; i < NODES; i++) {
            float y = 248 + 26 * i;
            text(canvas, "N" + (i + 1), DETAIL_X, y + 12, i == dest ? HIT : DIM, 13, true);
            rect(canvas, DETAIL_X + 39, y + 4, 929, y + 13, LINE);
            canvas.drawRect(DETAIL_X + 39, y + 4, DETAIL_X + 39 + meterWidth(app.telemetry[METER + i]) * 371,
                    y + 13, filled(i == dest ? HIT : 0xff7b9b7f));
        }
        line(canvas, DETAIL_X, 469, 929, 469, LINE, 1);
        text(canvas, "OUT", DETAIL_X, 494, DIM, 13, true);
        text(canvas, app.running ? db(app.telemetry[MASTER]) : "PAUSED", 929, 494, DIM, 13, false, Paint.Align.RIGHT);
        float m = meterWidth(app.telemetry[MASTER]);
        rect(canvas, DETAIL_X + 55, 484, 835, 492, LINE);
        rect(canvas, DETAIL_X + 55, 484, DETAIL_X + 55 + 261 * m, 492, HIT);
    }

    private void number(Canvas canvas, String label, String value, float x, int color) {
        text(canvas, label, x, 147, DIM, 11, false);
        text(canvas, value, x, 178, color, 23, true);
    }

    private static String db(float amplitude) {
        return amplitude <= .0001f ? "–∞ dB" : String.format(Locale.US, "%.0f dB", 20 * Math.log10(amplitude));
    }

    private static float meterWidth(float amplitude) {
        return amplitude <= .001f ? 0 : Math.min(1, 1f + (float) Math.log10(amplitude) / 3f);
    }

    private static int alpha(int color, int opacity) { return color & 0xffffff | Math.min(255, opacity) << 24; }
    private static int color(int value) { return value == 0 ? DIM : value > 0 ? POS : NEG; }

    private Paint filled(int color) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(color);
        return paint;
    }

    private void rect(Canvas canvas, float l, float t, float r, float b, int color) {
        canvas.drawRect(l, t, r, b, filled(color));
    }

    private void stroke(Canvas canvas, float l, float t, float r, float b, int color, float width) {
        paint.setStyle(Paint.Style.STROKE);
        paint.setColor(color);
        paint.setStrokeWidth(width);
        canvas.drawRect(l, t, r, b, paint);
    }

    private void line(Canvas canvas, float x, float y, float x1, float y1, int color, float width) {
        paint.setStrokeWidth(width);
        paint.setColor(color);
        canvas.drawLine(x, y, x1, y1, paint);
    }

    private void text(Canvas canvas, String message, float x, float y, int ink, int size, boolean heavy) {
        text(canvas, message, x, y, ink, size, heavy, Paint.Align.LEFT);
    }

    private void text(Canvas canvas, String message, float x, float y, int ink, int size, boolean heavy, Paint.Align align) {
        filled(ink);
        paint.setTypeface(mono(getContext(), heavy));
        paint.setTextAlign(align);
        paint.setTextSize(size);
        canvas.drawText(message, x, y, paint);
    }

    private int cell(float x, float y) {
        if (x < GRID_X || y < GRID_Y || x >= GRID_X + NODES * CELL || y >= GRID_Y + NODES * CELL) return -1;
        return route((int) ((y - GRID_Y) / CELL), (int) ((x - GRID_X) / CELL));
    }

    private int port(float x, float y, boolean source) {
        if (Math.abs(x - (source ? SOURCE_X : DEST_X)) > 37) return -1;
        int candidate = Math.round((y - PORT_Y) / PORT_GAP);
        return candidate >= 0 && candidate < NODES && Math.abs(y - portY(candidate)) < 21 ? candidate : -1;
    }

    private int hitWire(float x, float y) {
        if (x <= SOURCE_X || x >= DEST_X) return -1;
        float position = (x - SOURCE_X) / (DEST_X - SOURCE_X);
        // Invert the horizontal component of the cubic so contact follows the actual cable.
        float a = 0, b = 1, t = position;
        for (int i = 0; i < 9; i++) {
            t = (a + b) * .5f;
            float u = 1 - t;
            float projected = 3 * u * u * t * .38f + 3 * u * t * t * .62f + t * t * t;
            if (projected < position) a = t;
            else b = t;
        }
        float blend = t * t * (3 - 2 * t), bestDistance = 12;
        int best = -1;
        for (int id = 0; id < ROUTES; id++) {
            if (app.patch.value[id] == 0) continue;
            float from = portY(id % NODES), to = portY(id / NODES);
            float distance = Math.abs(y - from - blend * (to - from));
            if (distance < bestDistance) { bestDistance = distance; best = id; }
        }
        return best;
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            float x = (event.getX() - left) / scale, y = (event.getY() - top) / scale;
            startRoute = app.wires ? hitWire(x, y) : cell(x, y);
            cableSource = app.wires ? port(x, y, true) : -1;
            if (startRoute < 0 && cableSource < 0) return false;
            pointer = event.getPointerId(0);
            downX = lastX = x;
            downY = lastY = y;
            edited = dragging = false;
            java.util.Arrays.fill(visited, false);
            if (startRoute >= 0) {
                trimBase = app.patch.value[target(startRoute)];
                app.selectRoute(startRoute);
            }
            getParent().requestDisallowInterceptTouchEvent(true);
            return true;
        }
        if (pointer < 0) return true;
        int index = event.findPointerIndex(pointer);
        if (action == MotionEvent.ACTION_CANCEL) {
            finishGesture();
        } else if (index >= 0 && action == MotionEvent.ACTION_MOVE) {
            for (int i = 0; i < event.getHistorySize(); i++) {
                move((event.getHistoricalX(index, i) - left) / scale, (event.getHistoricalY(index, i) - top) / scale);
            }
            move((event.getX(index) - left) / scale, (event.getY(index) - top) / scale);
        } else if (index >= 0 && event.getActionIndex() == index
                && (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP)) {
            float x = (event.getX(index) - left) / scale, y = (event.getY(index) - top) / scale;
            move(x, y);
            if (app.wires) {
                int dest = port(x, y, false);
                if (cableSource >= 0 && dest >= 0) {
                    int route = route(dest, cableSource);
                    app.selectRoute(route);
                    edited |= app.patch.set(route, app.patch.value[route] == 0 ? app.brush : 0);
                    if (edited) app.patchChanged(false);
                }
            } else if (!dragging && !app.trim && !app.editMotion && startRoute >= 0) {
                int base = app.patch.value[startRoute];
                int magnitude = Math.max(1, Math.abs(app.brush));
                int next = app.brush == 0 ? 0 : base == 0 ? app.brush : Integer.signum(base) == Integer.signum(app.brush)
                        ? -Integer.signum(base) * magnitude : 0;
                edited |= app.patch.set(startRoute, next);
                if (edited) app.patchChanged(false);
            }
            finishGesture();
            performClick();
        }
        return true;
    }

    private int target(int route) { return route + (app.editMotion ? MOTION : 0); }

    private void move(float x, float y) {
        if (!dragging && Math.hypot(x - downX, y - downY) < 7) return;
        dragging = true;
        if (app.wires) {
            lastX = x;
            lastY = y;
            invalidate();
            return;
        }
        boolean changed = false;
        if (app.trim) {
            changed = app.patch.set(target(startRoute), trimBase + Math.round((downY - y) * .8f));
        } else {
            int samples = Math.max(1, (int) Math.ceil(Math.hypot(x - lastX, y - lastY) / (CELL * .33f)));
            for (int i = 0; i <= samples; i++) {
                float d = i / (float) samples;
                int hit = cell(lastX + (x - lastX) * d, lastY + (y - lastY) * d);
                if (hit >= 0 && !visited[hit]) {
                    visited[hit] = true;
                    changed |= app.patch.set(target(hit), app.brush);
                    app.selectRoute(hit);
                }
            }
        }
        edited |= changed;
        if (changed) app.patchChanged(false);
        lastX = x;
        lastY = y;
    }

    void finishGesture() {
        if (pointer < 0) return;
        if (edited) app.savePatch();
        pointer = startRoute = cableSource = -1;
        edited = dragging = false;
        if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(false);
        invalidate();
    }

    @Override public boolean performClick() { return super.performClick(); }
}
