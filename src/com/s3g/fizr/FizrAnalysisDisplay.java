package com.s3g.fizr;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;

import static com.s3g.fizr.FizrStyle.*;

final class FizrAnalysisDisplay {
    private static final int ROWS = 180;
    private static final float LEFT = 68, RIGHT = 752, TOP = 99, BOTTOM = 468, WIDTH = 928;
    private static final float METER_X = 808, METER_STRIDE = 52, METER_WIDTH = 18;
    private static final int[] FREQUENCIES = {50, 200, 1000, 5000, 15000};
    private static final String[] FREQUENCY_LABELS = {"50", "200", "1k", "5k", "15k"};
    private static final int[] METER_MARKS = {0, -12, -24, -48};
    private static final int[] METER_TOPS = {-12, -3, 0};
    private static final int[] METER_COLORS = {0xff50c65e, 0xffedce55, 0xffed625d};
    private static final int[] WATERFALL_COLORS = {PLOT, 0xff21274b, 0xff3959af, 0xff429977, 0xffd0c65e, 0xffffedcf};

    private final Context context;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint pixels = new Paint(Paint.FILTER_BITMAP_FLAG);
    private final Rect source = new Rect();
    private final RectF destination = new RectF();
    private final Bitmap waterfall = Bitmap.createBitmap(FizrSpectrum.BANDS, ROWS, Bitmap.Config.ARGB_8888);
    private final FizrSpectrum spectrum = new FizrSpectrum();
    private final float[] stereo = new float[FizrSpectrum.MAX_FRAMES * 2];
    private final int[] row = new int[FizrSpectrum.BANDS], palette = new int[256];
    private int head, rate, frames;
    private float leftDb = -60, rightDb = -60;
    private long previousUpdate;

    FizrAnalysisDisplay(Context context) {
        this.context = context;
        for (int i = 0; i < palette.length; i++) {
            float step = (WATERFALL_COLORS.length - 1) * i / (float) (palette.length - 1);
            int stop = Math.min((int) step, WATERFALL_COLORS.length - 2);
            palette[i] = blend(WATERFALL_COLORS[stop], WATERFALL_COLORS[stop + 1], step - stop);
        }
        clear();
    }

    void clear() {
        head = 0;
        frames = rate = 0;
        leftDb = rightDb = -60;
        previousUpdate = 0;
        waterfall.eraseColor(PLOT);
    }

    void update(FizrAudio audio, boolean streaming, long now) {
        advanceMeters(now);
        if (!streaming) return;
        int rate = audio.rate();
        for (int i = 0; i < 4 && rate > 0; i++) {
            int frames = audio.readAnalysis(stereo);
            if (frames == 0) break;
            add(stereo, frames, rate);
        }
    }

    private void advanceMeters(long now) {
        float release = previousUpdate == 0 ? 0 : Math.min(60, (now - previousUpdate) * .036f);
        leftDb = Math.max(-60, leftDb - release);
        rightDb = Math.max(-60, rightDb - release);
        previousUpdate = now;
    }

    private void add(float[] stereo, int frames, int rate) {
        if (this.rate != rate || this.frames != frames) {
            clear();
            this.rate = rate;
            this.frames = frames;
        }
        spectrum.analyze(stereo, frames, rate);
        leftDb = Math.max(leftDb, decibels(spectrum.leftPeak));
        rightDb = Math.max(rightDb, decibels(spectrum.rightPeak));
        head = (head + ROWS - 1) % ROWS;
        for (int i = 0; i < row.length; i++) row[i] = palette[spectrum.levels[i]];
        waterfall.setPixels(row, 0, row.length, 0, head, row.length, 1);
    }

    void draw(Canvas c, boolean running, float x) {
        int saved = c.save();
        c.translate(x, 0);
        drawWaterfall(c);
        drawMeters(c, running);
        c.restoreToCount(saved);
    }

    private void drawWaterfall(Canvas c) {
        drawRows(c, head, ROWS - head, TOP);
        drawRows(c, 0, head, TOP + (ROWS - head) * rowHeight());
        int sampleRate = rate > 0 ? rate : 48000;
        int count = frames > 0 ? frames : 2048;
        float extent = (float) Math.log(FizrSpectrum.highHz(sampleRate) / FizrSpectrum.LOW_HZ);
        for (int i = 0; i < FREQUENCIES.length; i++) {
            float hz = FREQUENCIES[i];
            if (hz > FizrSpectrum.highHz(sampleRate)) continue;
            float where = LEFT + (RIGHT - LEFT) * (float) Math.log(hz / FizrSpectrum.LOW_HZ) / extent;
            line(c, where, TOP, where, BOTTOM, 0x3d7c9286);
            text(c, FREQUENCY_LABELS[i], where, BOTTOM + 20, 11, DIM, Paint.Align.CENTER);
        }
        for (int seconds = 0; ; seconds += 2) {
            float where = TOP + rowHeight() * seconds * sampleRate / count;
            if (where > BOTTOM) break;
            if (seconds != 0) line(c, LEFT, where, RIGHT, where, 0x3d7c9286);
            text(c, seconds == 0 ? "NOW" : seconds + "s", LEFT - 6, where + 4, 10, DIM, Paint.Align.RIGHT);
        }
        line(c, LEFT, TOP, RIGHT, TOP, LINE);
        line(c, LEFT, BOTTOM, RIGHT, BOTTOM, LINE);
    }

    private void drawRows(Canvas c, int first, int length, float y) {
        if (length <= 0) return;
        source.set(0, first, FizrSpectrum.BANDS, first + length);
        destination.set(LEFT, y, RIGHT, y + length * rowHeight());
        c.drawBitmap(waterfall, source, destination, pixels);
    }

    private void drawMeters(Canvas c, boolean running) {
        drawMeter(c, METER_X, "L", running ? leftDb : -60);
        drawMeter(c, METER_X + METER_STRIDE, "R", running ? rightDb : -60);
        for (int db : METER_MARKS) {
            float y = meterY(db);
            text(c, Integer.toString(db), METER_X - 6, y + 4, 10, DIM, Paint.Align.RIGHT);
        }
        text(c, "dBFS", WIDTH, BOTTOM + 20, 11, DIM, Paint.Align.RIGHT);
    }

    private void drawMeter(Canvas c, float left, String label, float db) {
        left += (METER_STRIDE - METER_WIDTH) * .5f;
        float right = left + METER_WIDTH;
        rect(c, left, TOP, right, BOTTOM, PANEL);
        int floor = -60;
        for (int i = 0; i < METER_TOPS.length && db > floor; i++) {
            int top = METER_TOPS[i];
            rect(c, left + 2, meterY(Math.min(db, top)), right - 2, meterY(floor), METER_COLORS[i]);
            floor = top;
        }
        for (int mark : METER_MARKS) line(c, left, meterY(mark), right, meterY(mark), LINE);
        text(c, label, (left + right) / 2, TOP - 9, 12, TEXT, Paint.Align.CENTER);
    }

    private static float rowHeight() { return (BOTTOM - TOP) / ROWS; }
    private static float meterY(float db) { return TOP + (BOTTOM - TOP) * -Math.max(-60, Math.min(0, db)) / 60; }
    private static float decibels(float peak) { return 20 * (float) Math.log10(Math.max(.001f, peak)); }

    private static int blend(int a, int b, float t) {
        int red = component(a >> 16, b >> 16, t);
        int green = component(a >> 8, b >> 8, t);
        int blue = component(a, b, t);
        return 0xff000000 | (red << 16) | (green << 8) | blue;
    }

    private static int component(int a, int b, float t) {
        return Math.round((a & 255) * (1 - t) + (b & 255) * t);
    }

    private void rect(Canvas c, float x, float y, float right, float bottom, int ink) {
        paint.setColor(ink);
        c.drawRect(x, y, right, bottom, paint);
    }

    private void line(Canvas c, float x, float y, float right, float bottom, int ink) {
        paint.setColor(ink);
        paint.setStrokeWidth(1);
        c.drawLine(x, y, right, bottom, paint);
    }

    private void text(Canvas c, String text, float x, float y, int size, int ink, Paint.Align align) {
        paint.setTypeface(mono(context, false));
        paint.setColor(ink);
        paint.setTextSize(size);
        paint.setTextAlign(align);
        c.drawText(text, x, y, paint);
    }
}
