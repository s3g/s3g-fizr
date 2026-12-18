package com.s3g.fizr;

import android.graphics.Canvas;
import android.graphics.Paint;

import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

final class FizrNodeMeters {
    private static final int[] MARKS = {-48, -24, -12, 0};
    private final FizrActivity app;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final String[] nodeNames = new String[NODES];

    FizrNodeMeters(FizrActivity app) {
        this.app = app;
        for (int i = 0; i < NODES; i++) nodeNames[i] = "N" + (i + 1);
    }

    void drawBars(Canvas c, float availableWidth, float availableHeight) {
        float scale = Math.min(availableWidth / 640f, availableHeight / 184f);
        int save = c.save();
        c.scale(scale, scale);
        float width = availableWidth / scale;
        float spacing = Math.min(43, (availableHeight / scale - 26) / 9);
        float from = 110, to = width - 58, extent = to - from;
        paint.setStrokeWidth(1);
        for (int mark : MARKS) {
            float x = to + extent * mark / 60f;
            text(c, Integer.toString(mark), x, 13, DIM, false, Paint.Align.CENTER);
        }
        text(c, "dBFS", width - 2, 13, DIM, false, Paint.Align.RIGHT);
        for (int i = 0; i <= NODES; i++) {
            boolean out = i == NODES;
            boolean selected = out || app.node == i;
            float y = 22 + spacing * (i + .5f) + (out ? 4 : 0);
            if (out) {
                paint.setColor(LINE);
                c.drawLine(0, y - spacing * .5f - 1, width, y - spacing * .5f - 1, paint);
            }
            text(c, out ? "OUT" : nodeNames[i], 2, y + 4, selected ? HIT : TEXT, true, Paint.Align.LEFT);
            text(c, out ? "STEREO" : ENGINES[app.displayedValue(node(i, KIND))], 34, y + 4, DIM, false, Paint.Align.LEFT);
            float level = out ? app.telemetry[MASTER] : app.running ? app.telemetry[METER + i] : 0;
            int db = level <= .001f ? -60 : Math.round((float) (20 * Math.log10(level)));
            float bar = Math.max(0, Math.min(1, (db + 60) / 60f));
            float half = Math.min(2, spacing * .12f);
            paint.setColor(PANEL);
            c.drawRect(from, y - half, to, y + half, paint);
            paint.setColor(selected ? HIT : 0xff7b9b7f);
            c.drawRect(from, y - half, from + extent * bar, y + half, paint);
            paint.setColor(LINE);
            for (int mark : MARKS) {
                float x = to + extent * mark / 60f;
                c.drawLine(x, y - half, x, y + half, paint);
            }
            text(c, db > -60 ? Integer.toString(db) : "−∞", width - 2, y + 4,
                    selected ? HIT : DIM, false, Paint.Align.RIGHT);
        }
        c.restoreToCount(save);
    }

    private void text(Canvas c, String value, float x, float y, int color, boolean strong, Paint.Align align) {
        paint.setTypeface(mono(app, strong));
        paint.setTextAlign(align);
        paint.setTextSize(12);
        paint.setColor(color);
        c.drawText(value, x, y, paint);
    }
}
