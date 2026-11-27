// Syscall groups "core" (emit, commit, time, timers, handlers, log) and "str" (strings and
// host-side formatting). Every Tap gets both.
#include "tap_host.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <random>

using tapforth::Cell;
using tapforth::Trap;
using tapforth::Vm;

namespace taphost {

static uint32_t xtArg(Vm& vm) {
    Cell xt = vm.pop();
    if (xt < 0 || (size_t) xt >= vm.code.size() || !vm.isEntry[(size_t) xt])
        throw Trap(tapforth::E_XT, "not an execution token");
    return (uint32_t) xt;
}

// ── fmt ──────────────────────────────────────────────────────────────────

static std::string fixed(double v, int prec) {
    char b[64];
    snprintf(b, sizeof b, "%.*f", prec, v);
    return b;
}

static std::string fmtBytes(double v, bool perSec) {
    const char* u[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    int k = 0;
    while (std::fabs(v) >= 1000.0 && k < 5) { v /= 1000.0; k++; }   // SI, as Finder shows sizes
    int prec = std::fabs(v) >= 100 || k == 0 ? 0 : std::fabs(v) >= 10 ? 1 : 2;
    return fixed(v, prec) + " " + u[k] + (perSec ? "/s" : "");
}

std::string fmtDuration(int64_t s) {
    if (s < 0) return "--";
    int64_t d = s / 86400, h = (s % 86400) / 3600, m = (s % 3600) / 60;
    char b[64];
    if (d > 0) snprintf(b, sizeof b, "%lldd %lldh", (long long) d, (long long) h);
    else if (h > 0) snprintf(b, sizeof b, "%lldh %02lldm", (long long) h, (long long) m);
    else snprintf(b, sizeof b, "%lldm %02llds", (long long) m, (long long) (s % 60));
    return b;
}

// Format a number in a unit, honouring the user's preference (imperial). Units are the u:*
// constants: 0 none, 1 pct, 2 bytes, 3 Bps, 4 degC, 5 s, 6 kmh, 7 mm, 8 hPa, 9 mins.
static std::string fmtUnit(const TapHost& host, double v, int unit, int style) {
    bool valueOnly = style == 2, lng = style == 1;
    switch (unit) {
        case 1: return fixed(v, std::fabs(v) < 10 ? 1 : 0) + (valueOnly ? "" : "%");
        case 2: return fmtBytes(v, false);
        case 3: return fmtBytes(v, true);
        case 4: {
            bool f = host.options().imperial;
            double x = f ? v * 9.0 / 5.0 + 32.0 : v;
            std::string n = fixed(x, 0);
            if (n == "-0") n = "0";
            return valueOnly ? n : n + (lng ? (f ? " °F" : " °C") : "°");
        }
        case 5: return fmtDuration((int64_t) v);
        case 6: {
            bool f = host.options().imperial;
            return fixed(f ? v * 0.621371 : v, 0) + (valueOnly ? "" : f ? " mph" : " km/h");
        }
        case 7: return fixed(v, 1) + (valueOnly ? "" : " mm");
        case 8: return fixed(v, 0) + (valueOnly ? "" : " hPa");
        case 9: {
            if (v < 0) return "--";
            int64_t m = (int64_t) v;
            return std::to_string(m / 60) + ":" + (m % 60 < 10 ? "0" : "") + std::to_string(m % 60);
        }
        default: return fixed(v, std::fabs(v) < 10 ? 2 : 0);
    }
}

static std::string fmtTime(int64_t epoch, int style) {
    time_t t = (time_t) epoch;
    struct tm lt;
    localtime_r(&t, &lt);
    char b[64];
    switch (style) {
        case 0: strftime(b, sizeof b, "%H:%M", &lt); break;
        case 1: strftime(b, sizeof b, "%H:%M:%S", &lt); break;
        case 2: strftime(b, sizeof b, "%a %e %b", &lt); break;
        case 3: strftime(b, sizeof b, "%a", &lt); break;
        case 4: {
            int64_t d = epoch - (int64_t) std::time(nullptr);
            std::string s = fmtDuration(d < 0 ? -d : d);
            return d < 0 ? s + " ago" : "in " + s;
        }
        default: strftime(b, sizeof b, "%Y-%m-%d %H:%M", &lt);
    }
    return b;
}

void registerCore(Registry& r) {
    // ── core: emitting fields ─────────────────────────────────────────
    r.add("f>field", "core", "( fid -- ) F: ( r -- )", [](Tap& t, Vm& vm) {
        int fid = vm.pop(); t.emit(fid, -1, Value::F(vm.fpop()));
    });
    r.add("n>field", "core", "( n fid -- )", [](Tap& t, Vm& vm) {
        int fid = vm.pop(); t.emit(fid, -1, Value::I(vm.pop()));
    });
    r.add("s>field", "core", "( s fid -- )", [](Tap& t, Vm& vm) {
        int fid = vm.pop(); t.emit(fid, -1, Value::S(t.strOf(vm.pop())));
    });
    r.add("f>item", "core", "( i fid -- ) F: ( r -- )", [](Tap& t, Vm& vm) {
        int fid = vm.pop(), i = vm.pop(); t.emit(fid, i, Value::F(vm.fpop()));
    });
    r.add("n>item", "core", "( n i fid -- )", [](Tap& t, Vm& vm) {
        int fid = vm.pop(), i = vm.pop(); t.emit(fid, i, Value::I(vm.pop()));
    });
    r.add("s>item", "core", "( s i fid -- )", [](Tap& t, Vm& vm) {
        int fid = vm.pop(), i = vm.pop(); t.emit(fid, i, Value::S(t.strOf(vm.pop())));
    });
    r.add("list-n!", "core", "( n lid -- )", [](Tap& t, Vm& vm) {
        int lid = vm.pop(), n = vm.pop();
        if (lid < 0 || lid >= (int) t.shape.lists.size()) throw Trap(tapforth::E_RANGE, "no list id " + std::to_string(lid));
        auto& l = t.shape.lists[lid];
        if (n < 0 || n > l.capacity) throw Trap(tapforth::E_RANGE, "list '" + l.name + "' count outside capacity");
        t.pending[t.instance + "." + l.name + ".n"] = Value::I(n);
    });
    r.add("commit", "core", "( -- )", [](Tap& t, Vm&) { t.commit(); });
    r.add("err!", "core", "( s -- )", [](Tap& t, Vm& vm) {
        t.frameErr = true;
        t.frameErrText = t.strOf(vm.pop());
    });

    // ── core: time and randomness ─────────────────────────────────────
    r.add("ms", "core", "( -- n ) monotonic ms", [](Tap& t, Vm& vm) { vm.push((Cell) (int64_t) t.host->nowMs()); });
    r.add("epoch", "core", "( -- n ) UTC seconds", [](Tap&, Vm& vm) { vm.push((Cell) std::time(nullptr)); });
    r.add("tz", "core", "( -- n ) UTC offset, seconds", [](Tap&, Vm& vm) {
        time_t now = std::time(nullptr);
        struct tm lt;
        localtime_r(&now, &lt);
        vm.push((Cell) lt.tm_gmtoff);
    });
    r.add("rand", "core", "( -- n )", [](Tap&, Vm& vm) {
        static std::mt19937 rng{std::random_device{}()};
        vm.push((Cell) rng());
    });

    // ── core: timers and handlers ─────────────────────────────────────
    // ( xt ms -- ) reads as written: ['] poll 1000 every
    r.add("every", "core", "( xt ms -- tid )", [](Tap& t, Vm& vm) {
        Cell ms = vm.pop(); uint32_t xt = xtArg(vm);
        vm.push(t.host->addTimer(t, xt, ms, true));
    });
    r.add("after", "core", "( xt ms -- tid )", [](Tap& t, Vm& vm) {
        Cell ms = vm.pop(); uint32_t xt = xtArg(vm);
        vm.push(t.host->addTimer(t, xt, ms, false));
    });
    r.add("cancel", "core", "( tid -- )", [](Tap& t, Vm& vm) { t.host->cancelTimer(vm.pop()); });
    r.add("on-action", "core", "( xt aid -- )", [](Tap& t, Vm& vm) {
        Cell aid = vm.pop(); uint32_t xt = xtArg(vm);
        if (aid < 0 || aid >= (Cell) t.shape.actions.size()) throw Trap(tapforth::E_RANGE, "no action id");
        t.actionXt[aid] = xt;
    });
    r.add("arg-s", "core", "( key -- s ior ) action argument", [](Tap& t, Vm& vm) {
        std::string k = t.strOf(vm.pop());
        auto it = t.actionArgs.find(k);
        vm.push(t.str(it == t.actionArgs.end() ? "" : it->second));
        vm.push(it == t.actionArgs.end() ? tapforth::E_NOTFOUND : 0);
    });
    r.add("arg-n", "core", "( key -- n ior ) action argument", [](Tap& t, Vm& vm) {
        std::string k = t.strOf(vm.pop());
        auto it = t.actionArgs.find(k);
        vm.push(it == t.actionArgs.end() ? 0 : (Cell) std::strtol(it->second.c_str(), nullptr, 10));
        vm.push(it == t.actionArgs.end() ? tapforth::E_NOTFOUND : 0);
    });
    r.add("on-visible", "core", "( xt -- ) xt: ( flag -- )", [](Tap& t, Vm& vm) { t.visibleXt = (int32_t) xtArg(vm); });
    r.add("on-error", "core", "( xt -- ) xt: ( ior -- )", [](Tap& t, Vm& vm) { t.errorXt = (int32_t) xtArg(vm); });
    r.add("log", "core", "( s level -- )", [](Tap& t, Vm& vm) {
        int level = vm.pop(); t.host->log(t, level, t.strOf(vm.pop()));
    });
    r.add("log-n", "core", "( n -- )", [](Tap& t, Vm& vm) { t.host->log(t, 1, std::to_string(vm.pop())); });
    r.add("log-f", "core", "( F: r -- )", [](Tap& t, Vm& vm) { t.host->log(t, 1, std::to_string(vm.fpop())); });
    r.add("keep", "core", "( h -- h )", [](Tap& t, Vm& vm) { t.handles.keep(vm.top()); });
    r.add("release", "core", "( h -- )", [](Tap& t, Vm& vm) { t.handles.release(vm.pop()); });

    // ── str ───────────────────────────────────────────────────────────
    r.add("s+", "str", "( a b -- s )", [](Tap& t, Vm& vm) {
        Cell b = vm.pop(), a = vm.pop();
        std::string s = t.strOf(a) + t.strOf(b);
        if (s.size() > 4096) throw Trap(tapforth::E_NOMEM, "string too long");
        vm.push(t.str(s));
    });
    r.add("s-len", "str", "( s -- n )", [](Tap& t, Vm& vm) { vm.push((Cell) t.strOf(vm.pop()).size()); });
    r.add("s=", "str", "( a b -- flag )", [](Tap& t, Vm& vm) {
        Cell b = vm.pop(), a = vm.pop(); vm.push(t.strOf(a) == t.strOf(b) ? -1 : 0);
    });
    r.add("s-trunc", "str", "( s n -- s ) cut to n characters, adding …", [](Tap& t, Vm& vm) {
        Cell n = vm.pop();
        std::string s = t.strOf(vm.pop());
        // Count UTF-8 code points, never cutting inside one.
        size_t chars = 0, cut = std::string::npos;
        for (size_t k = 0; k < s.size(); k++) {
            if (((unsigned char) s[k] & 0xC0) == 0x80) continue;
            if ((Cell) chars == n) { cut = k; break; }
            chars++;
        }
        vm.push(t.str(cut == std::string::npos ? s : s.substr(0, cut > 0 ? cut : 0) + "…"));
    });
    r.add("n>str", "str", "( n -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(std::to_string(vm.pop()))); });
    r.add("f>str", "str", "( prec -- s ) F: ( r -- )", [](Tap& t, Vm& vm) {
        int prec = std::clamp((int) vm.pop(), 0, 9); vm.push(t.str(fixed(vm.fpop(), prec)));
    });
    r.add("str>n", "str", "( s -- n ior )", [](Tap& t, Vm& vm) {
        std::string s = t.strOf(vm.pop());
        char* e = nullptr;
        long v = std::strtol(s.c_str(), &e, 10);
        vm.push((Cell) v);
        vm.push(e != s.c_str() ? 0 : tapforth::E_PARSE);
    });
    r.add("str>f", "str", "( s -- ior ) F: ( -- r )", [](Tap& t, Vm& vm) {
        std::string s = t.strOf(vm.pop());
        char* e = nullptr;
        double v = std::strtod(s.c_str(), &e);
        vm.fpush((float) v);
        vm.push(e != s.c_str() ? 0 : tapforth::E_PARSE);
    });
    r.add("fmt-unit", "str", "( unit style -- s ) F: ( r -- )", [](Tap& t, Vm& vm) {
        int style = vm.pop(), unit = vm.pop();
        vm.push(t.str(fmtUnit(*t.host, vm.fpop(), unit, style)));
    });
    r.add("fmt-time", "str", "( epoch style -- s )", [](Tap& t, Vm& vm) {
        int style = vm.pop(); Cell e = vm.pop(); vm.push(t.str(fmtTime(e, style)));
    });
    r.add("fmt-dur", "str", "( secs -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(fmtDuration(vm.pop()))); });
}

}  // namespace taphost
