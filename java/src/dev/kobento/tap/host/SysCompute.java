package dev.kobento.tap.host;

import dev.kobento.tap.vm.Err;
import dev.kobento.tap.vm.Trap;
import dev.kobento.tap.vm.Vm;

// Compute service syscalls (src/host/sys_compute.cpp). "compute.vec": statistics and bulk
// operations on float arrays in the Tap's own data arena (built in, pure). "compute.fft": FFTs
// through the host's ComputeService (BuiltinCompute unless the host has something faster), up
// to Tap Limits fftMax points.
//
// Arrays are (addr n): n binary32 floats at byte address addr, all inside the arena. Sums are
// kept in double, in index order, and rounded once: the same bits in both ports.
public final class SysCompute {
    private SysCompute() {}

    // Check (addr n) and copy it out of the arena.
    static float[] arrayIn(Vm vm, int addr, int n) {
        if (n < 0 || addr < 0 || (long) addr + 4L * (long) n > vm.mem.length)
            throw new Trap(Err.E_ADDR, "array outside the data arena");
        float[] v = new float[n];
        for (int k = 0; k < n; k++) {
            int a = addr + 4 * k;
            int bits = (vm.mem[a] & 0xFF) | (vm.mem[a + 1] & 0xFF) << 8 | (vm.mem[a + 2] & 0xFF) << 16 | (vm.mem[a + 3] & 0xFF) << 24;
            v[k] = Float.intBitsToFloat(bits);
        }
        return v;
    }

    static void arrayOut(Vm vm, int addr, float[] v) {
        if (addr < 0 || (long) addr + 4L * v.length > vm.mem.length)
            throw new Trap(Err.E_ADDR, "array outside the data arena");
        for (int k = 0; k < v.length; k++) {
            int a = addr + 4 * k, bits = Float.floatToRawIntBits(v[k]);
            vm.mem[a] = (byte) bits; vm.mem[a + 1] = (byte) (bits >> 8); vm.mem[a + 2] = (byte) (bits >> 16); vm.mem[a + 3] = (byte) (bits >> 24);
        }
    }

    // Pops ( addr n ), charges n/4, returns the array.
    static float[] take(Tap t, Vm vm) {
        int n = vm.pop(), addr = vm.pop();
        float[] v = arrayIn(vm, addr, n);
        t.charge((long) n / 4);
        return v;
    }

    static boolean pow2(int n) { return n >= 2 && (n & (n - 1)) == 0; }

    static long fftCost(int n) { long lg = 0; while ((1L << lg) < n) lg++; return (long) n * lg / 2; }

    private static void complexFft(Tap t, Vm vm, boolean inverse) {
        int n = vm.pop(), im = vm.pop(), re = vm.pop();
        if (!pow2(n) || n > t.limits.fftMax) { vm.push(Err.E_RANGE); return; }
        float[] vr = arrayIn(vm, re, n), vi = arrayIn(vm, im, n);
        t.charge(fftCost(n));
        t.host.services().compute.fft(vr, vi, inverse);
        arrayOut(vm, re, vr);
        arrayOut(vm, im, vi);
        vm.push(0);
    }

    public static void registerCompute(Registry r) {
        // ── compute.vec ──
        r.add("vsum", "compute.vec", "( addr n -- ) F: ( -- sum )", (t, vm) -> {
            double s = 0;
            for (float x : take(t, vm)) s += (double) x;
            vm.fpush((float) s);
        });
        r.add("vmean", "compute.vec", "( addr n -- ) F: ( -- mean ) 0 for n = 0", (t, vm) -> {
            float[] v = take(t, vm);
            double s = 0;
            for (float x : v) s += (double) x;
            vm.fpush(v.length == 0 ? 0.0f : (float) (s / (double) v.length));
        });
        r.add("vmin", "compute.vec", "( addr n -- ) F: ( -- min ) 0 for n = 0", (t, vm) -> {
            float[] v = take(t, vm);
            float m = v.length == 0 ? 0.0f : v[0];
            for (float x : v) if (x < m) m = x;
            vm.fpush(m);
        });
        r.add("vmax", "compute.vec", "( addr n -- ) F: ( -- max ) 0 for n = 0", (t, vm) -> {
            float[] v = take(t, vm);
            float m = v.length == 0 ? 0.0f : v[0];
            for (float x : v) if (x > m) m = x;
            vm.fpush(m);
        });
        r.add("vrms", "compute.vec", "( addr n -- ) F: ( -- rms ) 0 for n = 0", (t, vm) -> {
            float[] v = take(t, vm);
            double s = 0;
            for (float x : v) s += (double) x * (double) x;
            vm.fpush(v.length == 0 ? 0.0f : (float) StrictMath.sqrt(s / (double) v.length));
        });
        r.add("vstd", "compute.vec", "( addr n -- ) F: ( -- sd ) population standard deviation", (t, vm) -> {
            float[] v = take(t, vm);
            if (v.length == 0) { vm.fpush(0.0f); return; }
            double mean = 0;
            for (float x : v) mean += (double) x;
            mean /= (double) v.length;
            double s = 0;
            for (float x : v) s += ((double) x - mean) * ((double) x - mean);
            vm.fpush((float) StrictMath.sqrt(s / (double) v.length));
        });
        r.add("vscale", "compute.vec", "( addr n -- ) F: ( k -- ) each x := x * k", (t, vm) -> {
            float k = vm.fpop();
            int n = vm.pop(), addr = vm.pop();
            float[] v = arrayIn(vm, addr, n);
            t.charge((long) n / 4);
            for (int i = 0; i < v.length; i++) v[i] = v[i] * k;
            arrayOut(vm, addr, v);
        });
        r.add("vfill", "compute.vec", "( addr n -- ) F: ( x -- )", (t, vm) -> {
            float x = vm.fpop();
            int n = vm.pop(), addr = vm.pop();
            float[] v = arrayIn(vm, addr, n);
            t.charge((long) n / 4);
            for (int i = 0; i < v.length; i++) v[i] = x;
            arrayOut(vm, addr, v);
        });
        r.add("vcopy", "compute.vec", "( src dst n -- ) overlapping ranges are fine", (t, vm) -> {
            int n = vm.pop(), dst = vm.pop(), src = vm.pop();
            float[] v = arrayIn(vm, src, n);
            arrayIn(vm, dst, n);
            t.charge((long) n / 4);
            arrayOut(vm, dst, v);
        });

        // ── compute.fft ──
        // ior: E_RANGE unless n is a power of two, 2 <= n <= fftMax.
        r.add("fft", "compute.fft", "( re im n -- ior ) in place", (t, vm) -> complexFft(t, vm, false));
        r.add("ifft", "compute.fft", "( re im n -- ior ) in place, scaled by 1/n", (t, vm) -> complexFft(t, vm, true));
        r.add("fft-mag", "compute.fft", "( src dst n -- ior ) n real samples → n/2 magnitudes".replace("→", dev.kobento.tap.Bytes.utf8("→")), (t, vm) -> {
            int n = vm.pop(), dst = vm.pop(), src = vm.pop();
            if (!pow2(n) || n > t.limits.fftMax) { vm.push(Err.E_RANGE); return; }
            float[] vr = arrayIn(vm, src, n);
            arrayIn(vm, dst, n / 2);
            float[] vi = new float[n];
            t.charge(fftCost(n));
            t.host.services().compute.fft(vr, vi, false);
            float[] mag = new float[n / 2];
            for (int k = 0; k < mag.length; k++)
                mag[k] = (float) StrictMath.sqrt((double) vr[k] * (double) vr[k] + (double) vi[k] * (double) vi[k]);
            arrayOut(vm, dst, mag);
            vm.push(0);
        });
    }
}
