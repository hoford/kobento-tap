package dev.kobento.tap.host;

import java.util.List;

// ── System ──
public interface SystemService {
    // Groups: "system.dev", ".cpu", ".mem", ".power", ".disk", ".net", ".wifi", ".proc".
    boolean provides(String group);
    // Text readings: dev.host dev.os dev.model dev.chip net.ip net.if wifi.ssid.
    String text(String key);
    // Numbers: uptime loadavg thermal mem.total mem.used swap.used batt.pct batt.charging
    // on.ac batt.mins disk.total disk.free wifi.rssi wifi.on. NaN if unknown.
    double number(String key);
    CpuTicks cpu();
    // {rx, tx}, 64-bit counters (unsigned, in longs).
    long[] netCounters();
    List<ProcRow> procs();
    double wallSec();   // for CPU% of processes
}
