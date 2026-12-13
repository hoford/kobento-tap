package dev.kobento.tap.host;

import dev.kobento.tap.vm.Err;
import dev.kobento.tap.vm.Trap;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

// System service syscalls (src/host/sys_system.cpp): system.dev, .cpu, .mem, .power, .disk,
// .net, .wifi, .proc.
//
// The readings come from the host's SystemService (sys_mac.mm on macOS, a fixture in tests,
// the Android or JVM provider here). The arithmetic on them is here, shared: CPU % from tick
// deltas, network deltas from 64-bit counters, process CPU % and ranking. So a Tap gets the
// same numbers from the same readings on every host.
public final class SysSystem {
    private SysSystem() {}

    static SystemService sys(Tap t) {
        SystemService s = t.host.services().system;
        if (s == null) throw new Trap(Err.E_DENIED, "no system service");
        return s;
    }

    static float num(Tap t, String key) {
        double v = sys(t).number(key);
        return Double.isNaN(v) ? 0.0f : (float) v;
    }

    static int inum(Tap t, String key, int unknown) {
        double v = sys(t).number(key);
        if (Double.isNaN(v)) return unknown;
        if (v >= 2147483647.0) return Integer.MAX_VALUE;
        if (v <= -2147483648.0) return Integer.MIN_VALUE;
        return (int) Tap.llround(v);
    }

    static int flag(Tap t, String key) {
        double v = sys(t).number(key);
        return !Double.isNaN(v) && v != 0 ? -1 : 0;
    }

    // uint64 → double
    static double u64(long v) {
        // Halve with a sticky low bit, convert, double: correctly rounded, as C++ (double) uint64_t.
        return v >= 0 ? (double) v : (double) ((v >>> 1) | (v & 1)) * 2.0;
    }

    static final class CpuState {
        long[] prevBusy = new long[0], prevTotal = new long[0];
        float[] core = new float[0];
        float total = 0;
    }

    @SuppressWarnings("unchecked")
    static <T> T stateOf(Tap t, String key, java.util.function.Supplier<T> make) {
        Object p = t.state.get(key);
        if (p == null) { p = make.get(); t.state.put(key, p); }
        return (T) p;
    }

    static int cpuSample(Tap t) {
        CpuState s = stateOf(t, "cpu", CpuState::new);
        CpuTicks ticks = sys(t).cpu();
        int count = Math.min(ticks.busy.length, ticks.total.length);
        boolean first = s.prevBusy.length != count;
        if (first) { s.prevBusy = new long[count]; s.prevTotal = new long[count]; }
        s.core = new float[count];
        long sumBusy = 0, sumTotal = 0;
        for (int c = 0; c < count; c++) {
            long db = ticks.busy[c] - s.prevBusy[c], dt = ticks.total[c] - s.prevTotal[c];
            s.core[c] = (!first && dt != 0) ? (float) (100.0 * u64(db) / u64(dt)) : 0.0f;
            sumBusy += db;
            sumTotal += dt;
            s.prevBusy[c] = ticks.busy[c];
            s.prevTotal[c] = ticks.total[c];
        }
        s.total = (!first && sumTotal != 0) ? (float) (100.0 * u64(sumBusy) / u64(sumTotal)) : 0.0f;
        return count;
    }

    static final class NetState { boolean primed = false; long rx = 0, tx = 0; }

    static final class ProcState {
        Map<Integer, Double> prevCpuSec = new HashMap<>();
        double prevWall = 0;
        static final class Row {
            final String name; final float cpu; final double mem; final int pid;
            Row(String name, float cpu, double mem, int pid) { this.name = name; this.cpu = cpu; this.mem = mem; this.pid = pid; }
        }
        List<Row> top = new ArrayList<>();
    }

    static int procSample(Tap t, int n, int sortBy) {
        ProcState s = stateOf(t, "proc", ProcState::new);
        List<ProcRow> rows = sys(t).procs();
        t.charge((long) rows.size());
        double now = sys(t).wallSec(), dt = s.prevWall > 0 ? now - s.prevWall : 0;
        Map<Integer, Double> cur = new HashMap<>();
        List<ProcState.Row> out = new ArrayList<>();
        for (ProcRow r : rows) {
            cur.put(r.pid, r.cpuSec);
            float cpu = 0;
            Double prev = s.prevCpuSec.get(r.pid);
            if (dt > 0 && prev != null && r.cpuSec >= prev)
                cpu = (float) (100.0 * (r.cpuSec - prev) / dt);
            out.add(new ProcState.Row(r.name, cpu, r.mem, r.pid));
        }
        s.prevCpuSec = cur;
        s.prevWall = now;
        // Ties go to the lower pid, so every host ranks the same readings the same way.
        out.sort((a, b) -> {
            boolean differ = sortBy == 1 ? a.mem != b.mem : a.cpu != b.cpu;
            if (differ) {
                boolean aFirst = sortBy == 1 ? a.mem > b.mem : a.cpu > b.cpu;
                return aFirst ? -1 : 1;
            }
            return Integer.compare(a.pid, b.pid);
        });
        if (out.size() > n) out = new ArrayList<>(out.subList(0, n));
        s.top = out;
        return out.size();
    }

    public static void registerSystem(Registry r) {
        // ── system.dev ──
        r.add("dev-host", "system.dev", "( -- s )", (t, vm) -> vm.push(t.str(sys(t).text("dev.host"))));
        r.add("dev-os", "system.dev", "( -- s )", (t, vm) -> vm.push(t.str(sys(t).text("dev.os"))));
        r.add("dev-model", "system.dev", "( -- s )", (t, vm) -> vm.push(t.str(sys(t).text("dev.model"))));
        r.add("dev-chip", "system.dev", "( -- s )", (t, vm) -> vm.push(t.str(sys(t).text("dev.chip"))));
        r.add("uptime", "system.dev", "( -- n ) seconds", (t, vm) -> vm.push(inum(t, "uptime", 0)));
        r.add("loadavg", "system.dev", "( F: -- r ) 1-minute load average", (t, vm) -> vm.fpush(num(t, "loadavg")));
        r.add("thermal", "system.dev", "( -- n ) 0 nominal, 1 fair, 2 serious, 3 critical", (t, vm) -> vm.push(inum(t, "thermal", 0)));

        // ── system.cpu ──
        r.add("cpu-sample", "system.cpu", "( -- cores ) take a sample; loads are since the previous one", (t, vm) -> vm.push(cpuSample(t)));
        r.add("cpu-load", "system.cpu", "( F: -- r ) % busy, all cores", (t, vm) -> vm.fpush(stateOf(t, "cpu", CpuState::new).total));
        r.add("cpu-core", "system.cpu", "( i -- ) F: ( -- r ) % busy, one core", (t, vm) -> {
            CpuState s = stateOf(t, "cpu", CpuState::new);
            int i = vm.pop();
            if (i < 0 || i >= s.core.length) throw new Trap(Err.E_RANGE, "no core " + i);
            vm.fpush(s.core[i]);
        });

        // ── system.mem ──
        r.add("mem-total", "system.mem", "( F: -- bytes )", (t, vm) -> vm.fpush(num(t, "mem.total")));
        r.add("mem-used", "system.mem", "( F: -- bytes ) app + wired + compressed, as Activity Monitor", (t, vm) -> vm.fpush(num(t, "mem.used")));
        r.add("swap-used", "system.mem", "( F: -- bytes )", (t, vm) -> vm.fpush(num(t, "swap.used")));

        // ── system.power ──
        r.add("batt-pct", "system.power", "( -- n ) 0..100, -1 if there is no battery", (t, vm) -> vm.push(inum(t, "batt.pct", -1)));
        r.add("batt-charging", "system.power", "( -- flag )", (t, vm) -> vm.push(flag(t, "batt.charging")));
        r.add("on-ac", "system.power", "( -- flag )", (t, vm) -> vm.push(flag(t, "on.ac")));
        r.add("batt-mins", "system.power", "( -- n ) minutes to empty, -1 unknown", (t, vm) -> vm.push(inum(t, "batt.mins", -1)));

        // ── system.disk ──
        r.add("disk-total", "system.disk", "( F: -- bytes )", (t, vm) -> vm.fpush(num(t, "disk.total")));
        r.add("disk-free", "system.disk", "( F: -- bytes )", (t, vm) -> vm.fpush(num(t, "disk.free")));

        // ── system.net ──
        r.add("net-ip", "system.net", "( -- s ) primary IPv4 address", (t, vm) -> vm.push(t.str(sys(t).text("net.ip"))));
        r.add("net-if", "system.net", "( -- s ) primary interface name", (t, vm) -> vm.push(t.str(sys(t).text("net.if"))));
        // Deltas, not totals: lifetime counters are tens of GB, and a binary32 float has 24 bits
        // of mantissa, so (total_now - total_before) in floats would be noise. The host keeps
        // the 64-bit counters per Tap and hands back what moved since this Tap last asked.
        r.add("net-delta", "system.net", "( F: -- rx tx ) bytes since this Tap's previous call (0 0 the first time)", (t, vm) -> {
            NetState s = stateOf(t, "net", NetState::new);
            long[] c = sys(t).netCounters();
            long rx = c[0], tx = c[1];
            double drx = (s.primed && Long.compareUnsigned(rx, s.rx) >= 0) ? u64(rx - s.rx) : 0;
            double dtx = (s.primed && Long.compareUnsigned(tx, s.tx) >= 0) ? u64(tx - s.tx) : 0;
            s.primed = true;
            s.rx = rx;
            s.tx = tx;
            vm.fpush((float) drx);
            vm.fpush((float) dtx);
        });

        // ── system.wifi ──
        r.add("wifi-rssi", "system.wifi", "( -- dBm ) 0 if unknown", (t, vm) -> vm.push(inum(t, "wifi.rssi", 0)));
        r.add("wifi-ssid", "system.wifi", "( -- s ) empty if unknown", (t, vm) -> vm.push(t.str(sys(t).text("wifi.ssid"))));
        r.add("wifi-on", "system.wifi", "( -- flag )", (t, vm) -> vm.push(flag(t, "wifi.on")));

        // ── system.loc ────────────────────────────────────────────────────

        // Where the device is, as its platform last knew it (no fix is requested by these words).

        r.add("loc-ok", "system.loc", "( -- flag ) a position is known", (t, vm) ->

                vm.push(!Double.isNaN(sys(t).number("loc.lat")) && !Double.isNaN(sys(t).number("loc.lon")) ? -1 : 0));

        r.add("loc-lat", "system.loc", "( F: -- deg ) latitude, 0 if unknown", (t, vm) -> vm.fpush(num(t, "loc.lat")));

        r.add("loc-lon", "system.loc", "( F: -- deg ) longitude, 0 if unknown", (t, vm) -> vm.fpush(num(t, "loc.lon")));

        r.add("loc-acc", "system.loc", "( F: -- m ) accuracy radius, 0 if unknown", (t, vm) -> vm.fpush(num(t, "loc.acc")));

        r.add("loc-age", "system.loc", "( -- s ) seconds since the fix, -1 if unknown", (t, vm) -> vm.push(inum(t, "loc.age", -1)));

        r.add("loc-place", "system.loc", "( -- s ) the place's name (\"San Jose\"), empty if unknown",

                (t, vm) -> vm.push(t.str(sys(t).text("loc.place"))));


        // ── system.proc ──
        r.add("proc-top", "system.proc", "( n sortby -- count ) snapshot the top n processes (sort:cpu|sort:mem)", (t, vm) -> {
            int sortBy = vm.pop(), n = vm.pop();
            vm.push(procSample(t, Math.max(0, Math.min(64, n)), sortBy));
        });
        r.add("proc-name", "system.proc", "( i -- s )", (t, vm) -> vm.push(t.str(row(t, vm.pop()).name)));
        r.add("proc-cpu", "system.proc", "( i -- ) F: ( -- r ) % of one core", (t, vm) -> vm.fpush(row(t, vm.pop()).cpu));
        r.add("proc-mem", "system.proc", "( i -- ) F: ( -- bytes ) resident", (t, vm) -> vm.fpush((float) row(t, vm.pop()).mem));
    }

    private static ProcState.Row row(Tap t, int i) {
        ProcState s = stateOf(t, "proc", ProcState::new);
        if (i < 0 || i >= s.top.size()) throw new Trap(Err.E_RANGE, "no process row " + i);
        return s.top.get(i);
    }
}
