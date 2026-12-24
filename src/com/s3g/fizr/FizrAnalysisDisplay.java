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
    private static final float LEFT = 68, RIGHT = 610, TOP = 99, BOTTOM = 468;
    private static final float STEREO_COLUMN_OFFSET_Y = 22;
    private static final float SCOPE_X = 785, SCOPE_Y = 237, RADIUS = 132;
    private static final float BAR_LEFT = 672, BAR_RIGHT = 870;
    private static final int[] FREQUENCIES = {50, 200, 1000, 5000, 15000};
    private static final String[] FREQUENCY_LABELS = {"50", "200", "1k", "5k", "15k"};
    private static final int[] METER_MARKS = {-60, -36, -12, 0};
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
    private final FizrStereoScope scope = new FizrStereoScope();
    private final Bitmap scopeImage = Bitmap.createBitmap(FizrStereoScope.SIZE, FizrStereoScope.SIZE, Bitmap.Config.ARGB_8888);
    private final float[] stereo = new float[FizrSpectrum.MAX_FRAMES * 2];
    private final int[] row = new int[FizrSpectrum.BANDS], palette = new int[256];
    private final float[] nodes = new float[FizrState.NODES * FizrSpectrum.MAX_FRAMES];
    private final float[] nodeDb = new float[FizrState.NODES];
    private final android.graphics.Path trace = new android.graphics.Path();
    private static final String[] NODE_LABELS = {"N1","N2","N3","N4","N5","N6","N7","N8"};
    private static final String[] DB_LABELS = new String[1001];
    static {
        for (int i = 0; i < DB_LABELS.length; i++)
            DB_LABELS[i] = String.format(java.util.Locale.US, "%.1f", (i - 900) * .1);
    }
    static String dbLabel(float db) {
        if (db <= -90) return "−∞";
        return DB_LABELS[Math.min(DB_LABELS.length - 1, Math.max(0, Math.round(db*10) + 900))];
    }
    float levelDb(int strip) { return strip == FizrState.NODES ? outputDb : nodeDb[strip]; }
    private int head, rate, frames;
    private float leftDb, rightDb, outputDb;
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
        leftDb = rightDb = outputDb = -90;
        scope.clear();
        java.util.Arrays.fill(nodeDb, -90);
        java.util.Arrays.fill(spectrum.peakCount, 0);
        for (float[] bands : spectrum.nodeBands) java.util.Arrays.fill(bands, FizrSpectrum.FLOOR);
        previousUpdate = 0;
        waterfall.eraseColor(PLOT);
    }

    void update(FizrAudio audio, int page, boolean streaming, long now) {
        advanceMeters(now);
        if (!streaming) {
            scope.clear();
            return;
        }
        int rate = audio.rate();
        if (rate <= 0) return;
        if (page != FizrActivity.MIX_METERS) {
            int latest = 0;
            java.util.Arrays.fill(spectrum.nodePeak, 0);
            for (int i = 0; i < 4; i++) {
                int count = audio.readAnalysis(FizrState.NODES, nodes);
                if (count == 0) break;
                latest = count;
                spectrum.measureNodes(nodes, count);
            }
            if (latest > 0) {
                this.rate = rate;
                for (int n = 0; n < nodeDb.length; n++)
                    nodeDb[n] = Math.max(nodeDb[n], decibels(spectrum.nodePeak[n]));
                if (page == FizrActivity.SPECTRUM_METERS) spectrum.analyzeNodes(nodes, latest, rate);
            }
            if (page == FizrActivity.LEVEL_METERS) {
                for (int i = 0; i < 4; i++) {
                    int count = audio.readAnalysis(2, stereo);
                    if (count == 0) break;
                    float outputPeak = 0;
                    for (int s = 0; s < count * 2; s++) outputPeak = Math.max(outputPeak, Math.abs(stereo[s]));
                    outputDb = Math.max(outputDb, decibels(outputPeak));
                }
            }
            return;
        }
        for (int i = 0; i < 4; i++) {
            int frames = audio.readAnalysis(2, stereo);
            if (frames == 0) break;
            add(stereo, frames, rate, now);
        }
    }

    private void advanceMeters(long now) {
        float release = previousUpdate == 0 ? 0 : Math.min(60, (now - previousUpdate) * .036f);
        outputDb = Math.max(-90, outputDb - release);
        leftDb = Math.max(-90, leftDb - release);
        rightDb = Math.max(-90, rightDb - release);
        for (int n = 0; n < nodeDb.length; n++) nodeDb[n] = Math.max(-90, nodeDb[n] - release);
        previousUpdate = now;
    }

    private void add(float[] stereo, int frames, int rate, long now) {
        if (this.rate != rate || this.frames != frames) {
            clear();
            this.rate = rate;
            this.frames = frames;
        }
        spectrum.analyze(stereo, frames, rate);
        leftDb = Math.max(leftDb, decibels(spectrum.leftPeak));
        rightDb = Math.max(rightDb, decibels(spectrum.rightPeak));
        scope.add(stereo, frames, rate, now);
        head = (head + ROWS - 1) % ROWS;
        for (int i = 0; i < row.length; i++) row[i] = palette[spectrum.levels[i]];
        waterfall.setPixels(row, 0, row.length, 0, head, row.length, 1);
    }

    void draw(Canvas c, boolean running, float x) {
        int saved = c.save();
        c.translate(x, 0);
        drawWaterfall(c);
        c.translate(0, STEREO_COLUMN_OFFSET_Y);
        drawScope(c, running);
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
        float keyX = RIGHT-158, keyY = BOTTOM+35;
        for (int i=0; i<128; i++) rect(c,keyX+i,keyY,keyX+i+1,keyY+5,palette[i*2]);
        text(c,"−84",keyX-5,keyY+7,10,DIM,Paint.Align.RIGHT);
        text(c,"0 dBFS",keyX+132,keyY+7,10,DIM,Paint.Align.LEFT);
        line(c, LEFT, TOP, RIGHT, TOP, LINE);
        line(c, LEFT, BOTTOM, RIGHT, BOTTOM, LINE);
    }

    private void drawRows(Canvas c, int first, int length, float y) {
        if (length <= 0) return;
        source.set(0, first, FizrSpectrum.BANDS, first + length);
        destination.set(LEFT, y, RIGHT, y + length * rowHeight());
        c.drawBitmap(waterfall, source, destination, pixels);
    }

    private void drawScope(Canvas c, boolean running) {
        float x = SCOPE_X, y = SCOPE_Y, r = RADIUS;
        text(c, "MID / SIDE", x, TOP - 9, 12, TEXT, Paint.Align.CENTER);
        rect(c, x-r, y-r, x+r, y+r, PLOT);
        line(c, x, y-r, x-r, y, LINE);
        line(c, x-r, y, x, y+r, LINE);
        line(c, x, y+r, x+r, y, LINE);
        line(c, x+r, y, x, y-r, LINE);
        line(c, x-r, y, x+r, y, 0xff53675a);
        line(c, x, y-r, x, y+r, 0xff53675a);
        float half = r * .5f;
        line(c, x-half, y-half, x+half, y+half, LINE);
        line(c, x+half, y-half, x-half, y+half, LINE);
        if (scope.updatePixels(android.os.SystemClock.uptimeMillis())) {
            scopeImage.setPixels(scope.pixels, 0, FizrStereoScope.SIZE, 0, 0, FizrStereoScope.SIZE, FizrStereoScope.SIZE);
        }
        if (running) {
            destination.set(x-r, y-r, x+r, y+r);
            c.drawBitmap(scopeImage, null, destination, pixels);
        }
        text(c, "L", x-half-6, y-half-4, 11, DIM, Paint.Align.RIGHT);
        text(c, "R", x+half+6, y-half-4, 11, DIM, Paint.Align.LEFT);
    }

    private void drawMeters(Canvas c, boolean running) {
        text(c, "PEAK dBFS", BAR_LEFT, 408, 11, DIM, Paint.Align.LEFT);
        drawMeter(c, 430, "L", running ? leftDb : -90);
        drawMeter(c, 454, "R", running ? rightDb : -90);
        for (int db : METER_MARKS)
            text(c, Integer.toString(db), meterX(db), 480, 10, DIM, Paint.Align.CENTER);
    }

    private void drawMeter(Canvas c, float y, String label, float db) {
        rect(c, BAR_LEFT, y-5, BAR_RIGHT, y+5, PANEL);
        int floor = -60;
        for (int i = 0; i < METER_TOPS.length && db > floor; i++) {
            int top = METER_TOPS[i];
            rect(c, meterX(floor), y-4, meterX(Math.min(db, top)), y+4, METER_COLORS[i]);
            floor = top;
        }
        for (int mark : METER_MARKS) line(c, meterX(mark), y-5, meterX(mark), y+5, LINE);
        text(c, label, BAR_LEFT-10, y+4, 12, TEXT, Paint.Align.RIGHT);
        text(c, dbLabel(db), 924, y+4, 12, TEXT, Paint.Align.RIGHT);
    }

    void drawNodes(Canvas c, boolean live, int selected) {
        final float left=68, right=753, top=115, lane=47;
        float logSpan=(float)Math.log(FizrSpectrum.highHz(rate>0?rate:48000)/FizrSpectrum.LOW_HZ);
        for (int i=0; i<FREQUENCIES.length; i++) {
            float x=left+(right-left)*(float)Math.log(FREQUENCIES[i]/FizrSpectrum.LOW_HZ)/logSpan;
            if (x>right) continue;
            line(c,x,top,x,top+8*lane,LINE);
            text(c,FREQUENCY_LABELS[i],x,top-9,11,DIM,Paint.Align.CENTER);
        }
        text(c,"STRONGEST",842,top-9,11,DIM,Paint.Align.RIGHT);
        text(c,"dBFS",928,top-9,11,DIM,Paint.Align.RIGHT);
        for (int n=0; n<FizrState.NODES; n++) {
            float y=top+n*lane, bottom=y+lane-3;
            int color=n==selected?HIT:TEXT;
            text(c,NODE_LABELS[n],30,y+27,15,color,Paint.Align.LEFT);
            line(c,left,bottom,right,bottom,LINE);
            trace.rewind();
            if (live) {
                for (int b=0; b<FizrSpectrum.BANDS; b++) {
                    float x=left+(right-left)*(b+.5f)/FizrSpectrum.BANDS;
                    float h=Math.max(0,Math.min(1,(spectrum.nodeBands[n][b]-FizrSpectrum.FLOOR)/-FizrSpectrum.FLOOR));
                    if (b==0) trace.moveTo(x,bottom-h*38); else trace.lineTo(x,bottom-h*38);
                }
                paint.setColor(0xff819889); paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(1.1f);
                c.drawPath(trace,paint); paint.setStyle(Paint.Style.FILL);
            }
            int peaks=live?spectrum.peakCount[n]:0;
            for (int i=peaks-1; i>=0; i--) {
                float x=left+(right-left)*(float)Math.log(spectrum.peakHz[n][i]/FizrSpectrum.LOW_HZ)/logSpan;
                float h=Math.max(0,Math.min(1,(spectrum.peakDb[n][i]-FizrSpectrum.FLOOR)/-FizrSpectrum.FLOOR));
                float py=bottom-38*h;
                paint.setColor(i==0?HIT:color);c.drawCircle(x,py,i==0?2.7f:1.6f,paint);
            }
            text(c,peaks==0?"—":Math.round(spectrum.peakHz[n][0])+" Hz",842,y+27,12,color,Paint.Align.RIGHT);
            text(c,peaks==0?"—":dbLabel(spectrum.peakDb[n][0]),928,y+27,12,color,Paint.Align.RIGHT);
        }
        text(c,"32 Hz – "+Math.round(FizrSpectrum.highHz(rate>0?rate:48000)/1000)+" kHz    /    Up to 8 peaks per node    /    −84 to 0 dBFS",left,520,12,DIM,Paint.Align.LEFT);
    }

    private static float rowHeight() { return (BOTTOM - TOP) / ROWS; }
    private static float meterX(float db) { return BAR_LEFT + (BAR_RIGHT - BAR_LEFT) * (1 + Math.max(-60, Math.min(0, db)) / 60); }
    private static float decibels(float peak) { return 20 * (float) Math.log10(Math.max(.00003162f, peak)); }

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
