package dev.kobento.tap.desktop;

import dev.kobento.tap.Bytes;
import dev.kobento.tap.host.CpuTicks;
import dev.kobento.tap.host.ProcRow;
import dev.kobento.tap.host.SystemService;

import java.io.File;
import java.lang.management.ManagementFactory;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.NetworkInterface;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Optional;

// A SystemService for a desktop JVM (the counterpart of sys_mac.mm), DESKTOP ONLY: it uses
// java.lang.management, com.sun.management and ProcessHandle, which Android does not have. Core
// classes never reference it; an Android host supplies its own SystemService.
//
// Provides system.dev, .cpu, .mem, .disk, .net and .proc. Not .power or .wifi: the JVM cannot
// read them, and a Tap that needs a group the host does not provide is refused at load.
// CPU ticks and network counters come from /proc where there is one (Linux); elsewhere CPU
// ticks are synthesized from the JVM's recent system CPU load, and network counters are 0.
public final class JvmSystem implements SystemService {
    private final java.lang.management.OperatingSystemMXBean os = ManagementFactory.getOperatingSystemMXBean();
    private long synthBusy = 0, synthTotal = 0, synthLastNs = System.nanoTime();

    @Override
    public boolean provides(String g) {
        return g.equals("system.dev") || g.equals("system.cpu") || g.equals("system.mem") || g.equals("system.disk")
            || g.equals("system.net") || g.equals("system.proc");
    }

    private static String slurp(String path) {
        try {
            return new String(Files.readAllBytes(Paths.get(path)), StandardCharsets.UTF_8);
        } catch (Exception e) {
            return null;
        }
    }

    // Byte strings out (UTF-8).
    @Override
    public String text(String k) {
        switch (k) {
            case "dev.host": {
                try {
                    String h = InetAddress.getLocalHost().getHostName();
                    if (h.endsWith(".local")) h = h.substring(0, h.length() - 6);
                    return Bytes.utf8(h);
                } catch (Exception e) {
                    return "";
                }
            }
            case "dev.os": return Bytes.utf8(System.getProperty("os.name", "") + " " + System.getProperty("os.version", ""));
            case "dev.model": return "";
            case "dev.chip": return Bytes.utf8(System.getProperty("os.arch", ""));
            case "net.ip": case "net.if": {
                String[] p = primaryIp();
                return Bytes.utf8(k.equals("net.ip") ? p[0] : p[1]);
            }
            default: return "";
        }
    }

    // {ip, interface name} of the first interface that is up, not loopback, with an IPv4 address.
    private static String[] primaryIp() {
        try {
            for (NetworkInterface n : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (!n.isUp() || n.isLoopback() || n.isVirtual()) continue;
                for (InetAddress a : Collections.list(n.getInetAddresses()))
                    if (a instanceof Inet4Address) return new String[] {a.getHostAddress(), n.getName()};
            }
        } catch (Exception ignored) { }
        return new String[] {"", ""};
    }

    private com.sun.management.OperatingSystemMXBean sun() {
        return os instanceof com.sun.management.OperatingSystemMXBean ? (com.sun.management.OperatingSystemMXBean) os : null;
    }

    @Override
    public double number(String k) {
        com.sun.management.OperatingSystemMXBean s = sun();
        switch (k) {
            case "uptime": {
                String u = slurp("/proc/uptime");
                if (u == null) return Double.NaN;
                try { return Math.floor(Double.parseDouble(u.trim().split("\\s+")[0])); } catch (Exception e) { return Double.NaN; }
            }
            case "loadavg": { double l = os.getSystemLoadAverage(); return l < 0 ? Double.NaN : l; }
            case "mem.total": return s == null ? Double.NaN : (double) s.getTotalMemorySize();
            case "mem.used": return s == null ? Double.NaN : (double) (s.getTotalMemorySize() - s.getFreeMemorySize());
            case "swap.used": return s == null ? Double.NaN : (double) (s.getTotalSwapSpaceSize() - s.getFreeSwapSpaceSize());
            case "disk.total": return (double) new File("/").getTotalSpace();
            case "disk.free": return (double) new File("/").getUsableSpace();
            default: return Double.NaN;
        }
    }

    @Override
    public CpuTicks cpu() {
        CpuTicks out = new CpuTicks();
        String stat = slurp("/proc/stat");
        if (stat != null) {
            List<long[]> cores = new ArrayList<>();
            for (String line : stat.split("\n")) {
                if (!line.startsWith("cpu") || line.startsWith("cpu ")) continue;
                String[] f = line.trim().split("\\s+");
                if (f.length < 5) continue;
                long user = Long.parseLong(f[1]), nice = Long.parseLong(f[2]), sys = Long.parseLong(f[3]), idle = Long.parseLong(f[4]);
                cores.add(new long[] {user + sys + nice, user + sys + nice + idle});
            }
            out.busy = new long[cores.size()];
            out.total = new long[cores.size()];
            for (int c = 0; c < cores.size(); c++) { out.busy[c] = cores.get(c)[0]; out.total[c] = cores.get(c)[1]; }
            return out;
        }
        // Synthesized: elapsed ms as ticks, busy in proportion to the recent system CPU load.
        com.sun.management.OperatingSystemMXBean s = sun();
        double load = s == null ? -1 : s.getCpuLoad();
        long now = System.nanoTime(), ms = Math.max(0, (now - synthLastNs) / 1_000_000L);
        synthLastNs = now;
        synthTotal += ms;
        synthBusy += load < 0 ? 0 : Math.round(load * ms);
        int n = Math.max(1, os.getAvailableProcessors());
        out.busy = new long[n];
        out.total = new long[n];
        for (int c = 0; c < n; c++) { out.busy[c] = synthBusy; out.total[c] = synthTotal; }
        return out;
    }

    @Override
    public long[] netCounters() {
        long rx = 0, tx = 0;
        String dev = slurp("/proc/net/dev");
        if (dev != null) {
            for (String line : dev.split("\n")) {
                int colon = line.indexOf(':');
                if (colon < 0) continue;
                String name = line.substring(0, colon).trim();
                if (name.equals("lo")) continue;
                String[] f = line.substring(colon + 1).trim().split("\\s+");
                if (f.length < 9) continue;
                try { rx += Long.parseUnsignedLong(f[0]); tx += Long.parseUnsignedLong(f[8]); } catch (NumberFormatException ignored) { }
            }
        }
        return new long[] {rx, tx};
    }

    @Override
    public List<ProcRow> procs() {
        List<ProcRow> rows = new ArrayList<>();
        ProcessHandle.allProcesses().forEach(p -> {
            ProcessHandle.Info info = p.info();
            Optional<java.time.Duration> cpu = info.totalCpuDuration();
            if (!cpu.isPresent()) return;   // not ours
            String cmd = info.command().orElse("");
            int slash = cmd.lastIndexOf('/');
            String name = slash >= 0 ? cmd.substring(slash + 1) : cmd;
            if (name.isEmpty()) name = Long.toString(p.pid());
            rows.add(new ProcRow(Bytes.utf8(name), cpu.get().toNanos() / 1e9, 0, (int) p.pid()));
        });
        return rows;
    }

    @Override
    public double wallSec() { return System.nanoTime() / 1e9; }
}
