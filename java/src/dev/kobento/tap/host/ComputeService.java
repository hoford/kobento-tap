package dev.kobento.tap.host;

// ── Compute ──
public interface ComputeService {
    // In-place complex FFT, n = re.length = im.length, a power of two. Inverse scales by 1/n.
    void fft(float[] re, float[] im, boolean inverse);
}
