package com.s3g.fizr;

final class FizrSpectrum {
    static final int MAX_FRAMES = 4096, BANDS = 144;
    static final float LOW_HZ = 32;
    final int[] levels = new int[BANDS];
    static final int PEAKS = 8;
    static final float FLOOR = -84f;
    float leftPeak, rightPeak;
    final float[][] nodeBands = new float[FizrState.NODES][BANDS];
    final float[][] peakHz = new float[FizrState.NODES][PEAKS], peakDb = new float[FizrState.NODES][PEAKS];
    final int[] peakCount = new int[FizrState.NODES];
    final float[] nodePeak = new float[FizrState.NODES];

    private final float[] real = new float[MAX_FRAMES], imaginary = new float[MAX_FRAMES];
    private final float[] window = new float[MAX_FRAMES], cosine = new float[MAX_FRAMES / 2], sine = new float[MAX_FRAMES / 2];
    private final float[] power = new float[MAX_FRAMES / 2 + 1];
    private final int[] reverse = new int[MAX_FRAMES];
    private final float[] bins = new float[BANDS + 1];
    private int frames, rate;
    private float normalization;

    static float highHz(int sampleRate) { return Math.min(16000f, sampleRate * .5f); }

    private void configure(int count, int sampleRate) {
        frames = count;
        rate = sampleRate;
        int shift = 32 - Integer.numberOfTrailingZeros(count);
        float total = 0;
        for (int i = 0; i < count; i++) {
            reverse[i] = Integer.reverse(i) >>> shift;
            window[i] = .5f - .5f * (float) Math.cos(2 * Math.PI * i / (count - 1));
            total += window[i];
        }
        for (int i = 0; i < count / 2; i++) {
            double angle = -2 * Math.PI * i / count;
            cosine[i] = (float) Math.cos(angle);
            sine[i] = (float) Math.sin(angle);
        }
        normalization = 1 / (total * total);
        float ratio = highHz(sampleRate) / LOW_HZ;
        for (int i = 0; i <= BANDS; i++) bins[i] = (float) (LOW_HZ * Math.pow(ratio, i / (float) BANDS) * count / sampleRate);
    }

    void analyze(float[] stereo, int count, int sampleRate) {
        if (frames != count || rate != sampleRate) configure(count, sampleRate);
        leftPeak = rightPeak = 0;
        for (int i = 0; i < count; i++) {
            float left = stereo[i * 2], right = stereo[i * 2 + 1];
            leftPeak = Math.max(leftPeak, Math.abs(left));
            rightPeak = Math.max(rightPeak, Math.abs(right));
            int index = reverse[i];
            real[index] = left * window[i];
            imaginary[index] = right * window[i];
        }

        transform(count);
        // Mean channel power retains opposite-polarity material in the sonogram.
        for (int i = 0; i <= count / 2; i++) {
            int mirror = (count - i) % count;
            float scale = i == 0 || i == count/2 ? .25f : 1f;
            power[i] = (squaredMagnitude(i) + squaredMagnitude(mirror)) * normalization * scale;
        }
        for (int band = 0; band < BANDS; band++) {
            float db = bandDb(band);
            levels[band] = Math.max(0, Math.min(255, Math.round((db - FLOOR) * (255f / -FLOOR))));
        }
    }

    // Resolve two real node signals from each complex FFT. All scratch is reused.
    void analyzeNodes(float[] samples, int count, int sampleRate) {
        if (frames != count || rate != sampleRate) configure(count, sampleRate);
        for (int node = 0; node < FizrState.NODES; node += 2) {
            for (int i = 0; i < count; i++) {
                int src = i * FizrState.NODES + node, dst = reverse[i];
                real[dst] = samples[src] * window[i];
                imaginary[dst] = samples[src + 1] * window[i];
            }
            transform(count);
            for (int channel = 0; channel < 2; channel++) {
                for (int k = 0; k <= count / 2; k++) {
                    int mirror = (count - k) % count;
                    float x = channel == 0 ? real[k] + real[mirror] : imaginary[k] + imaginary[mirror];
                    float y = channel == 0 ? imaginary[k] - imaginary[mirror] : real[mirror] - real[k];
                    float scale = k == 0 || k == count/2 ? .25f : 1f;
                    power[k] = (x*x + y*y) * normalization * scale;
                }
                for (int b = 0; b < BANDS; b++) nodeBands[node+channel][b] = bandDb(b);
                findPeaks(node+channel);
            }
        }
    }

    void measureNodes(float[] samples, int count) {
        for (int i = 0; i < count; i++) {
            for (int n = 0; n < nodePeak.length; n++)
                nodePeak[n] = Math.max(nodePeak[n], Math.abs(samples[i * nodePeak.length + n]));
        }
    }

    private float bandDb(int band) {
        float lo = bins[band], hi = bins[band + 1], center = (lo + hi) * .5f;
        int lower = Math.min((int)center, frames / 2 - 1);
        float mix = center - lower;
        float highest = power[lower] * (1 - mix) + power[lower + 1] * mix;
        for (int k = (int)Math.ceil(lo); k <= Math.min((int)hi, frames / 2); k++)
            highest = Math.max(highest, power[k]);
        return (float)(10 * Math.log10(Math.max(1e-12f, highest)));
    }

    private void findPeaks(int node) {
        int used = 0;
        for (int k = Math.max(1, (int)bins[0]); k < frames/2 && k <= Math.ceil(bins[BANDS]); k++) {
            float p = power[k];
            if (p < 4e-9f || p <= power[k-1] || p < power[k+1]) continue;
            double a = Math.log(Math.max(1e-20f, power[k-1])), b = Math.log(p), c = Math.log(Math.max(1e-20f, power[k+1]));
            double offset = .5 * (a-c)/(a-2*b+c);
            float hz = (float)((k+offset)*rate/frames);
            if (hz < LOW_HZ || hz > highHz(rate)) continue;
            float db = (float)((10./Math.log(10))*(b-.25*(a-c)*offset));
            if (db < FLOOR) continue;
            int at = 0;
            while (at < used && peakDb[node][at] >= db) at++;
            if (at == PEAKS) continue;
            used = Math.min(used+1, PEAKS);
            for (int i = used-1; i > at; i--) {
                peakDb[node][i] = peakDb[node][i-1]; peakHz[node][i] = peakHz[node][i-1];
            }
            peakDb[node][at] = db; peakHz[node][at] = hz;
        }
        peakCount[node] = used;
    }

    private void transform(int count) {
        for (int step = 2; step <= count; step *= 2) {
            int half = step / 2, stride = count / step;
            for (int start = 0; start < count; start += step) {
                for (int i = start, k = 0; i < start + half; i++, k += stride) {
                    int other = i + half;
                    float x = real[other] * cosine[k] - imaginary[other] * sine[k];
                    float y = real[other] * sine[k] + imaginary[other] * cosine[k];
                    real[other] = real[i] - x;
                    imaginary[other] = imaginary[i] - y;
                    real[i] += x;
                    imaginary[i] += y;
                }
            }
        }

    }

    private float squaredMagnitude(int index) {
        return real[index] * real[index] + imaginary[index] * imaginary[index];
    }
}
