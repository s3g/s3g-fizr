package com.s3g.fizr;

final class FizrSpectrum {
    static final int MAX_FRAMES = 4096, BANDS = 144;
    static final float LOW_HZ = 32;
    final int[] levels = new int[BANDS];
    float leftPeak, rightPeak;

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

        // Pack L and R into one FFT. A bin and its mirror give the two
        // channels' combined power, even for opposite-polarity audio.
        for (int i = 0; i <= count / 2; i++) {
            int mirror = (count - i) % count;
            power[i] = (squaredMagnitude(i) + squaredMagnitude(mirror)) * normalization;
        }
        for (int band = 0; band < BANDS; band++) {
            float lo = bins[band], hi = bins[band + 1], center = (lo + hi) * .5f;
            int lower = (int) center;
            float mix = center - lower;
            float highest = power[lower] * (1 - mix) + power[lower + 1] * mix;
            for (int bin = (int) Math.ceil(lo); bin <= Math.min((int) hi, count / 2); bin++) {
                highest = Math.max(highest, power[bin]);
            }
            float db = 10 * (float) Math.log10(Math.max(1e-12f, highest));
            levels[band] = Math.max(0, Math.min(255, Math.round((db + 84) * 255 / 68)));
        }
    }

    private float squaredMagnitude(int index) {
        return real[index] * real[index] + imaginary[index] * imaginary[index];
    }
}
