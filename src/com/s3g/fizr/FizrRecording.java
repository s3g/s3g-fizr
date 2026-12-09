package com.s3g.fizr;

import android.graphics.Rect;
import android.os.Handler;
import android.view.View;
import android.view.Window;

import java.io.File;
import java.util.Locale;

final class FizrRecording implements FizrTake.Listener {
    static final int WAV = 0, UPPER = 1, BOTH = 2;
    final FizrCaptureControls.State controls = new FizrCaptureControls.State();
    private final FizrActivity owner;
    private final FizrAudio audio;
    private final FizrFiles files;
    private final Handler ui;
    private final File folder;
    private FizrTake.Session take;
    private int mode, pendingCount;

    FizrRecording(FizrActivity owner, FizrAudio audio, FizrFiles files, Handler ui) {
        this.owner = owner;
        this.audio = audio;
        this.files = files;
        this.ui = ui;
        folder = new File(owner.getFilesDir(), "takes");
        updatePending();
    }

    boolean active() { return take != null; }
    boolean bothScreens() { return take != null && mode == BOTH; }

    String buttonLabel() {
        if (take == null) return "CAPTURE";
        return take.finish != 0 ? "SAVING" : "STOP TAKE";
    }

    String status() {
        if (take == null) return "";
        if (take.finish != 0) return "SAVING TAKE";
        if (take.begin == 0) return "STARTING CAPTURE";
        long elapsed = Math.max(0, FizrTake.timeUs() - take.begin) / 1_000_000;
        String format = mode == WAV ? "WAV" : mode == BOTH ? "BOTH MP4" : "UPPER MP4";
        return String.format(Locale.ROOT, "REC  ·  %s  ·  %02d:%02d", format, elapsed / 60, elapsed % 60);
    }

    void start(int format) {
        if (take != null) return;
        FizrScreenVideo.Source source = null;
        if (format != WAV) {
            View upper = owner.captureUpper();
            View lower = format == BOTH ? owner.captureLower() : null;
            Window lowerWindow = lower == null ? null : owner.captureLowerWindow();
            if (!ready(upper) || (format == BOTH && (!ready(lower) || lowerWindow == null))) {
                owner.fileMessage("The selected display is unavailable.");
                return;
            }
            source = new FizrScreenVideo.Source(owner.getWindow(), bounds(upper),
                    lowerWindow, lower == null ? null : bounds(lower), controls);
        }
        mode = format;
        take = new FizrTake.Session(folder, ui, this, audio, source);
        FizrTake.start(take);
        owner.fileControlsChanged();
    }

    void stop() {
        if (take == null) return;
        take.stop();
        owner.fileControlsChanged();
    }

    int pendingCount() { return pendingCount; }
    void updatePending() { pendingCount = pending().length; }
    void copyPending() { files.copyTakes(pending()); }

    private File[] pending() {
        File[] takes = folder.listFiles(file -> file.isFile() && file.getName().startsWith("FIZR-")
                && (file.getName().endsWith(".wav") || file.getName().endsWith(".mp4")));
        return takes == null ? new File[0] : takes;
    }

    @Override public void started() {
        if (!owner.isDestroyed() && !owner.isFinishing()) owner.fileControlsChanged();
    }

    @Override public void finished(File saved, String error) {
        take = null;
        if (owner.isDestroyed() || owner.isFinishing()) return;
        if (saved == null) owner.fileMessage(error == null ? "The take could not be saved." : error);
        else files.saveTake(saved, error);
        owner.fileControlsChanged();
    }

    private static boolean ready(View view) {
        return view != null && view.isAttachedToWindow() && view.getWidth() > 1 && view.getHeight() > 1;
    }

    private static Rect bounds(View view) {
        int[] position = new int[2];
        view.getLocationInWindow(position);
        return new Rect(position[0], position[1], position[0] + view.getWidth(), position[1] + view.getHeight());
    }
}
