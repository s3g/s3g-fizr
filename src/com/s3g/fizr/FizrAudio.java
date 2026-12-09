package com.s3g.fizr;

final class FizrAudio implements AutoCloseable {
    static { System.loadLibrary("fizr"); }

    private final float[] controls = new float[FizrState.COUNT];
    private long handle = create();

    void patch(FizrState patch) {
        if (handle == 0) return;
        patch.pack(controls);
        patch(handle, controls);
    }

    int start() { return handle == 0 ? -1 : start(handle); }
    void stop() { if (handle != 0) stop(handle); }
    void run(boolean enabled) { if (handle != 0) run(handle, enabled); }
    void strike(int node, boolean fracture) { if (handle != 0) strike(handle, 1 << node, fracture); }
    void clear() { if (handle != 0) clear(handle); }
    void meter(float[] data) { if (handle != 0) meter(handle, data); }
    int rate() { return handle == 0 ? 0 : rate(handle); }
    int xruns() { return handle == 0 ? 0 : xruns(handle); }
    int error() { return handle == 0 ? 0 : error(handle); }

    @Override public void close() {
        if (handle != 0) destroy(handle);
        handle = 0;
    }

    private static native long create();
    private static native void destroy(long handle);
    private static native int start(long handle);
    private static native void stop(long handle);
    private static native void run(long handle, boolean run);
    private static native void patch(long handle, float[] input);
    private static native void strike(long handle, int mask, boolean fracture);
    private static native void clear(long handle);
    private static native void meter(long handle, float[] output);
    private static native int rate(long handle);
    private static native int xruns(long handle);
    private static native int error(long handle);
}
