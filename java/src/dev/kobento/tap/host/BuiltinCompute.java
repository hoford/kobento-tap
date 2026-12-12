package dev.kobento.tap.host;

// Radix-2, computed in double and rounded to float: the same bits as the C++ BuiltinCompute.
public final class BuiltinCompute implements ComputeService {
    @Override
    public void fft(float[] re, float[] im, boolean inverse) {
        int n = re.length;
        double[] r = new double[n], i = new double[n];
        for (int k = 0; k < n; k++) { r[k] = re[k]; i[k] = im[k]; }
        for (int a = 1, j = 0; a < n; a++) {   // bit-reversal permutation
            int bit = n >> 1;
            for (; (j & bit) != 0; bit >>= 1) j ^= bit;
            j ^= bit;
            if (a < j) {
                double t = r[a]; r[a] = r[j]; r[j] = t;
                t = i[a]; i[a] = i[j]; i[j] = t;
            }
        }
        final double pi = 3.14159265358979323846;
        for (int len = 2; len <= n; len <<= 1) {
            double ang = 2.0 * pi / (double) len * (inverse ? 1.0 : -1.0);
            for (int s = 0; s < n; s += len) {
                for (int k = 0; k < len / 2; k++) {
                    double wr = StrictMath.cos(ang * (double) k), wi = StrictMath.sin(ang * (double) k);
                    int a = s + k, b = s + k + len / 2;
                    double xr = r[b] * wr - i[b] * wi, xi = r[b] * wi + i[b] * wr;
                    r[b] = r[a] - xr; i[b] = i[a] - xi;
                    r[a] = r[a] + xr; i[a] = i[a] + xi;
                }
            }
        }
        for (int k = 0; k < n; k++) {
            re[k] = (float) (inverse ? r[k] / (double) n : r[k]);
            im[k] = (float) (inverse ? i[k] / (double) n : i[k]);
        }
    }
}
