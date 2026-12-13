package dev.kobento.tap.host;

import dev.kobento.tap.Bytes;
import dev.kobento.tap.vm.Err;
import dev.kobento.tap.vm.Trap;
import dev.kobento.tap.vm.Vm;

// Syscall groups "core" (emit, commit, time, timers, handlers, log) and "str" (strings and
// host-side formatting). Every Tap gets both. (src/host/sys_core.cpp)
//
// Everything here is specified closely enough that both ports give the same text: number
// parsing and formatting, dates (computed from the epoch and the clock's UTC offset, never from
// the platform's locale or time zone), and the random sequence (the host's xorshift32).
public final class SysCore {
    private SysCore() {}

    static int xtArg(Vm vm) {
        int xt = vm.pop();
        if (xt < 0 || xt >= vm.code.size() || vm.isEntry.get(xt) == 0)
            throw new Trap(Err.E_XT, "not an execution token");
        return xt;
    }

    // ── fmt ──

    static String fmtBytes(double v, boolean perSec) {
        String[] u = {"B", "KB", "MB", "GB", "TB", "PB"};
        int k = 0;
        while (Math.abs(v) >= 1000.0 && k < 5) { v /= 1000.0; k++; }   // SI, as Finder shows sizes
        int prec = Math.abs(v) >= 100 || k == 0 ? 0 : Math.abs(v) >= 10 ? 1 : 2;
        return Text.fixed(v, prec) + " " + u[k] + (perSec ? "/s" : "");
    }

    private static String two(long x) { return (x < 10 ? "0" : "") + x; }

    public static String fmtDuration(long s) {
        if (s < 0) return "--";
        long d = s / 86400, h = (s % 86400) / 3600, m = (s % 3600) / 60;
        if (d > 0) return d + "d " + h + "h";
        if (h > 0) return h + "h " + two(m) + "m";
        return m + "m " + two(s % 60) + "s";
    }

    private static final String DEG = Bytes.utf8("°");

    // Format a number in a unit, honouring the user's preference (imperial). Units are the u:*
    // constants: 0 none, 1 pct, 2 bytes, 3 Bps, 4 degC, 5 s, 6 kmh, 7 mm, 8 hPa, 9 mins.
    static String fmtUnit(TapHost host, double v, int unit, int style) {
        boolean valueOnly = style == 2, lng = style == 1;
        switch (unit) {
            case 1: return Text.fixed(v, Math.abs(v) < 10 ? 1 : 0) + (valueOnly ? "" : "%");
            case 2: return fmtBytes(v, false);
            case 3: return fmtBytes(v, true);
            case 4: {
                boolean f = host.options().imperial;
                double x = f ? v * 9.0 / 5.0 + 32.0 : v;
                String n = Text.fixed(x, 0);
                if (n.equals("-0")) n = "0";
                return valueOnly ? n : n + (lng ? (f ? " " + DEG + "F" : " " + DEG + "C") : DEG);
            }
            case 5: return fmtDuration((long) v);
            case 6: {
                boolean f = host.options().imperial;
                return Text.fixed(f ? v * 0.621371 : v, 0) + (valueOnly ? "" : f ? " mph" : " km/h");
            }
            case 7: return Text.fixed(v, 1) + (valueOnly ? "" : " mm");
            case 8: return Text.fixed(v, 0) + (valueOnly ? "" : " hPa");
            case 9: {
                if (v < 0) return "--";
                long m = (long) v;
                return (m / 60) + ":" + (m % 60 < 10 ? "0" : "") + (m % 60);
            }
            default: return Text.fixed(v, Math.abs(v) < 10 ? 2 : 0);
        }
    }

    private static final String[] DOW = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    private static final String[] MON = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

    // Styles: t:hm "14:05", t:hms "14:05:09", t:date "Thu  1 Jan", t:dow "Thu", t:rel "in 5m 00s" /
    // "3m 00s ago"; anything else "2026-01-01 14:05". Local time is the epoch plus the clock's
    // UTC offset.
    static String fmtTime(TapHost host, long epoch, int style) {
        if (style == 4) {
            long d = epoch - host.services().clock.epoch();
            String s = fmtDuration(d < 0 ? -d : d);
            return d < 0 ? s + " ago" : "in " + s;
        }
        Text.Civil c = Text.civil(epoch + host.services().clock.tzOffset());
        switch (style) {
            case 0: return two(c.hour) + ":" + two(c.minute);
            case 1: return two(c.hour) + ":" + two(c.minute) + ":" + two(c.second);
            case 2: return DOW[c.weekday] + " " + (c.day < 10 ? " " : "") + c.day + " " + MON[c.month - 1];
            case 3: return DOW[c.weekday];
            default:
                return c.year + "-" + two(c.month) + "-" + two(c.day) + " " + two(c.hour) + ":" + two(c.minute);
        }
    }

    private static final String ELLIPSIS = Bytes.utf8("…");

    public static void registerCore(Registry r) {
        // ── core: emitting fields ──
        r.add("f>field", "core", "( fid -- ) F: ( r -- )", (t, vm) -> {
            int fid = vm.pop(); t.emit(fid, -1, Value.F(vm.fpop()));
        });
        r.add("n>field", "core", "( n fid -- )", (t, vm) -> {
            int fid = vm.pop(); t.emit(fid, -1, Value.I(vm.pop()));
        });
        r.add("s>field", "core", "( s fid -- )", (t, vm) -> {
            int fid = vm.pop(); t.emit(fid, -1, Value.S(t.strOf(vm.pop())));
        });
        r.add("f>item", "core", "( i fid -- ) F: ( r -- )", (t, vm) -> {
            int fid = vm.pop(), i = vm.pop(); t.emit(fid, i, Value.F(vm.fpop()));
        });
        r.add("n>item", "core", "( n i fid -- )", (t, vm) -> {
            int fid = vm.pop(), i = vm.pop(); t.emit(fid, i, Value.I(vm.pop()));
        });
        r.add("s>item", "core", "( s i fid -- )", (t, vm) -> {
            int fid = vm.pop(), i = vm.pop(); t.emit(fid, i, Value.S(t.strOf(vm.pop())));
        });
        r.add("list-n!", "core", "( n lid -- )", (t, vm) -> {
            int lid = vm.pop(), n = vm.pop();
            if (lid < 0 || lid >= t.shape.lists.size()) throw new Trap(Err.E_RANGE, "no list id " + lid);
            ListDef l = t.shape.lists.get(lid);
            if (n < 0 || n > l.capacity) throw new Trap(Err.E_RANGE, "list '" + l.name + "' count outside capacity");
            t.pending.put(t.instance + "." + l.name + ".n", Value.I(n));
        });
        r.add("commit", "core", "( -- )", (t, vm) -> t.commit());
        r.add("err!", "core", "( s -- )", (t, vm) -> {
            t.frameErr = true;
            t.frameErrText = t.strOf(vm.pop());
        });

        // ── core: time and randomness ──
        r.add("ms", "core", "( -- n ) monotonic ms", (t, vm) -> vm.push((int) (long) t.host.nowMs()));
        r.add("epoch", "core", "( -- n ) UTC seconds", (t, vm) -> vm.push((int) t.host.services().clock.epoch()));
        r.add("tz", "core", "( -- n ) UTC offset, seconds", (t, vm) -> vm.push(t.host.services().clock.tzOffset()));
        r.add("rand", "core", "( -- n ) xorshift32", (t, vm) -> vm.push(t.host.random()));

        // ── core: timers and handlers ──
        // ( xt ms -- ) reads as written: ['] poll 1000 every
        r.add("every", "core", "( xt ms -- tid )", (t, vm) -> {
            int ms = vm.pop(); int xt = xtArg(vm);
            vm.push(t.host.addTimer(t, xt, ms, true));
        });
        r.add("after", "core", "( xt ms -- tid )", (t, vm) -> {
            int ms = vm.pop(); int xt = xtArg(vm);
            vm.push(t.host.addTimer(t, xt, ms, false));
        });
        r.add("cancel", "core", "( tid -- )", (t, vm) -> t.host.cancelTimer(t, vm.pop()));
        r.add("on-action", "core", "( xt aid -- )", (t, vm) -> {
            int aid = vm.pop(); int xt = xtArg(vm);
            if (aid < 0 || aid >= t.shape.actions.size()) throw new Trap(Err.E_RANGE, "no action id");
            t.actionXt.put(aid, xt);
        });
        r.add("arg-s", "core", "( key -- s ior ) action argument", (t, vm) -> {
            String k = t.strOf(vm.pop());
            String v = t.actionArgs.get(k);
            vm.push(t.str(v == null ? "" : v));
            vm.push(v == null ? Err.E_NOTFOUND : 0);
        });
        r.add("arg-n", "core", "( key -- n ior ) action argument", (t, vm) -> {
            String k = t.strOf(vm.pop());
            String v = t.actionArgs.get(k);
            int[] n = {0};
            if (v != null) Text.parseInt(v, n);
            vm.push(n[0]);
            vm.push(v == null ? Err.E_NOTFOUND : 0);
        });
        r.add("on-visible", "core", "( xt -- ) xt: ( flag -- )", (t, vm) -> t.visibleXt = xtArg(vm));
        r.add("on-error", "core", "( xt -- ) xt: ( ior -- )", (t, vm) -> t.errorXt = xtArg(vm));
        r.add("log", "core", "( s level -- )", (t, vm) -> {
            int level = vm.pop(); t.host.log(t, level, t.strOf(vm.pop()));
        });
        r.add("log-n", "core", "( n -- )", (t, vm) -> t.host.log(t, 1, Integer.toString(vm.pop())));
        r.add("log-f", "core", "( F: r -- )", (t, vm) -> t.host.log(t, 1, Text.g((double) vm.fpop(), 9)));
        r.add("keep", "core", "( h -- h )", (t, vm) -> t.handles.keep(vm.top()));
        r.add("release", "core", "( h -- )", (t, vm) -> t.handles.release(vm.pop()));

        // ── str ──
        r.add("s+", "str", "( a b -- s )", (t, vm) -> {
            int b = vm.pop(), a = vm.pop();
            String s = t.strOf(a) + t.strOf(b);
            t.charge((long) s.length() / 64);
            vm.push(t.str(s));
        });
        r.add("s-len", "str", "( s -- n )", (t, vm) -> vm.push(t.strOf(vm.pop()).length()));
        r.add("s=", "str", "( a b -- flag )", (t, vm) -> {
            int b = vm.pop(), a = vm.pop(); vm.push(t.strOf(a).equals(t.strOf(b)) ? -1 : 0);
        });
        r.add("s-line", "str", "( s n -- s ) the n-th line (from 0), without its end; empty past the last", (t, vm) -> {
            int n = vm.pop();
            String s = t.strOf(vm.pop());
            int start = 0;
            for (int k = 0; k < n && start >= 0; k++) {
                int nl = s.indexOf('\n', start);
                start = nl < 0 ? -1 : nl + 1;
            }
            String line = "";
            if (n >= 0 && start >= 0 && start <= s.length()) {
                int end = s.indexOf('\n', start);
                line = s.substring(start, end < 0 ? s.length() : end);
                if (line.endsWith("\r")) line = line.substring(0, line.length() - 1);
            }
            vm.push(t.str(line));
        });
        r.add("s-trunc", "str", "( s n -- s ) cut to n characters, adding " + ELLIPSIS, (t, vm) -> {
            int n = vm.pop();
            String s = t.strOf(vm.pop());
            // Count UTF-8 code points, never cutting inside one.
            int chars = 0, cut = -1;
            for (int k = 0; k < s.length(); k++) {
                if ((s.charAt(k) & 0xC0) == 0x80) continue;
                if (chars == n) { cut = k; break; }
                chars++;
            }
            vm.push(t.str(cut < 0 ? s : s.substring(0, cut) + ELLIPSIS));
        });
        r.add("n>str", "str", "( n -- s )", (t, vm) -> vm.push(t.str(Integer.toString(vm.pop()))));
        r.add("f>str", "str", "( prec -- s ) F: ( r -- )", (t, vm) -> {
            int prec = Math.max(0, Math.min(9, vm.pop())); vm.push(t.str(Text.fixed((double) vm.fpop(), prec)));
        });
        r.add("str>n", "str", "( s -- n ior )", (t, vm) -> {
            int[] n = {0};
            boolean ok = Text.parseInt(t.strOf(vm.pop()), n);
            vm.push(n[0]);
            vm.push(ok ? 0 : Err.E_PARSE);
        });
        r.add("str>f", "str", "( s -- ior ) F: ( -- r )", (t, vm) -> {
            double[] d = {0};
            boolean ok = Text.parseFloat(t.strOf(vm.pop()), d);
            vm.fpush((float) d[0]);
            vm.push(ok ? 0 : Err.E_PARSE);
        });
        r.add("fmt-unit", "str", "( unit style -- s ) F: ( r -- )", (t, vm) -> {
            int style = vm.pop(), unit = vm.pop();
            vm.push(t.str(fmtUnit(t.host, (double) vm.fpop(), unit, style)));
        });
        r.add("fmt-time", "str", "( epoch style -- s )", (t, vm) -> {
            int style = vm.pop(); int e = vm.pop(); vm.push(t.str(fmtTime(t.host, e, style)));
        });
        r.add("fmt-dur", "str", "( secs -- s )", (t, vm) -> vm.push(t.str(fmtDuration(vm.pop()))));
    }
}
