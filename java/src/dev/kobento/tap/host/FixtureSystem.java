package dev.kobento.tap.host;

import dev.kobento.tap.json.JsonValue;

import java.util.ArrayList;
import java.util.List;

// Fixed system readings: {"text": {...}, "number": {...}, "cpu": [[[busy, total], ...], ...]
// (one sample per call), "net": [[rx, tx], ...], "procs": [[{name cpuSec mem pid}...], ...],
// "wall": [0, 1, 2, ...], "provides": [...]}. Past the end of a list, the last entry repeats.
public final class FixtureSystem implements SystemService {
    public JsonValue spec = new JsonValue();
    public int cpuAt = 0, netAt = 0, procAt = 0, wallAt = 0;

    @Override
    public boolean provides(String g) {
        JsonValue p = spec.get("provides");
        if (p == null || !p.isArr()) return g.startsWith("system.");
        for (JsonValue x : p.a) if (x.s.equals(g)) return true;
        return false;
    }

    @Override
    public String text(String k) {
        JsonValue t = spec.get("text");
        return t != null ? t.str(k) : "";
    }

    @Override
    public double number(String k) {
        JsonValue n = spec.get("number");
        JsonValue v = n != null ? n.get(k) : null;
        return v != null && v.isNum() ? v.n : Double.NaN;
    }

    private static JsonValue nth(JsonValue arr, int[] at) {
        if (arr == null || !arr.isArr() || arr.a.isEmpty()) return null;
        JsonValue v = arr.a.get(Math.min(at[0], arr.a.size() - 1));
        at[0]++;
        return v;
    }

    // (uint64_t) of a double
    static long u64(double d) {
        if (!(d > 0)) return (long) d;
        if (d >= 9223372036854775808.0) return (long) (d - 9223372036854775808.0) + Long.MIN_VALUE;
        return (long) d;
    }

    // std::vector::at
    private static JsonValue at(JsonValue v, int i) {
        if (i >= v.a.size()) throw new IndexOutOfBoundsException("vector");
        return v.a.get(i);
    }

    @Override
    public CpuTicks cpu() {
        CpuTicks c = new CpuTicks();
        int[] a = {cpuAt};
        JsonValue s = nth(spec.get("cpu"), a);
        cpuAt = a[0];
        if (s != null) {
            c.busy = new long[s.a.size()];
            c.total = new long[s.a.size()];
            for (int k = 0; k < s.a.size(); k++) {
                JsonValue core = s.a.get(k);
                c.busy[k] = u64(at(core, 0).n);
                c.total[k] = u64(at(core, 1).n);
            }
        }
        return c;
    }

    @Override
    public long[] netCounters() {
        long[] r = {0, 0};
        int[] a = {netAt};
        JsonValue s = nth(spec.get("net"), a);
        netAt = a[0];
        if (s != null) {
            r[0] = u64(at(s, 0).n);
            r[1] = u64(at(s, 1).n);
        }
        return r;
    }

    @Override
    public List<ProcRow> procs() {
        List<ProcRow> rows = new ArrayList<>();
        int[] a = {procAt};
        JsonValue s = nth(spec.get("procs"), a);
        procAt = a[0];
        if (s != null)
            for (JsonValue p : s.a) rows.add(new ProcRow(p.str("name"), p.num("cpuSec"), p.num("mem"), (int) p.num("pid")));
        return rows;
    }

    @Override
    public double wallSec() {
        int[] a = {wallAt};
        JsonValue s = nth(spec.get("wall"), a);
        wallAt = a[0];
        return s != null ? s.n : 0;
    }
}
