// fdlibm k_sin.c, k_cos.c, s_sin.c, s_cos.c and the small/medium paths of e_rem_pio2.c.
//
// Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
// Developed at SunSoft, a Sun Microsystems, Inc. business.
// Permission to use, copy, modify, and distribute this software is freely granted, provided
// that this notice is preserved.
//
// Built with -ffp-contract=off (CMakeLists.txt): fdlibm assumes every operation rounds.
#include "vm/fdlibm.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace tapforth::fdlibm {

static int32_t high(double x) {
    uint64_t b;
    std::memcpy(&b, &x, 8);
    return (int32_t) (b >> 32);
}

static double withHigh(int32_t hi) {   // high word hi, low word 0
    uint64_t b = (uint64_t) (uint32_t) hi << 32;
    double x;
    std::memcpy(&x, &b, 8);
    return x;
}

static const double
    half = 5.00000000000000000000e-01,
    S1 = -1.66666666666666324348e-01, S2 = 8.33333333332248946124e-03,
    S3 = -1.98412698298579493134e-04, S4 = 2.75573137070700676789e-06,
    S5 = -2.50507602534068634195e-08, S6 = 1.58969099521155010221e-10,
    C1 = 4.16666666666666019037e-02, C2 = -1.38888888888741095749e-03,
    C3 = 2.48015872894767294178e-05, C4 = -2.75573143513906633035e-07,
    C5 = 2.08757232129817482790e-09, C6 = -1.13596475577881948265e-11;

static double kernelSin(double x, double y, int iy) {
    int32_t ix = high(x) & 0x7fffffff;
    if (ix < 0x3e400000)                 // |x| < 2**-27
        if ((int) x == 0) return x;      // generate inexact
    double z = x * x;
    double v = z * x;
    double r = S2 + z * (S3 + z * (S4 + z * (S5 + z * S6)));
    if (iy == 0) return x + v * (S1 + z * r);
    return x - ((z * (half * y - v * r) - y) - v * S1);
}

static double kernelCos(double x, double y) {
    int32_t ix = high(x) & 0x7fffffff;
    if (ix < 0x3e400000)
        if ((int) x == 0) return 1.0;
    double z = x * x;
    double r = z * (C1 + z * (C2 + z * (C3 + z * (C4 + z * (C5 + z * C6)))));
    if (ix < 0x3FD33333) return 1.0 - (0.5 * z - (z * r - x * y));   // |x| < 0.3
    double qx = ix > 0x3fe90000 ? 0.28125 : withHigh(ix - 0x00200000);
    double hz = 0.5 * z - qx;
    double a = 1.0 - qx;
    return a - (hz - (z * r - x * y));
}

static const double
    invpio2 = 6.36619772367581382433e-01,
    pio2_1 = 1.57079632673412561417e+00, pio2_1t = 6.07710050650619224932e-11,
    pio2_2 = 6.07710050630396597660e-11, pio2_2t = 2.02226624879595063154e-21,
    pio2_3 = 2.02226624871116645580e-21, pio2_3t = 8.47842766036889956997e-32;

static const int32_t npio2_hw[] = {
    0x3FF921FB, 0x400921FB, 0x4012D97C, 0x401921FB, 0x401F6A7A, 0x4022D97C, 0x4025FDBB, 0x402921FB,
    0x402C463A, 0x402F6A7A, 0x4031475C, 0x4032D97C, 0x40346B9C, 0x4035FDBB, 0x40378FDB, 0x403921FB,
    0x403AB41B, 0x403C463A, 0x403DD85A, 0x403F6A7A, 0x40407E4C, 0x4041475C, 0x4042106C, 0x4042D97C,
    0x4043A28C, 0x40446B9C, 0x404534AC, 0x4045FDBB, 0x4046C6CB, 0x40478FDB, 0x404858EB, 0x404921FB};

// x = n·π/2 + y[0] + y[1]; returns n. False when |x| is too large for the medium path.
static bool remPio2(double x, double* y, int& n) {
    int32_t hx = high(x), ix = hx & 0x7fffffff;
    if (ix <= 0x3fe921fb) { y[0] = x; y[1] = 0; n = 0; return true; }   // |x| <= π/4
    if (ix < 0x4002d97c) {                                               // |x| < 3π/4
        double z;
        if (hx > 0) {
            z = x - pio2_1;
            if (ix != 0x3ff921fb) { y[0] = z - pio2_1t; y[1] = (z - y[0]) - pio2_1t; }
            else { z -= pio2_2; y[0] = z - pio2_2t; y[1] = (z - y[0]) - pio2_2t; }
            n = 1;
        } else {
            z = x + pio2_1;
            if (ix != 0x3ff921fb) { y[0] = z + pio2_1t; y[1] = (z - y[0]) + pio2_1t; }
            else { z += pio2_2; y[0] = z + pio2_2t; y[1] = (z - y[0]) + pio2_2t; }
            n = -1;
        }
        return true;
    }
    if (ix <= 0x413921fb) {   // |x| <= 2^19·π/2
        double t = std::fabs(x);
        int32_t k = (int32_t) (t * invpio2 + half);
        double fn = (double) k;
        double r = t - fn * pio2_1;
        double w = fn * pio2_1t;   // first round, good to 85 bits
        if (k < 32 && ix != npio2_hw[k - 1]) {
            y[0] = r - w;
        } else {
            int32_t j = ix >> 20;
            y[0] = r - w;
            int32_t i = j - ((high(y[0]) >> 20) & 0x7ff);
            if (i > 16) {   // second iteration, good to 118 bits
                t = r;
                w = fn * pio2_2;
                r = t - w;
                w = fn * pio2_2t - ((t - r) - w);
                y[0] = r - w;
                i = j - ((high(y[0]) >> 20) & 0x7ff);
                if (i > 49) {   // third iteration, 151 bits
                    t = r;
                    w = fn * pio2_3;
                    r = t - w;
                    w = fn * pio2_3t - ((t - r) - w);
                    y[0] = r - w;
                }
            }
        }
        y[1] = (r - y[0]) - w;
        if (hx < 0) { y[0] = -y[0]; y[1] = -y[1]; n = -k; }
        else n = k;
        return true;
    }
    return false;
}

double sin(double x) {
    int32_t ix = high(x) & 0x7fffffff;
    if (ix <= 0x3fe921fb) return kernelSin(x, 0.0, 0);
    if (ix >= 0x7ff00000) return x - x;   // NaN
    double y[2];
    int n;
    if (!remPio2(x, y, n)) return std::sin(x);
    switch (n & 3) {
        case 0: return kernelSin(y[0], y[1], 1);
        case 1: return kernelCos(y[0], y[1]);
        case 2: return -kernelSin(y[0], y[1], 1);
        default: return -kernelCos(y[0], y[1]);
    }
}

double cos(double x) {
    int32_t ix = high(x) & 0x7fffffff;
    if (ix <= 0x3fe921fb) return kernelCos(x, 0.0);
    if (ix >= 0x7ff00000) return x - x;
    double y[2];
    int n;
    if (!remPio2(x, y, n)) return std::cos(x);
    switch (n & 3) {
        case 0: return kernelCos(y[0], y[1]);
        case 1: return -kernelSin(y[0], y[1], 1);
        case 2: return -kernelCos(y[0], y[1]);
        default: return kernelSin(y[0], y[1], 1);
    }
}

}  // namespace tapforth::fdlibm
