package com.s3g.fizr;

import android.graphics.Canvas;
import android.graphics.Paint;

import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

final class FizrPanRing {
    private static final float CX = 747, CY = 258, RADIUS = 121;
    private static final float LEFT = 608, RIGHT = 886, SPEAKERS = 455;
    private final FizrActivity app;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private int armed = -1, nodeDown = -1;
    private float downX, downY;
    private double lastAngle, rotation;
    private boolean changed, dragged;

    FizrPanRing(FizrActivity app) { this.app = app; }

    void draw(Canvas canvas) {
        boolean ring = app.displayedValue(PAN_MODE) != 0;
        text(canvas, "ROTATION  " + app.displayedValue(PAN_ROTATION) + "°", CX, 46, ring ? HIT : DIM, 16);
        line(canvas, CX - RADIUS, CY, CX + RADIUS, CY, LINE, 1);
        line(canvas, CX, CY - RADIUS, CX, CY + RADIUS, LINE, 1);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.3f);
        paint.setColor(LINE);
        canvas.drawCircle(CX, CY, RADIUS, paint);
        int selected = armed >= 0 ? armed : app.node;
        double a = angle(selected);
        float x = CX + RADIUS * (float) Math.sin(a), y = CY - RADIUS * (float) Math.cos(a);
        float right = rightFraction(app, selected);
        line(canvas, x, y, LEFT, SPEAKERS, rayColor(1f - right), 1.4f);
        line(canvas, x, y, RIGHT, SPEAKERS, rayColor(right), 1.4f);
        speaker(canvas, LEFT, "L");
        speaker(canvas, RIGHT, "R");
        for (int i = 0; i < NODES; i++) {
            double position = angle(i);
            float nodeX = CX + RADIUS * (float) Math.sin(position);
            float nodeY = CY - RADIUS * (float) Math.cos(position);
            circle(canvas, nodeX, nodeY, selected == i, i == armed, i);
        }
        if (app.helpers) text(canvas, "DRAG RING TO ROTATE  ·  DRAG NODE TO SWAP", CX, 511, DIM, 13);
    }

    private void circle(Canvas canvas, float x, float y, boolean selected, boolean source, int node) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(source ? HIT : PANEL);
        canvas.drawCircle(x, y, 19, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setColor(selected ? HIT : DIM);
        paint.setStrokeWidth(selected ? 1.8f : 1);
        canvas.drawCircle(x, y, 19, paint);
        text(canvas, Integer.toString(node + 1), x, y + 6, source ? BACK : selected ? HIT : TEXT, 16);
    }

    private void speaker(Canvas canvas, float x, String name) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(PANEL);
        canvas.drawRect(x - 16, SPEAKERS - 15, x + 16, SPEAKERS + 15, paint);
        text(canvas, name, x, SPEAKERS + 5, TEXT, 15);
    }

    private void line(Canvas c, float x, float y, float x2, float y2, int color, float width) {
        paint.setStyle(Paint.Style.STROKE);
        paint.setColor(color);
        paint.setStrokeWidth(width);
        c.drawLine(x, y, x2, y2, paint);
    }

    private void text(Canvas c, String text, float x, float y, int color, int size) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(color);
        paint.setTypeface(mono(app, true));
        paint.setTextSize(size);
        paint.setTextAlign(Paint.Align.CENTER);
        c.drawText(text, x, y, paint);
    }

    private static int rayColor(float level) {
        return ((36 + Math.round(level * 155)) << 24) | (HIT & 0xffffff);
    }

    static float rightFraction(FizrActivity app, int node) {
        if (app.displayedValue(PAN_MODE) == 0) return .22f + .56f * node / (NODES - 1);
        return .5f + .5f * (float) Math.sin(angle(app, node));
    }

    private double angle(int node) { return angle(app, node); }

    private static double angle(FizrActivity app, int node) {
        return Math.toRadians(app.displayedValue(PAN_ROTATION) + app.displayedValue(PAN_SLOT + node) * (360.0 / NODES));
    }

    private int hit(float x, float y) {
        for (int i = 0; i < NODES; i++) {
            double a = angle(i);
            double dx = x - CX - RADIUS * Math.sin(a), dy = y - CY + RADIUS * Math.cos(a);
            if (dx * dx + dy * dy < 26 * 26) return i;
        }
        return -1;
    }

    boolean begin(float x, float y) {
        if (Math.abs(Math.hypot(x - CX, y - CY) - RADIUS) > 37) return false;
        nodeDown = hit(x, y);
        downX = x;
        downY = y;
        lastAngle = Math.atan2(x - CX, CY - y);
        rotation = app.displayedValue(PAN_ROTATION);
        changed = dragged = false;
        return true;
    }

    void move(float x, float y) {
        if (!dragged && Math.hypot(x - downX, y - downY) < 6) return;
        dragged = true;
        if (nodeDown >= 0 || Math.hypot(x - CX, y - CY) < 30) return;
        double angle = Math.atan2(x - CX, CY - y);
        rotation += Math.toDegrees(Math.IEEEremainder(angle - lastAngle, Math.PI * 2));
        lastAngle = angle;
        app.rotatePan((int) Math.round(rotation));
        changed = true;
    }

    void release(float x, float y) {
        int nodeUp = hit(x, y);
        if (nodeDown < 0) {
            armed = -1;
        } else if (nodeUp >= 0 && nodeUp != nodeDown) {
            app.swapPan(nodeDown, nodeUp);
            app.selectNode(nodeDown);
            armed = -1;
        } else if (!dragged) {
            if (armed >= 0 && armed != nodeDown) {
                app.swapPan(armed, nodeDown);
                app.selectNode(armed);
                armed = -1;
            } else {
                armed = armed == nodeDown ? -1 : nodeDown;
                app.selectNode(nodeDown);
            }
        }
    }

    void finish() {
        if (changed) app.savePatch();
        changed = false;
    }
}
