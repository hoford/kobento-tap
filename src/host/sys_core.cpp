// Syscall groups "core" (emit, commit, time, timers, handlers, log) and "str" (strings and
// host-side formatting). Every Tap gets both.
//
// Everything here is specified closely enough that the Java port gives the same text: number
// parsing and formatting, dates (computed from the epoch and the clock's UTC offset, never from
// the C library's locale or time zone), and the random sequence (the host's xorshift32).
#include "tap_host.h"
#include "host/text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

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

static std::string fmtBytes(double v, bool perSec) {
    const char* u[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    int k = 0;
    while (std::fabs(v) >= 1000.0 && k < 5) { v /= 1000.0; k++; }   // SI, as Finder shows sizes
    int prec = std::fabs(v) >= 100 || k == 0 ? 0 : std::fabs(v) >= 10 ? 1 : 2;
    return text::fixed(v, prec) + " " + u[k] + (perSec ? "/s" : "");
}

std::string fmtDuration(int64_t s) {
    if (s < 0) return "--";
    int64_t d = s / 86400, h = (s % 86400) / 3600, m = (s % 3600) / 60;
    auto two = [](int64_t x) { return (x < 10 ? "0" : "") + std::to_string(x); };
    if (d > 0) return std::to_string(d) + "d " + std::to_string(h) + "h";
    if (h > 0) return std::to_string(h) + "h " + two(m) + "m";
    return std::to_string(m) + "m " + two(s % 60) + "s";
}

// Format a number in a unit, honouring the user's preference (imperial). Units are the u:*
// constants: 0 none, 1 pct, 2 bytes, 3 Bps, 4 degC, 5 s, 6 kmh, 7 mm, 8 hPa, 9 mins.
static std::string fmtUnit(const TapHost& host, double v, int unit, int style) {
    bool valueOnly = style == 2, lng = style == 1;
    switch (unit) {
        case 1: return text::fixed(v, std::fabs(v) < 10 ? 1 : 0) + (valueOnly ? "" : "%");
        case 2: return fmtBytes(v, false);
        case 3: return fmtBytes(v, true);
        case 4: {
            bool f = host.options().imperial;
            double x = f ? v * 9.0 / 5.0 + 32.0 : v;
            std::string n = text::fixed(x, 0);
            if (n == "-0") n = "0";
            return valueOnly ? n : n + (lng ? (f ? " °F" : " °C") : "°");
        }
        case 5: return fmtDuration((int64_t) v);
        case 6: {
            bool f = host.options().imperial;
            return text::fixed(f ? v * 0.621371 : v, 0) + (valueOnly ? "" : f ? " mph" : " km/h");
        }
        case 7: return text::fixed(v, 1) + (valueOnly ? "" : " mm");
        case 8: return text::fixed(v, 0) + (valueOnly ? "" : " hPa");
        case 9: {
            if (v < 0) return "--";
            int64_t m = (int64_t) v;
            return std::to_string(m / 60) + ":" + (m % 60 < 10 ? "0" : "") + std::to_string(m % 60);
        }
        default: return text::fixed(v, std::fabs(v) < 10 ? 2 : 0);
    }
}

// Styles: t:hm "14:05", t:hms "14:05:09", t:date "Thu  1 Jan", t:dow "Thu", t:rel "in 5m 00s" /
// "3m 00s ago"; anything else "2026-01-01 14:05". Local time is the epoch plus the clock's
// UTC offset.
static std::string fmtTime(TapHost& host, int64_t epoch, int style) {
    if (style == 4) {
        int64_t d = epoch - host.services().clock->epoch();
        std::string s = fmtDuration(d < 0 ? -d : d);
        return d < 0 ? s + " ago" : "in " + s;
    }
    text::Civil c = text::civil(epoch + host.services().clock->tzOffset());
    static const char* dow[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char* mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    auto two = [](int x) { return (x < 10 ? "0" : "") + std::to_string(x); };
    switch (style) {
        case 0: return two(c.hour) + ":" + two(c.minute);
        case 1: return two(c.hour) + ":" + two(c.minute) + ":" + two(c.second);
        case 2: return std::string(dow[c.weekday]) + " " + (c.day < 10 ? " " : "") + std::to_string(c.day) + " " + mon[c.month - 1];
        case 3: return dow[c.weekday];
        default:
            return std::to_string(c.year) + "-" + two(c.month) + "-" + two(c.day) + " " + two(c.hour) + ":" + two(c.minute);
    }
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
    r.add("epoch", "core", "( -- n ) UTC seconds", [](Tap& t, Vm& vm) { vm.push((Cell) t.host->services().clock->epoch()); });
    r.add("tz", "core", "( -- n ) UTC offset, seconds", [](Tap& t, Vm& vm) { vm.push((Cell) t.host->services().clock->tzOffset()); });
    r.add("rand", "core", "( -- n ) xorshift32", [](Tap& t, Vm& vm) { vm.push((Cell) t.host->random()); });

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
    r.add("cancel", "core", "( tid -- )", [](Tap& t, Vm& vm) { t.host->cancelTimer(t, vm.pop()); });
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
        int32_t n = 0;
        if (it != t.actionArgs.end()) text::parseInt(it->second, n);
        vm.push(n);
        vm.push(it == t.actionArgs.end() ? tapforth::E_NOTFOUND : 0);
    });
    r.add("on-visible", "core", "( xt -- ) xt: ( flag -- )", [](Tap& t, Vm& vm) { t.visibleXt = (int32_t) xtArg(vm); });
    r.add("on-error", "core", "( xt -- ) xt: ( ior -- )", [](Tap& t, Vm& vm) { t.errorXt = (int32_t) xtArg(vm); });
    r.add("log", "core", "( s level -- )", [](Tap& t, Vm& vm) {
        int level = vm.pop(); t.host->log(t, level, t.strOf(vm.pop()));
    });
    r.add("log-n", "core", "( n -- )", [](Tap& t, Vm& vm) { t.host->log(t, 1, std::to_string(vm.pop())); });
    r.add("log-f", "core", "( F: r -- )", [](Tap& t, Vm& vm) { t.host->log(t, 1, text::g((double) vm.fpop(), 9)); });
    r.add("keep", "core", "( h -- h )", [](Tap& t, Vm& vm) { t.handles.keep(vm.top()); });
    r.add("release", "core", "( h -- )", [](Tap& t, Vm& vm) { t.handles.release(vm.pop()); });

    // ── str ───────────────────────────────────────────────────────────
    r.add("s+", "str", "( a b -- s )", [](Tap& t, Vm& vm) {
        Cell b = vm.pop(), a = vm.pop();
        std::string s = t.strOf(a) + t.strOf(b);
        t.charge((int64_t) s.size() / 64);
        vm.push(t.str(s));
    });
    r.add("s-len", "str", "( s -- n )", [](Tap& t, Vm& vm) { vm.push((Cell) t.strOf(vm.pop()).size()); });
    r.add("s=", "str", "( a b -- flag )", [](Tap& t, Vm& vm) {
        Cell b = vm.pop(), a = vm.pop(); vm.push(t.strOf(a) == t.strOf(b) ? -1 : 0);
    });
    r.add("s-line", "str", "( s n -- s ) the n-th line (from 0), without its end; empty past the last", [](Tap& t, Vm& vm) {
        Cell n = vm.pop();
        std::string s = t.strOf(vm.pop());
        size_t start = 0;
        for (Cell k = 0; k < n && start != std::string::npos; k++) {
            size_t nl = s.find('\n', start);
            start = nl == std::string::npos ? std::string::npos : nl + 1;
        }
        std::string line;
        if (n >= 0 && start != std::string::npos && start <= s.size()) {
            size_t end = s.find('\n', start);
            line = s.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (!line.empty() && line.back() == '\r') line.pop_back();
        }
        vm.push(t.str(line));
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
        vm.push(t.str(cut == std::string::npos ? s : s.substr(0, cut) + "…"));
    });
    r.add("n>str", "str", "( n -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(std::to_string(vm.pop()))); });
    r.add("f>str", "str", "( prec -- s ) F: ( r -- )", [](Tap& t, Vm& vm) {
        int prec = std::clamp((int) vm.pop(), 0, 9); vm.push(t.str(text::fixed((double) vm.fpop(), prec)));
    });
    r.add("str>n", "str", "( s -- n ior )", [](Tap& t, Vm& vm) {
        int32_t n = 0;
        bool ok = text::parseInt(t.strOf(vm.pop()), n);
        vm.push(n);
        vm.push(ok ? 0 : tapforth::E_PARSE);
    });
    r.add("str>f", "str", "( s -- ior ) F: ( -- r )", [](Tap& t, Vm& vm) {
        double d = 0;
        bool ok = text::parseFloat(t.strOf(vm.pop()), d);
        vm.fpush((float) d);
        vm.push(ok ? 0 : tapforth::E_PARSE);
    });
    r.add("fmt-unit", "str", "( unit style -- s ) F: ( r -- )", [](Tap& t, Vm& vm) {
        int style = vm.pop(), unit = vm.pop();
        vm.push(t.str(fmtUnit(*t.host, (double) vm.fpop(), unit, style)));
    });
    r.add("fmt-time", "str", "( epoch style -- s )", [](Tap& t, Vm& vm) {
        int style = vm.pop(); Cell e = vm.pop(); vm.push(t.str(fmtTime(*t.host, e, style)));
    });
    r.add("fmt-dur", "str", "( secs -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(fmtDuration(vm.pop()))); });
}

}  // namespace taphost
