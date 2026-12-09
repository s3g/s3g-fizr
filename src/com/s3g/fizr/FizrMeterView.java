package com.s3g.fizr;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;

import static com.s3g.fizr.FizrState.*;
import static com.s3g.fizr.FizrStyle.*;

final class FizrMeterView extends View {
    private static final int[] MARKS = {-48, -24, -12, 0};
    private final FizrActivity app;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final String[] nodeNames = new String[NODES];

    FizrMeterView(Context context, FizrActivity app) {
        super(context);
        this.app = app;
        setMinimumHeight(dp(context, 184));
        setContentDescription("Peak level meters for eight nodes and the stereo output.");
        for (int i = 0; i < NODES; i++) nodeNames[i] = "N" + (i + 1);
    }

    @Override protected void onDraw(Canvas c) {
        float scale = Math.min(getWidth() / 480f, getHeight() / 184f);
        int save = c.save();
        c.scale(scale, scale);
        float width = getWidth() / scale;
        float spacing = Math.min(43, (getHeight() / scale - 26) / 9);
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
            float level = app.running ? app.telemetry[out ? MASTER : METER + i] : 0;
            int db = level <= .001f ? -60 : Math.round((float) (20 * Math.log10(level)));
            float bar = Math.max(0, Math.min(1, (db + 60) / 60f));
            float half = Math.min(4, spacing * .22f);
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
        paint.setTypeface(mono(getContext(), strong));
        paint.setTextAlign(align);
        paint.setTextSize(12);
        paint.setColor(color);
        c.drawText(value, x, y, paint);
    }
}
