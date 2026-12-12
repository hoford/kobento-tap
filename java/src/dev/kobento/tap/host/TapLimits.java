package dev.kobento.tap.host;

import dev.kobento.tap.json.JsonValue;
import dev.kobento.tap.vm.Limits;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

// Tap Limits (docs/TAP_LIMITS.md, src/host/tap_host.h TapLimits).
//
// What one Tap may use. A manifest asks for limits under "limits"; the host caps each at its
// own ceiling (effective = min(asked, ceiling)); a limit not asked for gets the default. A
// Tap can never get more than the host allows, whatever its manifest says.
public final class TapLimits {
    // CPU
    public long fuel = 200000;          // VM instructions (and syscall cost) per callback
    public long fuelPerSec = 2000000;   // per Tap, per second of host time
    // Memory
    public long data = 16384;           // data arena bytes
    public long code = 65536;           // bytecode bytes
    public long dstack = 256, rstack = 128, fstack = 64;   // cells
    public long handles = 1024;         // live host objects
    public long strBytes = 4096;        // longest string
    public long heapBytes = 1 << 20;    // bytes held by live strings and JSON documents
    // Scheduling
    public long timers = 16;
    public long minIntervalMs = 10;
    public long logPerSec = 20;         // log lines; more are dropped (counted)
    public long faults = 20;            // faults before the Tap is disabled
    // Web
    public long httpInflight = 2;
    public long httpPerMin = 60;
    public long httpBytes = 1 << 20;    // response body cap
    public long httpTimeoutMs = 10000;
    // Storage
    public long kvKeys = 64;
    public long kvBytes = 16384;        // keys + values, per scope
    public long files = 16;
    public long fileBytes = 65536;      // all files, per scope
    public long writesPerMin = 60;      // kv and file writes and deletes
    // Google
    public long googleInflight = 2;
    public long googlePerMin = 30;
    // Compute
    public long fftMax = 4096;          // largest FFT

    private static final List<String> NAMES = Collections.unmodifiableList(Arrays.asList(
        "fuel", "fuelPerSec", "data", "code", "dstack", "rstack", "fstack", "handles", "strBytes",
        "heapBytes", "timers", "minIntervalMs", "logPerSec", "faults", "httpInflight", "httpPerMin",
        "httpBytes", "httpTimeoutMs", "kvKeys", "kvBytes", "files", "fileBytes", "writesPerMin",
        "googleInflight", "googlePerMin", "fftMax"));

    // Names, in the order docs/TAP_LIMITS.md lists them; get/set by name.
    public static List<String> names() { return NAMES; }

    public boolean has(String n) { return NAMES.contains(n); }

    public long get(String n) {
        switch (n) {
            case "fuel": return fuel;
            case "fuelPerSec": return fuelPerSec;
            case "data": return data;
            case "code": return code;
            case "dstack": return dstack;
            case "rstack": return rstack;
            case "fstack": return fstack;
            case "handles": return handles;
            case "strBytes": return strBytes;
            case "heapBytes": return heapBytes;
            case "timers": return timers;
            case "minIntervalMs": return minIntervalMs;
            case "logPerSec": return logPerSec;
            case "faults": return faults;
            case "httpInflight": return httpInflight;
            case "httpPerMin": return httpPerMin;
            case "httpBytes": return httpBytes;
            case "httpTimeoutMs": return httpTimeoutMs;
            case "kvKeys": return kvKeys;
            case "kvBytes": return kvBytes;
            case "files": return files;
            case "fileBytes": return fileBytes;
            case "writesPerMin": return writesPerMin;
            case "googleInflight": return googleInflight;
            case "googlePerMin": return googlePerMin;
            case "fftMax": return fftMax;
            default: throw new IllegalArgumentException("no limit " + n);
        }
    }

    public void set(String n, long v) {
        switch (n) {
            case "fuel": fuel = v; break;
            case "fuelPerSec": fuelPerSec = v; break;
            case "data": data = v; break;
            case "code": code = v; break;
            case "dstack": dstack = v; break;
            case "rstack": rstack = v; break;
            case "fstack": fstack = v; break;
            case "handles": handles = v; break;
            case "strBytes": strBytes = v; break;
            case "heapBytes": heapBytes = v; break;
            case "timers": timers = v; break;
            case "minIntervalMs": minIntervalMs = v; break;
            case "logPerSec": logPerSec = v; break;
            case "faults": faults = v; break;
            case "httpInflight": httpInflight = v; break;
            case "httpPerMin": httpPerMin = v; break;
            case "httpBytes": httpBytes = v; break;
            case "httpTimeoutMs": httpTimeoutMs = v; break;
            case "kvKeys": kvKeys = v; break;
            case "kvBytes": kvBytes = v; break;
            case "files": files = v; break;
            case "fileBytes": fileBytes = v; break;
            case "writesPerMin": writesPerMin = v; break;
            case "googleInflight": googleInflight = v; break;
            case "googlePerMin": googlePerMin = v; break;
            case "fftMax": fftMax = v; break;
            default: throw new IllegalArgumentException("no limit " + n);
        }
    }

    public TapLimits copy() {
        TapLimits o = new TapLimits();
        for (String n : NAMES) o.set(n, get(n));
        return o;
    }

    // Overrides from a JSON object ("limits"); unknown names are an error (err[0]).
    public boolean read(JsonValue obj, String[] err) {
        if (!obj.isObj()) { err[0] = "\"limits\" must be an object"; return false; }
        for (JsonValue.Member m : obj.o) {
            if (!has(m.key)) { err[0] = "unknown limit \"" + m.key + "\""; return false; }
            JsonValue v = m.value;
            if (!v.isNum() || v.n < 0) { err[0] = "limit \"" + m.key + "\" must be a number >= 0"; return false; }
            set(m.key, v.n >= 9.0e18 ? Long.MAX_VALUE : (long) v.n);
        }
        return true;
    }

    // min(this, ceiling) for every limit, except minIntervalMs: max(this, the host's floor).
    public TapLimits capped(TapLimits ceiling) {
        TapLimits out = copy();
        for (String n : NAMES) out.set(n, Math.min(get(n), ceiling.get(n)));
        // minIntervalMs is a floor: the host's is the least a Tap may have.
        out.minIntervalMs = Math.max(minIntervalMs, ceiling.minIntervalMs);
        return out;
    }

    public Limits vmLimits() {
        Limits l = new Limits();
        l.dataBytes = (int) Math.min(data, 1 << 26);
        l.codeBytes = (int) Math.min(code, 1 << 26);
        l.dstack = (int) Math.max(1, Math.min(dstack, 65536));
        l.rstack = (int) Math.max(2, Math.min(rstack, 65536));
        l.fstack = (int) Math.max(1, Math.min(fstack, 65536));
        l.fuel = fuel;
        return l;
    }

    // The default ceiling of a host: the most a Tap gets unless the host says otherwise.
    public static TapLimits hostCeiling() {
        TapLimits c = new TapLimits();
        c.fuel = 5000000; c.fuelPerSec = 20000000;
        c.data = 262144; c.code = 262144; c.dstack = 1024; c.rstack = 256; c.fstack = 64;
        c.handles = 4096; c.strBytes = 65536; c.heapBytes = 4 << 20;
        c.timers = 64; c.minIntervalMs = 10; c.logPerSec = 100; c.faults = 20;
        c.httpInflight = 8; c.httpPerMin = 600; c.httpBytes = 4 << 20; c.httpTimeoutMs = 30000;
        c.kvKeys = 1024; c.kvBytes = 1 << 20; c.files = 256; c.fileBytes = 4 << 20; c.writesPerMin = 600;
        c.googleInflight = 4; c.googlePerMin = 120; c.fftMax = 65536;
        return c;
    }
}
