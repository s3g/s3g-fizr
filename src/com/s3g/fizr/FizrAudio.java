package com.s3g.fizr;

final class FizrAudio implements AutoCloseable {
    static final int LIVE_CLIP = -2;
    static { System.loadLibrary("fizr"); }

    private final float[] controls = new float[FizrState.COUNT];
    private final float[] sequenceData = new float[FizrScore.PACKED_SIZE];
    private final float[] clipData = new float[FizrClip.PACKED_SIZE];
    private long handle = create();

    void patch(FizrState patch) { patch(patch, -1); }
    void patch(FizrState patch, int slot) { recall(patch, -1, slot); }

    void editPatch(FizrState patch, int slot, int routeFadeMs, boolean fadeChangedRoutes) {
        applyPatch(patch, -1, slot, routeFadeMs, fadeChangedRoutes);
    }

    void recall(FizrState patch, int milliseconds, int slot) { applyPatch(patch, milliseconds, slot, -1, false); }

    private void applyPatch(FizrState patch, int milliseconds, int slot, int routeFadeMs, boolean fadeChangedRoutes) {
        if (handle == 0) return;
        patch.pack(controls);
        patch(handle, controls, milliseconds, slot, routeFadeMs, fadeChangedRoutes);
    }

    void clip(int slot, FizrScore score) {
        if (handle == 0) return;
        score.selectedClip(slot).pack(clipData);
        clip(handle, slot, score.selectedClipIndex[slot], clipData, true);
    }

    void replaceClips(FizrScore score) {
        if (handle == 0) return;
        beginClips(handle);
        for (int i = 0; i < score.clips.length; i++) {
            FizrClip clip = score.selectedClip(i);
            if (score.selectedClipIndex[i] != 0 || clip.length != FizrClip.DEFAULT_LENGTH || (clip.enabled && !clip.lanes.isEmpty())) {
                clip.pack(clipData);
                clip(handle, i, score.selectedClipIndex[i], clipData, false);
            }
        }
        publishClips(handle);
    }

    void restartClip() { if (handle != 0) restartClip(handle); }
    int clipTick() { return handle == 0 ? 0 : clipTick(handle); }

    void program(FizrScore score) {
        if (handle == 0) return;
        score.pack(sequenceData);
        program(handle, sequenceData);
    }

    void holdSequence(boolean paused) { if (handle != 0) holdSequence(handle, paused); }
    void sequence(boolean enabled) { if (handle != 0) sequence(handle, enabled); }
    int readScene(float[] data) { return readScene(data, -1, -1); }
    int readScene(float[] data, int slot, int variant) { return handle == 0 ? -1 : readScene(handle, data, slot, variant); }

    int start() { return handle == 0 ? -1 : start(handle); }
    void stop() { if (handle != 0) stop(handle); }
    boolean pauseComplete() { return handle == 0 || pauseComplete(handle); }
    void run(boolean enabled) { if (handle != 0) run(handle, enabled); }
    void playGesture(int event, int mask) { if (handle != 0) gesture(handle, event, mask); }
    void reseed() { playGesture(FizrClip.STRIKE_EVENT, (1 << FizrState.NODES) - 1); }
    void clear() { if (handle != 0) clear(handle); }
    void meter(float[] data) { if (handle != 0) meter(handle, data); }
    void captureWires(boolean enabled) { if (handle != 0) captureWires(handle, enabled); }
    void captureAnalysis(int channels) { if (handle != 0) captureAnalysis(handle, channels); }
    int readAnalysis(int channels, float[] data) { return handle == 0 ? 0 : readAnalysis(handle, channels, data); }
    void readWires(float[] data) { if (handle != 0) readWires(handle, data); }
    int rate() { return handle == 0 ? 0 : rate(handle); }
    int xruns() { return handle == 0 ? 0 : xruns(handle); }
    int error() { return handle == 0 ? 0 : error(handle); }

    synchronized void captureAudio(boolean enabled) { if (handle != 0) captureAudio(handle, enabled); }
    synchronized int captureDrops() { return handle == 0 ? 0 : captureDrops(handle); }
    synchronized int readCapture(short[] samples, long[] info) { return handle == 0 ? 0 : readCapture(handle, samples, info); }

    @Override public synchronized void close() {
        if (handle != 0) destroy(handle);
        handle = 0;
    }

    private static native long create();
    private static native void destroy(long handle);
    private static native int start(long handle);
    private static native void stop(long handle);
    private static native boolean pauseComplete(long handle);
    private static native void run(long handle, boolean run);
    private static native void patch(long handle, float[] input, int milliseconds, int slot, int routeFadeMs, boolean fadeChangedRoutes);
    private static native void clip(long handle, int slot, int variant, float[] input, boolean publish);
    private static native void beginClips(long handle);
    private static native void publishClips(long handle);
    private static native void restartClip(long handle);
    private static native int clipTick(long handle);
    private static native void program(long handle, float[] input);
    private static native void holdSequence(long handle, boolean paused);
    private static native void sequence(long handle, boolean enabled);
    private static native int readScene(long handle, float[] output, int slot, int variant);
    private static native void gesture(long handle, int event, int mask);
    private static native void clear(long handle);
    private static native void meter(long handle, float[] output);
    private static native void captureWires(long handle, boolean enabled);
    private static native void readWires(long handle, float[] output);
    private static native void captureAnalysis(long handle, int channels);
    private static native int readAnalysis(long handle, int channels, float[] output);
    private static native void captureAudio(long handle, boolean enabled);
    private static native int captureDrops(long handle);
    private static native int readCapture(long handle, short[] samples, long[] info);
    private static native int rate(long handle);
    private static native int xruns(long handle);
    private static native int error(long handle);
}
