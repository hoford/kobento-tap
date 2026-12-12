// sin and cos from fdlibm (Sun's freely distributable libm), the algorithm Java's StrictMath
// uses. The C++ runtime calls these instead of the platform libm so that the VM's fsin/fcos and
// the FFT's twiddle factors have the same bits as the Java port: macOS libm and fdlibm differ
// in the last bit of about 9% of FFT twiddles.
//
// Arguments up to 2^19·π/2 (about 823,550) use fdlibm's own reduction. Larger ones fall back to
// the platform libm (fdlibm's multi-precision __kernel_rem_pio2 is not ported), so there the
// two runtimes may differ in the last bit.
#pragma once

namespace tapforth::fdlibm {

double sin(double x);
double cos(double x);

}  // namespace tapforth::fdlibm
