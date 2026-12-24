package com.s3g.fizr;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.os.SystemClock;
import android.view.MotionEvent;
import android.view.View;

import static com.s3g.fizr.FizrActivity.SCOPE_SAMPLES;
import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

final class FizrPatchView extends View {
    private static final float WIDTH = 960, HEIGHT = 540;
    private static final float GRID_X = 52, GRID_Y = 40, CELL = 59;
    private static final float SOURCE_X = 62, DEST_X = 490, PORT_Y = 57, PORT_GAP = 62;
    private static final float CABLE_BEND = .38f;
    private static final float DETAIL_X = 566, DETAIL_RIGHT = 928;
    private static final float PAD_X = 606, PAD_Y = 137, PAD_SIZE = 282;
    private static final float PAD_CENTER_X = PAD_X + PAD_SIZE * .5f, PAD_CENTER_Y = PAD_Y + PAD_SIZE * .5f;
    private static final float PAD_REACH = PAD_SIZE * .5f - 12;
    private static final float MODE_X = 744, MODE_WIDTH = (DETAIL_RIGHT - MODE_X) * .5f;
    private static final float MODE_TOP = 10, MODE_BOTTOM = 58, MODE_GAP = 4;
    private final FizrActivity app;
    private final FizrPanRing pan;
    private final FizrAnalysisDisplay analysis;
    private final FizrCanvasButton brushTab, routeTab;
    private final FizrUpperMix upperMix;
    final FizrFractureRelay relay;
    private final FizrNodeMeters nodeMeters;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path cable = new Path();
    private final Paint wirePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final boolean[] visited = new boolean[ROUTES];
    private final long[] routeFadeStart = new long[ROUTES];
    private final int[] routeFadeDuration = new int[ROUTES];
    private final float[] routeFadeOpacity = new float[ROUTES];
    private final int[] fadingGain = new int[ROUTES], fadingMod = new int[ROUTES];
    private final boolean[] fadingOut = new boolean[ROUTES], fadingValues = new boolean[ROUTES];
    private long drawTime;
    private boolean drawingFade;
    private float scale = 1, left, top, downX, downY, lastX, lastY;
    private int pointer = -1, startRoute = -1, cableSource = -1, trimBase;
    private int startGain, startWeight, padGain, padWeight;
    private boolean dragging, edited, editingPad, editingPan;

    FizrPatchView(Context context, FizrActivity activity) {
        super(context);
        app = activity;
        brushTab = FizrCanvasButton.tab(this, "BRUSH");
        routeTab = FizrCanvasButton.tab(this, "ROUTE");
        pan = new FizrPanRing(activity);
        relay = new FizrFractureRelay(app, this);
        upperMix = new FizrUpperMix(this, app);
        nodeMeters = new FizrNodeMeters(app);
        analysis = new FizrAnalysisDisplay(context);
        wirePaint.setStyle(Paint.Style.STROKE);
        wirePaint.setStrokeJoin(Paint.Join.ROUND);
        wirePaint.setStrokeCap(Paint.Cap.ROUND);
        setClickable(true);
        setDefaultFocusHighlightEnabled(false); // The matrix draws its own focus mark.
        setBackgroundColor(BACK);
        setContentDescription("Feedback matrix. Sources are columns, destinations are rows.");
    }

    void viewChanged() {
        finishGesture();
        setContentDescription(app.mixerOpen ? (app.mixSends ? "Eight paired node sends and stereo effect returns" : "Eight node mixer and stereo output") : app.relaySurface ? "Fracture Relay: eight playable node traces, node responses, hops and travel time" : app.meterSurface ? (app.meterPage == FizrActivity.LEVEL_METERS ? "Meters: node levels in dBFS" : app.meterPage == FizrActivity.SPECTRUM_METERS ? "Meters: eight node spectra and their peaks" : "Meters: mix sonogram and stereo Mid/Side XY plot and L/R peaks") : app.wires ? "Feedback wires. Drag from source to destination."
                : "Feedback matrix. Sources are columns, destinations are rows.");
        invalidate();
    }

    void updateAnalysis(FizrAudio audio, boolean streaming, long now) {
        analysis.update(audio, app.meterPage, streaming, now);
    }

    void clearAnalysis() { analysis.clear(); }

    void fadeRoute(int route, int oldGain, int oldMod, int newGain) {
        if ((oldGain == 0) != (newGain == 0)) {
            startRouteFade(route, oldGain, oldMod, newGain, SystemClock.uptimeMillis());
        }
    }

    void fadeRoutes(FizrState previous, FizrState next) {
        long now = SystemClock.uptimeMillis();
        for (int route = 0; route < ROUTES; route++) {
            int oldGain = previous.value[route], newGain = next.value[route];
            int oldMod = previous.value[MOTION + route];
            if (oldGain != newGain || (newGain != 0 && oldMod != next.value[MOTION + route])) {
                startRouteFade(route, oldGain, oldMod, newGain, now);
            }
        }
    }

    private void startRouteFade(int route, int oldGain, int oldMod, int newGain, long now) {
        int duration = app.routeFadeMs;
        if (duration == 0) {
            routeFadeStart[route] = 0;
            return;
        }
        routeFadeOpacity[route] = isFading(route, now) ? opacity(route, now) : (oldGain == 0 ? 0 : 1);
        fadingGain[route] = visualRouteValue(route, oldGain, false, now);
        fadingMod[route] = visualRouteValue(route, oldMod, true, now);
        routeFadeStart[route] = now;
        routeFadeDuration[route] = duration;
        fadingOut[route] = newGain == 0;
        fadingValues[route] = oldGain != 0 && newGain != 0;
    }

    private int visualRouteValue(int route, int target, boolean modulation, long now) {
        if (!isFading(route, now)) return target;
        int from = modulation ? fadingMod[route] : fadingGain[route];
        if (fadingOut[route]) return from;
        return fadingValues[route] ? Math.round(from + fadePhase(route, now) * (target - from)) : target;
    }

    private float fadePhase(int route, long time) {
        return (time - routeFadeStart[route]) / (float) routeFadeDuration[route];
    }

    void clearRouteFades() { java.util.Arrays.fill(routeFadeStart, 0); }

    private boolean isFading(int route, long time) {
        return routeFadeStart[route] != 0 && time - routeFadeStart[route] < routeFadeDuration[route];
    }

    private float opacity(int route, long time) {
        float from = routeFadeOpacity[route], to = fadingOut[route] ? 0 : 1;
        return from + fadePhase(route, time) * (to - from);
    }

    private boolean fadingTail(int route) { return fadingOut[route] && isFading(route, drawTime); }

    private float routeOpacity(int route) {
        if (!isFading(route, drawTime)) return 1;
        drawingFade = true;
        return opacity(route, drawTime);
    }

    @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        scale = Math.max(.01f, Math.min(w / WIDTH, h / HEIGHT));
        left = (w - WIDTH * scale) * .5f;
        top = (h - HEIGHT * scale) * .5f;
    }

    @Override protected void onDraw(Canvas canvas) {
        drawTime = SystemClock.uptimeMillis();
        drawingFade = false;
        int save = canvas.save();
        canvas.translate(left, top);
        canvas.scale(scale, scale);
        if (app.mixerOpen || app.meterSurface || app.relaySurface) {
            if (app.mixerOpen) upperMix.mixer(canvas, scale);
            else if (app.relaySurface) relay.draw(canvas);
            else upperMix.meters(canvas, analysis, nodeMeters, scale);
            canvas.restoreToCount(save);
            return;
        }
        line(canvas, 543, 23, 543, 517, LINE, 1);
        if (app.wires) drawWires(canvas);
        else drawGrid(canvas);
        text(canvas, app.editMotion ? "MODULATION" : "GAIN", GRID_X, 531, DIM, 13, true);
        if (app.wires && app.editMotion)
            text(canvas, "BRIGHTNESS = ROUTE STRENGTH", DEST_X, 531, DIM, 12, false, Paint.Align.RIGHT);
        if (app.panVisible()) pan.draw(canvas);
        else drawPad(canvas);
        canvas.restoreToCount(save);
        if (drawingFade) postInvalidateOnAnimation();
    }

    private void drawGrid(Canvas canvas) {
        for (int i = 0; i < NODES; i++) {
            text(canvas, "S" + (i + 1), GRID_X + (i + .5f) * CELL, 28,
                    app.route % NODES == i ? HIT : DIM, 15, true, Paint.Align.CENTER);
            text(canvas, "D" + (i + 1), 29, GRID_Y + (i + .5f) * CELL + 5,
                    app.route / NODES == i ? HIT : DIM, 15, true, Paint.Align.CENTER);
        }
        float right = GRID_X + NODES * CELL, bottom = GRID_Y + NODES * CELL;
        rect(canvas, GRID_X, GRID_Y, right, bottom, PLOT);
        for (int i = 0; i <= NODES; i++) {
            float x = GRID_X + i * CELL, y = GRID_Y + i * CELL;
            line(canvas, x, GRID_Y, x, bottom, 0xff303930, .65f);
            line(canvas, GRID_X, y, right, y, 0xff303930, .65f);
        }
        for (int id = 0; id < ROUTES; id++) {
            float x = GRID_X + (id % NODES) * CELL, y = GRID_Y + (id / NODES) * CELL;
            int value = visualRouteValue(id, app.displayedValue((app.editMotion ? MOTION : 0) + id), app.editMotion, drawTime);
            float opacity = routeOpacity(id);
            int polarity = app.editMotion ? modulationColor(value) : color(value);
            if (id / NODES == id % NODES) rect(canvas, x + 1, y + 1, x + CELL - 1, y + CELL - 1, PANEL);
            if (value != 0) {
                int ink = Math.round((12 + Math.abs(value) * .47f) * opacity);
                rect(canvas, x + 1, y + 1, x + CELL - 1, y + CELL - 1, alpha(polarity, ink));
                text(canvas, value > 0 ? "+" + value : Integer.toString(value), x + CELL * .5f, y + 31,
                        alpha(polarity, Math.round(opacity * 255)), 16, false, Paint.Align.CENTER);
                float actual = app.telemetry[id];
                float length = Math.min(1, Math.abs(actual)) * (CELL - 14);
                if (app.running) rect(canvas, x + 6, y + 43, x + 6 + length, y + 44.5f,
                        alpha(actual < 0 ? NEG : POS, Math.round(opacity * 255)));
            } else {
                line(canvas, x + 26, y + 29, x + 31, y + 29, LINE, 1);
            }
            if (app.route == id) stroke(canvas, x + 1, y + 1, x + CELL - 1, y + CELL - 1, app.matrixFocus ? HIT : DIM, 1.25f);
        }
    }

    private void drawWires(Canvas canvas) {
        text(canvas, "SOURCE", 31, 28, DIM, 13, false);
        text(canvas, "DEST", 521, 28, DIM, 13, false, Paint.Align.RIGHT);
        for (int route = 0; route < ROUTES; route++) {
            if (route != app.route && (app.displayedValue(route) != 0 || fadingTail(route))) drawWire(canvas, route, false);
        }
        if (app.displayedValue(app.route) != 0 || fadingTail(app.route)) drawWire(canvas, app.route, true);
        else {
            makeCable(portY(app.route % NODES), portY(app.route / NODES), DEST_X);
            paint.setStyle(Paint.Style.STROKE);
            paint.setColor(0x60465347);
            paint.setStrokeWidth(.85f);
            canvas.drawPath(cable, paint);
        }
        if (cableSource >= 0 && pointer >= 0 && dragging) {
            makeCable(portY(cableSource), lastY, Math.max(SOURCE_X, lastX));
            paint.setStyle(Paint.Style.STROKE);
            paint.setColor(HIT);
            paint.setStrokeWidth(1.5f);
            canvas.drawPath(cable, paint);
        }
        for (int i = 0; i < NODES; i++) {
            float y = portY(i);
            boolean source = i == app.route % NODES || i == cableSource;
            boolean destination = i == app.route / NODES;
            drawPort(canvas, SOURCE_X, y, source);
            drawPort(canvas, DEST_X, y, destination);
            text(canvas, Integer.toString(i + 1), SOURCE_X - 28, y + 5, source ? HIT : TEXT, 16, true);
            text(canvas, Integer.toString(i + 1), DEST_X + 18, y + 5, destination ? HIT : TEXT, 16, true);
        }
    }

    private void drawPort(Canvas canvas, float x, float y, boolean selected) {
        rect(canvas, x - 6, y - 6, x + 6, y + 6, BACK);
        stroke(canvas, x - 6, y - 6, x + 6, y + 6, selected ? HIT : DIM, selected ? 1.2f : .8f);
        if (selected) rect(canvas, x - 2, y - 2, x + 2, y + 2, HIT);
    }

    private static float portY(int i) { return PORT_Y + PORT_GAP * i; }

    private void makeCable(float y0, float y1, float x1) {
        float bend = CABLE_BEND * (x1 - SOURCE_X);
        cable.rewind();
        cable.moveTo(SOURCE_X, y0);
        cable.cubicTo(SOURCE_X + bend, y0, x1 - bend, y1, x1, y1);
    }

    private void drawWire(Canvas canvas, int route, boolean selected) {
        float from = portY(route % NODES), to = portY(route / NODES);
        float level = app.running && !app.editMotion ? makeScopeCable(route, from, to) : -1;
        boolean hasSignal = level >= 0;
        if (!hasSignal) makeCable(from, to, DEST_X);

        int opacity, polarity;
        float width;
        if (app.editMotion) {
            int amount = visualRouteValue(route, app.displayedValue(MOTION + route), true, drawTime);
            float base = Math.abs(visualRouteValue(route, app.displayedValue(route), false, drawTime)) * .01f;
            float live = app.running ? Math.min(1f, Math.abs(app.telemetry[route])) : base;
            // A quiet connection remains visible when the field closes it.
            float strength = Math.max(.15f * base, live);
            polarity = modulationColor(amount);
            opacity = Math.round((selected ? 46 : 24) + 209 * strength);
            width = (selected ? 1.45f : .85f) + .55f * strength;
        } else if (hasSignal) {
            polarity = app.telemetry[route] < 0 ? NEG : POS;
            opacity = selected ? 255 : 145 + (int) (102 * level);
            width = (selected ? 1.45f : .85f) + .55f * level;
        } else {
            polarity = color(visualRouteValue(route, app.displayedValue(route), false, drawTime));
            opacity = selected ? 245 : 145;
            width = selected ? 1.45f : .85f;
        }
        wirePaint.setColor(alpha(polarity, Math.round(opacity * routeOpacity(route))));
        wirePaint.setStrokeWidth(width);
        canvas.drawPath(cable, wirePaint);
    }

    private float makeScopeCable(int route, float from, float to) {
        int first = route * SCOPE_SAMPLES;
        float peak = 0, sumSquares = 0;
        for (int i = 0; i < SCOPE_SAMPLES; i++) {
            float sample = app.wireSignals[first + i];
            peak = Math.max(peak, Math.abs(sample));
            sumSquares += sample * sample;
        }
        if (peak < .00002f) return -1;
        float db = (float) (10 * Math.log10(sumSquares / SCOPE_SAMPLES));
        float level = Math.max(0, Math.min(1, (db + 74) / 64));
        float width = DEST_X - SOURCE_X, rise = to - from;
        float amplitude = 1.1f + 10.9f * level;
        cable.rewind();
        cable.moveTo(SOURCE_X, from);
        for (int i = 0; i < SCOPE_SAMPLES; i++) {
            float t = (i + 1f) / (SCOPE_SAMPLES + 1), u = 1 - t;
            float x = SOURCE_X + width * cablePosition(t);
            float y = from + rise * (t * t * (3 - 2 * t));
            float dx = 3 * width * (CABLE_BEND * (u * u + t * t) + 2 * u * t * (1 - 2 * CABLE_BEND));
            float dy = 6 * rise * u * t;
            float taper = Math.min(1, Math.min(i + 1, SCOPE_SAMPLES - i) / 6f);
            float offset = amplitude * taper * (app.wireSignals[first + i] / peak)
                    / (float) Math.sqrt(dx * dx + dy * dy);
            cable.lineTo(x - dy * offset, y + dx * offset);
        }
        cable.lineTo(DEST_X, to);
        return level;
    }

    private void drawPad(Canvas canvas) {
        int route = app.route;
        int routeGain = app.displayedValue(route), routeWeight = app.displayedValue(MOTION + route);
        int gain = app.padEditsRoute ? routeGain : app.brushGain;
        int weight = app.padEditsRoute ? routeWeight : app.brushWeight;
        text(canvas, "S" + (route % NODES + 1) + " → D" + (route / NODES + 1),
                DETAIL_X, 45, TEXT, 21, false);
        modeButton(canvas, brushTab, MODE_X, !app.padEditsRoute);
        modeButton(canvas, routeTab, MODE_X + MODE_WIDTH, app.padEditsRoute);
        line(canvas, DETAIL_X, 60, DETAIL_RIGHT, 60, LINE, 1);
        String target = app.padEditsRoute ? "ROUTE" : "BRUSH";
        number(canvas, target + " GAIN", FizrState.signed(gain), DETAIL_X, color(gain));
        number(canvas, target + " MOD", FizrState.signed(weight), DETAIL_X + 127, modulationColor(weight));
        number(canvas, "ROUTE LIVE", app.running ? FizrState.signed(Math.round(app.telemetry[route] * 100)) : "—",
                DETAIL_X + 256, HIT);

        float x = PAD_CENTER_X + PAD_REACH * gain / 100f, y = PAD_CENTER_Y - PAD_REACH * weight / 100f;
        rect(canvas, PAD_X, PAD_Y, PAD_X + PAD_SIZE, PAD_Y + PAD_SIZE, PLOT);
        stroke(canvas, PAD_X, PAD_Y, PAD_X + PAD_SIZE, PAD_Y + PAD_SIZE, editingPad ? HIT : LINE, 1);
        line(canvas, PAD_X, PAD_CENTER_Y, PAD_X + PAD_SIZE, PAD_CENTER_Y, LINE, 1);
        line(canvas, PAD_CENTER_X, PAD_Y, PAD_CENTER_X, PAD_Y + PAD_SIZE, LINE, 1);
        line(canvas, PAD_CENTER_X, y, x, y, color(gain), 1f);
        line(canvas, x, PAD_CENTER_Y, x, y, modulationColor(weight), 1f);
        canvas.drawCircle(x, y, 5, filled(PLOT));
        paint.setStyle(Paint.Style.STROKE);
        paint.setColor(HIT);
        paint.setStrokeWidth(1.3f);
        canvas.drawCircle(x, y, 5, paint);
        text(canvas, "+", PAD_X - 14, PAD_Y + 12, DIM, 14, true, Paint.Align.CENTER);
        text(canvas, "−", PAD_X - 14, PAD_Y + PAD_SIZE, DIM, 14, true, Paint.Align.CENTER);
        text(canvas, "−", PAD_X + 6, PAD_Y + PAD_SIZE + 20, DIM, 14, true, Paint.Align.CENTER);
        text(canvas, "+", PAD_X + PAD_SIZE - 6, PAD_Y + PAD_SIZE + 20, DIM, 14, true, Paint.Align.CENTER);

        int save = canvas.save();
        canvas.rotate(-90, PAD_X - 14, PAD_CENTER_Y);
        text(canvas, "MODULATION", PAD_X - 14, PAD_CENTER_Y + 4, DIM, 12, false, Paint.Align.CENTER);
        canvas.restoreToCount(save);
        text(canvas, "GAIN", PAD_CENTER_X, PAD_Y + PAD_SIZE + 20, DIM, 12, false, Paint.Align.CENTER);

        line(canvas, DETAIL_X, 460, DETAIL_RIGHT, 460, LINE, 1);
        if(app.reactiveReturnVisible()) {
            text(canvas,"REACTIVE PHASE",DETAIL_X,486,DIM,13,true);
            float x0=DETAIL_X+118, x1=DETAIL_RIGHT;
            line(canvas,x0,481,x1,481,LINE,1);
            float rest=x0+(x1-x0)*app.displayedValue(REACTIVE_BUS)*(.0425f/7.f);
            line(canvas,rest,476,rest,486,DIM,1);
            float live=x0+(x1-x0)*app.phaseMarker(REACTIVE_BUS,REACTIVE_METER);
            canvas.drawCircle(live,481,4,filled(HIT));
        } else if (app.helpers) text(canvas, "A  PAINT  B  INVERT  X  ERASE", DETAIL_X, 484, TEXT, 13, true);
        if(!app.reactiveReturnVisible()) text(canvas, "Y  " + (app.editMotion ? "MOD" : "GAIN"), DETAIL_RIGHT, 484, HIT, 14, true, Paint.Align.RIGHT);
        String other = app.padEditsRoute ? "BRUSH" : "ROUTE";
        text(canvas, other + "  " + FizrState.signed(app.padEditsRoute ? app.brushGain : routeGain) + " GAIN   "
                + FizrState.signed(app.padEditsRoute ? app.brushWeight : routeWeight) + " MOD", DETAIL_X, 507, DIM, 12, false);
        text(canvas, app.matrixFocus ? "R2 · MATRIX" : "R2 · PANEL", DETAIL_RIGHT, 507,
                app.matrixFocus ? HIT : DIM, 12, false, Paint.Align.RIGHT);
    }

    private void modeButton(Canvas canvas, FizrCanvasButton tab, float x, boolean selected) {
        tab.selectTab(selected);
        tab.draw(canvas, x, MODE_TOP, x + MODE_WIDTH - MODE_GAP, MODE_BOTTOM, scale, false);
    }

    private void number(Canvas canvas, String label, String value, float x, int color) {
        text(canvas, label, x, 81, DIM, 12, false);
        text(canvas, value, x, 108, color, 20, false);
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

    private static float cablePosition(float t) {
        float u = 1 - t;
        return 3 * u * t * (u * CABLE_BEND + t * (1 - CABLE_BEND)) + t * t * t;
    }

    private int hitWire(float x, float y) {
        if (x <= SOURCE_X || x >= DEST_X) return -1;
        float position = (x - SOURCE_X) / (DEST_X - SOURCE_X);
        // Invert the horizontal component of the cubic so contact follows the actual cable.
        float a = 0, b = 1, t = position;
        for (int i = 0; i < 9; i++) {
            t = (a + b) * .5f;
            if (cablePosition(t) < position) a = t;
            else b = t;
        }
        float blend = t * t * (3 - 2 * t), bestDistance = 12;
        int best = -1;
        for (int id = 0; id < ROUTES; id++) {
            if (app.displayedValue(id) == 0) continue;
            float from = portY(id % NODES), to = portY(id / NODES);
            float distance = Math.abs(y - from - blend * (to - from));
            if (distance < bestDistance) { bestDistance = distance; best = id; }
        }
        return best;
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        if (app.mixerOpen || app.meterSurface) return upperMix.touch(event, left, top, scale);
        if (app.relaySurface) return relay.touch(event, left, top, scale);
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            float x = (event.getX() - left) / scale, y = (event.getY() - top) / scale;
            if (app.panVisible() && x >= DETAIL_X) {
                if (!pan.begin(x, y)) return false;
                app.touchMatrix();
                pointer = event.getPointerId(0);
                editingPan = true;
                getParent().requestDisallowInterceptTouchEvent(true);
                invalidate();
                return true;
            }
            if (x >= MODE_X && x < DETAIL_RIGHT && y >= MODE_TOP && y < MODE_BOTTOM) {
                float buttonLeft = x < MODE_X + MODE_WIDTH ? MODE_X : MODE_X + MODE_WIDTH;
                if (x >= buttonLeft + MODE_WIDTH - MODE_GAP) return false;
                app.touchMatrix();
                app.setPadEditsRoute(x >= MODE_X + MODE_WIDTH);
                performClick();
                return true;
            }
            boolean pad = x >= PAD_X && x <= PAD_X + PAD_SIZE && y >= PAD_Y && y <= PAD_Y + PAD_SIZE;
            editingPad = pad;
            startRoute = editingPad ? app.route : app.wires ? hitWire(x, y) : cell(x, y);
            cableSource = app.wires && !editingPad ? port(x, y, true) : -1;
            if (!editingPad && startRoute < 0 && cableSource < 0) return false;
            app.touchMatrix();
            pointer = event.getPointerId(0);
            downX = lastX = x;
            downY = lastY = y;
            edited = dragging = false;
            java.util.Arrays.fill(visited, false);
            if (editingPad) {
                if (app.padEditsRoute) {
                    startGain = padGain = app.touchValue(startRoute);
                    startWeight = padWeight = app.touchValue(MOTION + startRoute);
                } else setBrushAt(x, y);
            } else if (startRoute >= 0) {
                app.selectRoute(startRoute);
                trimBase = app.touchValue(target(startRoute));
                if (!app.wires && !app.padEditsRoute && paintCell(startRoute)) {
                    edited = true;
                    app.patchChanged(false);
                }
            }
            getParent().requestDisallowInterceptTouchEvent(true);
            invalidate();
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
            if (editingPan) {
                pan.release(x, y);
                finishGesture();
                performClick();
                return true;
            }
            if (!editingPad && app.wires) {
                int dest = port(x, y, false);
                if (cableSource >= 0 && dest >= 0) {
                    int route = route(dest, cableSource);
                    app.selectRoute(route);
                    edited = app.displayedValue(route) == 0
                            ? app.setRouteValues(route, app.brushGain, app.brushWeight) : app.setParameter(route, 0);
                    if (edited) app.patchChanged(false);
                }
            }
            finishGesture();
            performClick();
        }
        return true;
    }

    private int target(int route) { return route + (app.editMotion ? MOTION : 0); }

    private void setBrushAt(float x, float y) {
        int gain = Math.round((x - PAD_CENTER_X) * 100 / PAD_REACH);
        int weight = Math.round((PAD_CENTER_Y - y) * 100 / PAD_REACH);
        edited |= app.setBrush(Math.abs(gain) <= 2 ? 0 : gain, Math.abs(weight) <= 2 ? 0 : weight);
    }

    private boolean paintCell(int hit) {
        if (hit < 0 || visited[hit]) return false;
        visited[hit] = true;
        app.selectRoute(hit);
        return app.setRouteValues(hit, app.brushGain, app.brushWeight);
    }

    private void move(float x, float y) {
        if (editingPan) {
            pan.move(x, y);
            invalidate();
            return;
        }
        if (editingPad && !app.padEditsRoute) {
            setBrushAt(x, y);
            return;
        }
        if (!dragging && Math.hypot(x - downX, y - downY) < 7) return;
        dragging = true;
        if (editingPad) {
            int gain = startGain + Math.round((x - downX) * 100 / PAD_REACH);
            int weight = startWeight + Math.round((downY - y) * 100 / PAD_REACH);
            boolean changed = false;
            if (gain != padGain) changed |= app.setParameter(startRoute, gain);
            if (weight != padWeight) changed |= app.setParameter(MOTION + startRoute, weight);
            padGain = gain;
            padWeight = weight;
            if (changed) {
                edited = true;
                app.patchChanged(false);
            }
            return;
        }
        if (app.wires) {
            lastX = x;
            lastY = y;
            invalidate();
            return;
        }
        boolean changed = false;
        if (app.padEditsRoute) {
            changed = app.setParameter(target(startRoute), trimBase + Math.round((downY - y) * .8f));
        } else {
            int samples = Math.max(1, (int) Math.ceil(Math.hypot(x - lastX, y - lastY) / (CELL * .33f)));
            for (int i = 0; i <= samples; i++) {
                float d = i / (float) samples;
                int hit = cell(lastX + (x - lastX) * d, lastY + (y - lastY) * d);
                changed |= paintCell(hit);
            }
        }
        edited |= changed;
        if (changed) app.patchChanged(false);
        lastX = x;
        lastY = y;
    }

    void finishGesture() {
        relay.finish();
        finishOtherGestures();
    }

    void finishOtherGestures() {
        upperMix.finish();
        if (pointer < 0) return;
        if (editingPan) pan.finish();
        else if (edited) app.savePatch();
        pointer = startRoute = cableSource = -1;
        edited = dragging = editingPad = editingPan = false;
        if (getParent() != null) getParent().requestDisallowInterceptTouchEvent(false);
        invalidate();
    }

    @Override public boolean performClick() { return super.performClick(); }
}
