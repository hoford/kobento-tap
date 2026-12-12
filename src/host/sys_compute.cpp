// Compute service syscalls. "compute.vec": statistics and bulk operations on float arrays in
// the Tap's own data arena (built in, pure). "compute.fft": FFTs through the host's
// ComputeService (BuiltinCompute unless the host has something faster), up to Tap Limits
// fftMax points.
//
// Arrays are (addr n): n binary32 floats at byte address addr, all inside the arena. Sums are
// kept in double, in index order, and rounded once: the same bits in the Java port.
#include "tap_host.h"

#include <cmath>
#include <cstring>

using tapforth::Cell;
using tapforth::Trap;
using tapforth::Vm;

namespace taphost {

// Check (addr n) and copy it out of the arena.
static std::vector<float> arrayIn(Vm& vm, Cell addr, Cell n) {
    if (n < 0 || addr < 0 || (uint64_t) addr + 4ull * (uint64_t) n > vm.mem.size())
        throw Trap(tapforth::E_ADDR, "array outside the data arena");
    std::vector<float> v((size_t) n);
    if (n) std::memcpy(v.data(), &vm.mem[(size_t) addr], 4 * (size_t) n);
    return v;
}

static void arrayOut(Vm& vm, Cell addr, const std::vector<float>& v) {
    if (addr < 0 || (uint64_t) addr + 4ull * v.size() > vm.mem.size())
        throw Trap(tapforth::E_ADDR, "array outside the data arena");
    if (!v.empty()) std::memcpy(&vm.mem[(size_t) addr], v.data(), 4 * v.size());
}

// Pops ( addr n ), charges n/4, returns the array.
static std::vector<float> take(Tap& t, Vm& vm) {
    Cell n = vm.pop(), addr = vm.pop();
    std::vector<float> v = arrayIn(vm, addr, n);
    t.charge((int64_t) n / 4);
    return v;
}

static bool pow2(Cell n) { return n >= 2 && (n & (n - 1)) == 0; }

void registerCompute(Registry& r) {
    // ── compute.vec ───────────────────────────────────────────────────
    r.add("vsum", "compute.vec", "( addr n -- ) F: ( -- sum )", [](Tap& t, Vm& vm) {
        double s = 0;
        for (float x : take(t, vm)) s += (double) x;
        vm.fpush((float) s);
    });
    r.add("vmean", "compute.vec", "( addr n -- ) F: ( -- mean ) 0 for n = 0", [](Tap& t, Vm& vm) {
        auto v = take(t, vm);
        double s = 0;
        for (float x : v) s += (double) x;
        vm.fpush(v.empty() ? 0.0f : (float) (s / (double) v.size()));
    });
    r.add("vmin", "compute.vec", "( addr n -- ) F: ( -- min ) 0 for n = 0", [](Tap& t, Vm& vm) {
        auto v = take(t, vm);
        float m = v.empty() ? 0.0f : v[0];
        for (float x : v) if (x < m) m = x;
        vm.fpush(m);
    });
    r.add("vmax", "compute.vec", "( addr n -- ) F: ( -- max ) 0 for n = 0", [](Tap& t, Vm& vm) {
        auto v = take(t, vm);
        float m = v.empty() ? 0.0f : v[0];
        for (float x : v) if (x > m) m = x;
        vm.fpush(m);
    });
    r.add("vrms", "compute.vec", "( addr n -- ) F: ( -- rms ) 0 for n = 0", [](Tap& t, Vm& vm) {
        auto v = take(t, vm);
        double s = 0;
        for (float x : v) s += (double) x * (double) x;
        vm.fpush(v.empty() ? 0.0f : (float) std::sqrt(s / (double) v.size()));
    });
    r.add("vstd", "compute.vec", "( addr n -- ) F: ( -- sd ) population standard deviation", [](Tap& t, Vm& vm) {
        auto v = take(t, vm);
        if (v.empty()) { vm.fpush(0.0f); return; }
        double mean = 0;
        for (float x : v) mean += (double) x;
        mean /= (double) v.size();
        double s = 0;
        for (float x : v) s += ((double) x - mean) * ((double) x - mean);
        vm.fpush((float) std::sqrt(s / (double) v.size()));
    });
    r.add("vscale", "compute.vec", "( addr n -- ) F: ( k -- ) each x := x * k", [](Tap& t, Vm& vm) {
        float k = vm.fpop();
        Cell n = vm.pop(), addr = vm.pop();
        auto v = arrayIn(vm, addr, n);
        t.charge((int64_t) n / 4);
        for (float& x : v) x = x * k;
        arrayOut(vm, addr, v);
    });
    r.add("vfill", "compute.vec", "( addr n -- ) F: ( x -- )", [](Tap& t, Vm& vm) {
        float x = vm.fpop();
        Cell n = vm.pop(), addr = vm.pop();
        auto v = arrayIn(vm, addr, n);
        t.charge((int64_t) n / 4);
        for (float& y : v) y = x;
        arrayOut(vm, addr, v);
    });
    r.add("vcopy", "compute.vec", "( src dst n -- ) overlapping ranges are fine", [](Tap& t, Vm& vm) {
        Cell n = vm.pop(), dst = vm.pop(), src = vm.pop();
        auto v = arrayIn(vm, src, n);
        arrayIn(vm, dst, n);
        t.charge((int64_t) n / 4);
        arrayOut(vm, dst, v);
    });

    // ── compute.fft ───────────────────────────────────────────────────
    // ior: E_RANGE unless n is a power of two, 2 <= n <= fftMax.
    auto fftCost = [](Cell n) { int64_t lg = 0; while ((1ll << lg) < n) lg++; return (int64_t) n * lg / 2; };
    auto complexFft = [fftCost](Tap& t, Vm& vm, bool inverse) {
        Cell n = vm.pop(), im = vm.pop(), re = vm.pop();
        if (!pow2(n) || n > t.limits.fftMax) { vm.push(tapforth::E_RANGE); return; }
        auto vr = arrayIn(vm, re, n), vi = arrayIn(vm, im, n);
        t.charge(fftCost(n));
        t.host->services().compute->fft(vr, vi, inverse);
        arrayOut(vm, re, vr);
        arrayOut(vm, im, vi);
        vm.push(0);
    };
    r.add("fft", "compute.fft", "( re im n -- ior ) in place", [complexFft](Tap& t, Vm& vm) { complexFft(t, vm, false); });
    r.add("ifft", "compute.fft", "( re im n -- ior ) in place, scaled by 1/n", [complexFft](Tap& t, Vm& vm) { complexFft(t, vm, true); });
    r.add("fft-mag", "compute.fft", "( src dst n -- ior ) n real samples → n/2 magnitudes", [fftCost](Tap& t, Vm& vm) {
        Cell n = vm.pop(), dst = vm.pop(), src = vm.pop();
        if (!pow2(n) || n > t.limits.fftMax) { vm.push(tapforth::E_RANGE); return; }
        auto vr = arrayIn(vm, src, n);
        arrayIn(vm, dst, n / 2);
        std::vector<float> vi((size_t) n, 0.0f);
        t.charge(fftCost(n));
        t.host->services().compute->fft(vr, vi, false);
        std::vector<float> mag((size_t) n / 2);
        for (size_t k = 0; k < mag.size(); k++)
            mag[k] = (float) std::sqrt((double) vr[k] * (double) vr[k] + (double) vi[k] * (double) vi[k]);
        arrayOut(vm, dst, mag);
        vm.push(0);
    });
}

}  // namespace taphost
