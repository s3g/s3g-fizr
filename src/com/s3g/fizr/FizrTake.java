package com.s3g.fizr;

import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaFormat;
import android.media.MediaMuxer;
import android.os.Handler;
import android.os.SystemClock;
import android.util.Log;
import android.view.Surface;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.locks.LockSupport;

final class FizrTake {
    static final int VIDEO_FPS = 30;
    interface Listener {
        void started();
        void finished(File saved, String error);
    }

    /** A stop request can arrive while the encoder is opening. */
    static final class Session {
        final File folder;
        final Handler ui;
        final Listener listener;
        volatile long finish;
        volatile long begin;
        final FizrAudio audio;
        final FizrScreenVideo.Source screens;

        Session(File folder, Handler ui, Listener listener, FizrAudio audio, FizrScreenVideo.Source screens) {
            this.folder = folder;
            this.ui = ui;
            this.listener = listener;
            this.audio = audio;
            this.screens = screens;
        }

        synchronized void stop() {
            if (finish == 0) finish = timeUs();
        }

    }

    private static final int RATE = 48_000, CHUNK = 1024, QUEUE = 128;
    private static final long WAV_LIMIT = (0xffffffffL - 36) / 4;
    private static final long PCM_LEAD_US = 100_000;
    private static final int TAP_FRAMES = 1024;

    private static final class PcmBlock {
        final short[] samples = new short[TAP_FRAMES * 2];
        long start, end;
        int frames, rate;
    }

    private final Session session;
    private final short[] tap = new short[TAP_FRAMES * 2];
    private final long[] stamp = new long[2];
    private final PcmBlock[] pcm = new PcmBlock[QUEUE];
    private final ByteBuffer audioData = ByteBuffer.allocate(CHUNK * 4).order(ByteOrder.LITTLE_ENDIAN);
    private final short[] captureHistory = new short[FizrCaptureDecimator.HISTORY_SAMPLES];
    private long captureHistoryEnd = -1;
    private long written, read, begin;
    private long lastPcmEnd, audioFrames;
    private int lastRate;
    private long resampleRemainder;
    private boolean announced;

    static void start(Session session) {
        FizrTake take = new FizrTake(session);
        new Thread(take::run, "FIZR recorder").start();
    }

    private FizrTake(Session session) {
        this.session = session;
        for (int i = 0; i < pcm.length; i++) pcm[i] = new PcmBlock();
    }

    static long timeUs() { return System.nanoTime() / 1000; }

    private void collectAudio() {
        while (written - read < QUEUE) {
            int frames = session.audio.readCapture(tap, stamp);
            if (frames == 0) return;
            long at = stamp[0];
            int rate = (int) stamp[1];
            if (at < begin || rate < 8000 || (session.finish != 0 && at >= session.finish)) continue;
            long frame = (at - begin) * RATE / 1_000_000;
            if (lastRate == rate && Math.abs(frame - lastPcmEnd) < RATE / 25) frame = lastPcmEnd;
            else resampleRemainder = 0;
            frame = Math.max(frame, lastPcmEnd);
            long scaled = frames * (long) RATE + resampleRemainder;
            PcmBlock block = pcm[(int) (written & (QUEUE - 1))];
            System.arraycopy(tap, 0, block.samples, 0, frames * 2);
            block.start = frame;
            block.end = frame + scaled / rate;
            block.frames = frames;
            block.rate = rate;
            resampleRemainder = scaled % rate;
            lastRate = rate;
            lastPcmEnd = block.end;
            written++;
        }
    }

    private void run() {
        File partial = null, saved = null;
        String error = null;
        try {
            File folder = session.folder;
            if (session.finish != 0) throw new IOException("Recording stopped before it started.");
            if (!folder.isDirectory() && !folder.mkdirs()) throw new IOException("Recording folder is unavailable.");
            partial = File.createTempFile(".take-", ".part", folder);
            session.audio.captureAudio(true);
            if (session.screens == null) writeWav(partial);
            else writeMp4(partial);
            String stamp = new SimpleDateFormat("yyyyMMdd-HHmmss-SSS", Locale.ROOT).format(new Date());
            File target = new File(folder, "FIZR-" + stamp + (session.screens == null ? ".wav" : ".mp4"));
            if (!partial.renameTo(target)) throw new IOException("Could not finish saving the take.");
            saved = target;
        } catch (IOException | RuntimeException failure) {
            Log.w("FizrTake", "Recording failed", failure);
            error = failure.getMessage() == null ? "Recording failed." : failure.getMessage();
        } finally {
            if (saved != null && session.audio.captureDrops() > 0) error = "Audio dropped during capture";
            session.audio.captureAudio(false);
            if (partial != null && partial.exists() && !partial.delete())
                Log.w("FizrTake", "Could not remove an incomplete take");
        }
        File result = saved;
        String failure = error;
        session.ui.post(() -> session.listener.finished(result, failure));
    }

    private void announce() {
        if (announced) return;
        announced = true;
        session.begin = begin;
        session.ui.post(session.listener::started);
    }

    private int availableFrames() {
        long end = session.finish;
        long time = end == 0 ? timeUs() - PCM_LEAD_US : end;
        long elapsedFrames = (time - begin) * RATE / 1_000_000;
        long available = (session.screens == null ? Math.min(WAV_LIMIT, elapsedFrames) : elapsedFrames) - audioFrames;
        if (available >= CHUNK) return CHUNK;
        return end != 0 ? (int) Math.max(0, available) : 0;
    }

    private void fillPcm(int frames) {
        audioData.clear();
        for (long frame = audioFrames; frame < audioFrames + frames; frame++) {
            PcmBlock block = nextBlock(frame);
            if (block == null || frame < block.start) { audioData.putInt(0); continue; }
            long position = (frame - block.start) * block.rate;
            int count = block.frames;
            int index = Math.min(count - 1, (int) (position / RATE));
            if (block.rate == RATE * 2) {
                short[] history = captureHistoryEnd == block.start ? captureHistory : null;
                audioData.putShort(FizrCaptureDecimator.sample(block.samples, history, index * 2));
                audioData.putShort(FizrCaptureDecimator.sample(block.samples, history, index * 2 + 1));
                continue;
            }
            int next = Math.min(count - 1, index + 1);
            int fraction = (int) (position % RATE);
            for (int channel = 0; channel < 2; channel++) {
                int from = block.samples[2 * index + channel], to = block.samples[2 * next + channel];
                audioData.putShort((short) (from + (to - from) * (long) fraction / RATE));
            }
        }
        audioData.flip();
    }

    private PcmBlock nextBlock(long frame) {
        while (read < written) {
            PcmBlock block = pcm[(int) (read & (QUEUE - 1))];
            if (frame < block.end) return block;
            if (block.rate == RATE * 2) {
                int length = Math.min(captureHistory.length, block.frames * 2);
                System.arraycopy(captureHistory, length, captureHistory, 0, captureHistory.length - length);
                System.arraycopy(block.samples, block.frames * 2 - length, captureHistory,
                        captureHistory.length - length, length);
                captureHistoryEnd = block.end;
            } else {
                captureHistoryEnd = -1;
            }
            read++;
        }
        return null;
    }

    private void writeWav(File file) throws IOException {
        try (RandomAccessFile out = new RandomAccessFile(file, "rw")) {
            out.seek(44);
            begin = timeUs();
            announce();
            while (true) {
                if (audioFrames == WAV_LIMIT) session.stop();
                collectAudio();
                int frames = availableFrames();
                if (frames > 0) {
                    fillPcm(frames);
                    out.write(audioData.array(), 0, frames * 4);
                    audioFrames += frames;
                } else if (session.finish != 0) break;
                else LockSupport.parkNanos(5_000_000);
            }
            if (audioFrames == 0) throw new IOException("The take was too short to save.");
            int bytes = (int) (audioFrames * 4);
            ByteBuffer header = ByteBuffer.allocate(44).order(ByteOrder.LITTLE_ENDIAN);
            header.putInt(0x46464952).putInt(bytes + 36).putInt(0x45564157);
            header.putInt(0x20746d66).putInt(16).putShort((short) 1).putShort((short) 2);
            header.putInt(RATE).putInt(RATE * 4).putShort((short) 4).putShort((short) 16);
            header.putInt(0x61746164).putInt(bytes);
            out.seek(0);
            out.write(header.array());
        }
    }

    private MediaFormat videoFormat() {
        MediaFormat format = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, session.screens.width, session.screens.height);
        format.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
        format.setInteger(MediaFormat.KEY_BIT_RATE, 10_000_000);
        format.setInteger(MediaFormat.KEY_FRAME_RATE, VIDEO_FPS);
        format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1);
        format.setLong(MediaFormat.KEY_REPEAT_PREVIOUS_FRAME_AFTER, 200_000);
        return format;
    }

    private MediaFormat audioFormat() {
        MediaFormat format = MediaFormat.createAudioFormat(MediaFormat.MIMETYPE_AUDIO_AAC, RATE, 2);
        format.setInteger(MediaFormat.KEY_AAC_PROFILE, MediaCodecInfo.CodecProfileLevel.AACObjectLC);
        format.setInteger(MediaFormat.KEY_BIT_RATE, 192_000);
        return format;
    }

    private void writeMp4(File file) throws IOException {
        Surface surface = null;
        try (EncodeTrack video = new EncodeTrack(videoFormat(), true);
             EncodeTrack audio = new EncodeTrack(audioFormat(), false);
             TakeMuxer mux = new TakeMuxer(file)) {
            surface = video.codec.createInputSurface();
            video.codec.start();
            audio.codec.start();
            try (FizrScreenVideo composite = new FizrScreenVideo(session.screens, surface)) {
                begin = timeUs();
                encodeVideo(video, audio, mux, composite);
            }
            if (!mux.started || video.count < 2 || audio.count == 0)
                throw new IOException("The take was too short to save.");
            mux.finish();
        } finally {
            if (surface != null) surface.release();
        }
    }

    private void encodeVideo(EncodeTrack video, EncodeTrack audio, TakeMuxer mux,
                             FizrScreenVideo composite) throws IOException {
        long stopDeadline = 0;
        while (!video.ended || !audio.ended) {
            long now = timeUs();
            if (session.finish == 0) {
                if (composite.screenLost(now)) session.stop();
                else composite.drawIfDue(now);
            }
            if (session.finish != 0 && stopDeadline == 0) {
                video.codec.signalEndOfInputStream();
                stopDeadline = SystemClock.elapsedRealtime() + 5000;
            }
            collectAudio();
            feedAudio(audio);
            mux.drain(video);
            mux.drain(audio);
            if (video.count > 0) announce();
            if (stopDeadline > 0 && SystemClock.elapsedRealtime() > stopDeadline)
                throw new IOException("The recorder did not finish encoding the take.");
            if (!announced && now - begin > 5_000_000)
                throw new IOException("FIZR did not receive screen frames.");
            LockSupport.parkNanos(2_000_000);
        }
    }

    private void feedAudio(EncodeTrack audio) {
        if (audio.inputEnded) return;
        int frames = availableFrames();
        if (frames == 0 && session.finish == 0) return;
        int index = audio.codec.dequeueInputBuffer(0);
        if (index < 0) return;
        long stamp = audioFrames * 1_000_000 / RATE;
        if (frames == 0) {
            audio.codec.queueInputBuffer(index, 0, 0, stamp, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
            audio.inputEnded = true;
        } else {
            fillPcm(frames);
            ByteBuffer target = audio.codec.getInputBuffer(index);
            target.clear();
            target.put(audioData);
            audio.codec.queueInputBuffer(index, 0, frames * 4, stamp, 0);
            audioFrames += frames;
        }
    }

    private static MediaCodec openVideoEncoder(MediaFormat format) throws IOException {
        int width = format.getInteger(MediaFormat.KEY_WIDTH);
        int height = format.getInteger(MediaFormat.KEY_HEIGHT);
        MediaCodecInfo[] encoders = new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos();
        for (MediaCodecInfo encoder : encoders) {
            if (!encoder.isEncoder()) continue;
            MediaCodec codec = null;
            try {
                MediaCodecInfo.CodecCapabilities capabilities = encoder.getCapabilitiesForType(MediaFormat.MIMETYPE_VIDEO_AVC);
                if (!capabilities.getVideoCapabilities().isSizeSupported(width, height)) continue;
                codec = MediaCodec.createByCodecName(encoder.getName());
                codec.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
                return codec;
            } catch (IOException | IllegalArgumentException | IllegalStateException unavailable) {
                if (codec != null) codec.release();
            }
        }
        throw new IOException("No compatible hardware H.264 encoder");
    }

    private static final class EncodeTrack implements AutoCloseable {
        final MediaCodec codec;
        final boolean video;
        final MediaCodec.BufferInfo sample = new MediaCodec.BufferInfo();
        int track = -1, count;
        boolean inputEnded, ended;

        EncodeTrack(MediaFormat format, boolean video) throws IOException {
            this.video = video;
            codec = video ? openVideoEncoder(format) : MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_AUDIO_AAC);
            if (!video) {
                try {
                    codec.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
                } catch (RuntimeException failure) {
                    codec.release();
                    throw failure;
                }
            }
        }

        @Override public void close() { codec.release(); }
    }

    private final class TakeMuxer implements AutoCloseable {
        final MediaMuxer writer;
        final List<EncodedSample> pending = new ArrayList<>();
        int tracks;
        boolean started, stopped;

        TakeMuxer(File file) throws IOException {
            writer = new MediaMuxer(file.getPath(), MediaMuxer.OutputFormat.MUXER_OUTPUT_MPEG_4);
        }

        void drain(EncodeTrack track) throws IOException {
            for (int step = 0; step < 16 && !track.ended; step++) {
                MediaCodec.BufferInfo info = track.sample;
                int index = track.codec.dequeueOutputBuffer(info, 0);
                if (index == MediaCodec.INFO_TRY_AGAIN_LATER) break;
                if (index == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    track.track = writer.addTrack(track.codec.getOutputFormat());
                    if (++tracks == 2) start();
                } else if (index >= 0) {
                    try {
                        track.ended = (info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0;
                        if (info.size == 0 || (info.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0) continue;
                        if (track.track < 0) throw new IOException("The encoder did not provide a track format.");
                        long stamp = track.video ? Math.max(0, info.presentationTimeUs - begin) : info.presentationTimeUs;
                        ByteBuffer data = track.codec.getOutputBuffer(index);
                        info.presentationTimeUs = stamp;
                        info.flags &= ~MediaCodec.BUFFER_FLAG_END_OF_STREAM;
                        if (started) writer.writeSampleData(track.track, data, info);
                        else {
                            if (pending.size() == 120) throw new IOException("The audio and video encoders did not start together.");
                            byte[] bytes = new byte[info.size];
                            data.position(info.offset);
                            data.get(bytes);
                            pending.add(new EncodedSample(track.track, bytes, stamp, info.flags));
                        }
                        track.count++;
                    } finally {
                        track.codec.releaseOutputBuffer(index, false);
                    }
                }
            }
        }

        private void start() {
            writer.start();
            started = true;
            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            for (EncodedSample sample : pending) {
                info.set(0, sample.bytes.length, sample.time, sample.flags);
                writer.writeSampleData(sample.track, ByteBuffer.wrap(sample.bytes), info);
            }
            pending.clear();
        }

        void finish() {
            writer.stop();
            stopped = true;
        }

        @Override public void close() {
            if (started && !stopped) {
                try { writer.stop(); } catch (RuntimeException ignored) { }
            }
            writer.release();
        }
    }

    private static final class EncodedSample {
        final int track, flags;
        final byte[] bytes;
        final long time;

        EncodedSample(int track, byte[] bytes, long time, int flags) {
            this.track = track;
            this.bytes = bytes;
            this.time = time;
            this.flags = flags;
        }
    }
}
