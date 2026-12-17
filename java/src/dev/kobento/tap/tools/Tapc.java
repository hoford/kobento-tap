package dev.kobento.tap.tools;

import dev.kobento.tap.Bytes;
import dev.kobento.tap.desktop.TapRun;
import dev.kobento.tap.host.FixtureGoogle;
import dev.kobento.tap.host.FixtureKeyed;
import dev.kobento.tap.host.FixtureMedia;
import dev.kobento.tap.host.FixtureSystem;
import dev.kobento.tap.host.HostOptions;
import dev.kobento.tap.host.MemoryStorage;
import dev.kobento.tap.host.Services;
import dev.kobento.tap.host.Conform;
import dev.kobento.tap.host.Registry;
import dev.kobento.tap.host.Shape;
import dev.kobento.tap.host.SysDef;
import dev.kobento.tap.host.Tap;
import dev.kobento.tap.host.TapHost;
import dev.kobento.tap.host.TapLimits;
import dev.kobento.tap.host.Text;
import dev.kobento.tap.vm.CompileError;
import dev.kobento.tap.vm.CompileHost;
import dev.kobento.tap.vm.Compiler;
import dev.kobento.tap.vm.Image;
import dev.kobento.tap.vm.Op;
import dev.kobento.tap.vm.RcWord;
import dev.kobento.tap.vm.Trap;
import dev.kobento.tap.vm.Vm;

import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.io.PrintStream;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

// tapc: the TapForth toolchain (tools/tapc.cpp). A desktop tool: check and build use the
// desktop services (dev.kobento.tap.desktop), as tapc does.
//
//   tapc check  <tapdir> <shape.json>               compile + link against the manifest's caps
//   tapc build  <tapdir> <shape.json> -o out.tapf   write a portable image
//   tapc disasm <image.tapf>                        list the bytecode
//   tapc lower  <file.fs> <word> [in=expr ...]      a pure rc: word → RC expression (json2rc syntax)
//   tapc syscalls                                   the syscall table (name, capability, effect)
//   tapc limits                                     the Tap Limits: default and host ceiling
//   tapc conform [--bless|--print|--verbose] <case-dir>...   run conformance cases
//   tapc bench [--warmup N] [--reps N] <case-dir>...         time benchmark cases (bench/README.md)
//
// --verbose (Java only) also prints "pass <dir>" for each passing case.
public final class Tapc {
    private Tapc() {}

    // stdout and stderr take byte strings: what C++ would write.
    static final PrintStream OUT = System.out, ERR = System.err;
    static void out(String bytes) { byte[] b = Bytes.array(bytes); OUT.write(b, 0, b.length); }
    static void err(String bytes) { byte[] b = Bytes.array(bytes); ERR.write(b, 0, b.length); ERR.flush(); }

    static int usage() {
        err("usage: tapc check  <tapdir> <shape.json>\n"
            + "       tapc build  <tapdir> <shape.json> -o out.tapf\n"
            + "       tapc disasm <image.tapf>\n"
            + "       tapc lower  <file.fs> <word> [input=expr ...]\n"
            + "       tapc syscalls\n"
            + "       tapc limits\n"
            + "       tapc conform [--bless|--print] <case-dir>...\n"
            + "       tapc bench [--warmup N] [--reps N] <case-dir>...\n");
        return 2;
    }

    public static void main(String[] argv) {
        int rc = run(argv);
        OUT.flush();
        System.exit(rc);
    }

    public static int run(String[] argv) {
        String[] args = new String[argv.length];
        for (int i = 0; i < argv.length; i++) args[i] = Bytes.utf8(argv[i]);   // byte strings, as argv
        if (args.length < 1) return usage();
        String cmd = args[0];

        if (cmd.equals("syscalls")) {
            out("| syscall | capability | stack effect |\n|---|---|---|\n");
            for (Map.Entry<String, SysDef> e : Registry.defaultRegistry().all().entrySet())
                out("| `" + e.getKey() + "` | " + e.getValue().cap + " | `" + e.getValue().effect + "` |\n");
            return 0;
        }

        if (cmd.equals("limits")) {
            TapLimits d = new TapLimits(), c = TapLimits.hostCeiling();
            out("| limit | default | host ceiling |\n|---|---:|---:|\n");
            for (String n : TapLimits.names()) out("| `" + n + "` | " + d.get(n) + " | " + c.get(n) + " |\n");
            return 0;
        }

        if (cmd.equals("bench") && args.length >= 2) return bench(args);
        if (cmd.equals("conform") && args.length >= 2) return conform(args);

        if ((cmd.equals("check") || cmd.equals("build")) && args.length >= 3) {
            // check compiles and links against the manifest's caps, whatever this machine provides:
            // stand-in Google, System and Storage services (answering nothing) let a Tap needing a group
            // the desktop lacks (google.calendar, system.loc) be checked here too.
            Services services = TapRun.desktopServices();
            services.google = new FixtureGoogle();
            services.system = new FixtureSystem();
            services.media = new FixtureMedia();
            for (String fam : new String[] {"notify", "audio", "sensor", "speech", "xr"}) {
                FixtureKeyed k = new FixtureKeyed();
                k.family = fam;
                services.keyed.put(fam, k);
            }
            if (services.storage == null) services.storage = new MemoryStorage();
            TapHost host = new TapHost(changes -> { }, new HostOptions(), services);
            try {
                Tap t = loadOne(host, args[1], args[2]);
                if (t == null) return 1;
                out(t.manifest.tap + " " + t.manifest.version + " implements " + t.manifest.implements_ + ": "
                    + t.image.code.length + " bytes code, " + Integer.toUnsignedString(t.vm.here) + " bytes data, "
                    + t.image.strings.size() + " strings\n");
                StringBuilder im = new StringBuilder("imports (" + t.image.imports.size() + "):");
                for (String i : t.image.imports) im.append(' ').append(i);
                out(im + "\n");
                if (!t.image.rcWords.isEmpty()) {
                    StringBuilder rw = new StringBuilder("rc: words:");
                    for (RcWord r : t.image.rcWords) rw.append(' ').append(r.name);
                    out(rw + "\n");
                }
                if (cmd.equals("build")) {
                    String o = "";
                    for (int i = 3; i + 1 < args.length; i++) if (args[i].equals("-o")) o = args[i + 1];
                    if (o.isEmpty()) return usage();
                    String[] e = {""};
                    if (!t.image.save(Bytes.text(o), e)) { err(e[0] + "\n"); return 1; }
                    out("wrote " + o + "\n");
                }
                return 0;
            } finally {
                host.close();
            }
        }

        if (cmd.equals("disasm") && args.length >= 2) {
            Image img = new Image();
            String[] e = {""};
            if (!img.load(Bytes.text(args[1]), e)) { err(e[0] + "\n"); return 1; }
            StringBuilder s = new StringBuilder("imports:");
            for (String i : img.imports) s.append(' ').append(i);
            out(s + "\n");
            disasm(img);
            return 0;
        }

        if (cmd.equals("lower") && args.length >= 3) {
            String src = Bytes.readFile(args[1]);
            if (src == null) { err("cannot read " + args[1] + "\n"); return 1; }
            // A library of pure words compiles with no syscalls at all.
            Vm vm = new Vm();
            Image img = new Image();
            CompileHost ch = new CompileHost();
            ch.isSyscall = n -> false;
            try {
                Compiler c = new Compiler(vm, img, ch);
                c.compile(src);
                Map<String, String> b = new HashMap<>();
                for (int i = 3; i < args.length; i++) {
                    int eq = args[i].indexOf('=');
                    if (eq >= 0) b.put(args[i].substring(0, eq), args[i].substring(eq + 1));
                }
                out(Compiler.lower(img, args[2], b) + "\n");
            } catch (CompileError ce) {
                err(args[1] + ":" + ce.line + ": " + ce.msg + "\n");
                return 1;
            } catch (Trap tr) {
                err(args[1] + ": " + tr.msg + "\n");
                return 1;
            }
            return 0;
        }
        return usage();
    }

    static Tap loadOne(TapHost host, String dir, String shapePath) {
        Shape shape = new Shape();
        String[] e = {""};
        if (!shape.load(shapePath, e)) { err(e[0] + "\n"); return null; }
        if (!host.loadTap("t", dir, shape, null)) {
            for (String x : host.errors()) err("error: " + x + "\n");
            return null;
        }
        List<Tap> taps = host.taps();
        return taps.get(taps.size() - 1);
    }

    private static String pad(String s, int w) { StringBuilder b = new StringBuilder(s); while (b.length() < w) b.append(' '); return b.toString(); }
    private static String padLeft(String s, int w) { StringBuilder b = new StringBuilder(); for (int k = s.length(); k < w; k++) b.append(' '); return b.append(s).toString(); }

    static void disasm(Image img) {
        Map<Integer, String> names = new HashMap<>();
        for (Image.WordXt w : img.words) names.put(w.xt, w.name);
        byte[] code = img.code;
        for (int ip = 0; ip < code.length;) {
            if (names.containsKey(ip)) out("\n" + names.get(ip) + ":\n");
            int op = code[ip] & 0xFF;
            StringBuilder s = new StringBuilder("  " + padLeft(Integer.toString(ip), 5) + "  " + pad(Op.opName(op), 9));
            switch (op) {
                case Op.OP_LIT: s.append(' ').append(u32(code, ip + 1)); ip += 5; break;
                case Op.OP_FLIT: s.append(' ').append(Text.g(Float.intBitsToFloat(u32(code, ip + 1)), 6)); ip += 5; break;
                case Op.OP_CALL: {
                    int t = u32(code, ip + 1);
                    s.append(' ').append(Integer.toUnsignedString(t)).append("  (").append(names.getOrDefault(t, "?")).append(')');
                    ip += 5;
                    break;
                }
                case Op.OP_JMP: case Op.OP_JZ: case Op.OP_LOOP: case Op.OP_PLOOP:
                    s.append(" -> ").append(Integer.toUnsignedString(u32(code, ip + 1))); ip += 5; break;
                case Op.OP_SLIT: {
                    int k = u16(code, ip + 1);
                    s.append(" \"").append(k < img.strings.size() ? img.strings.get(k) : "?").append('"');
                    ip += 3;
                    break;
                }
                case Op.OP_SYS: {
                    int k = u16(code, ip + 1);
                    s.append(' ').append(k < img.imports.size() ? img.imports.get(k) : "?");
                    ip += 3;
                    break;
                }
                default: ip += 1;
            }
            out(s + "\n");
        }
    }

    private static int u32(byte[] c, int at) { return (c[at] & 0xFF) | (c[at + 1] & 0xFF) << 8 | (c[at + 2] & 0xFF) << 16 | (c[at + 3] & 0xFF) << 24; }
    private static int u16(byte[] c, int at) { return (c[at] & 0xFF) | (c[at + 1] & 0xFF) << 8; }

    static int conform(String[] args) {
        boolean bless = false, print = false, verbose = false;
        int failed = 0, passed = 0;
        for (int i = 1; i < args.length; i++) {
            String a = args[i];
            if (a.equals("--bless")) { bless = true; continue; }
            if (a.equals("--print")) { print = true; continue; }
            if (a.equals("--verbose")) { verbose = true; continue; }
            String dir = a;
            while (dir.length() > 1 && dir.endsWith("/")) dir = dir.substring(0, dir.length() - 1);
            int slash = dir.lastIndexOf('/');
            String shared = (slash < 0 ? dir : dir.substring(0, slash)) + "/../shape.json";
            String trace = Conform.runConformCase(dir, shared);
            if (print) { out(trace); continue; }
            if (bless) {
                try (OutputStream o = new FileOutputStream(Bytes.text(dir + "/expected.txt"))) {
                    o.write(Bytes.array(trace));
                } catch (IOException e) {
                    // as std::ofstream: silently
                }
                out("blessed " + dir + "\n");
                continue;
            }
            String expected = Bytes.readFile(dir + "/expected.txt");
            if (expected != null && expected.equals(trace)) {
                passed++;
                if (verbose) out("pass " + dir + "\n");
                continue;
            }
            failed++;
            out("FAIL " + dir + "\n--- expected\n" + (expected == null ? "" : expected) + "--- got\n" + trace);
        }
        if (!bless && !print) out("conformance: " + passed + " passed, " + failed + " failed\n");
        return failed != 0 ? 1 : 0;
    }

    static double median(double[] v) {
        double[] s = v.clone();
        java.util.Arrays.sort(s);
        int n = s.length;
        return n == 0 ? 0 : n % 2 == 1 ? s[n / 2] : (s[n / 2 - 1] + s[n / 2]) / 2;
    }

    // tapc bench, as tools/tapc.cpp: a cold run checked against expected.txt, `warmup` untimed
    // runs, then `reps` timed runs that must execute the same number of VM instructions.
    static int bench(String[] args) {
        int warmup = 5, reps = 15, failed = 0;
        for (int i = 1; i < args.length; i++) {
            String a = args[i];
            if (a.equals("--warmup") && i + 1 < args.length) { warmup = Integer.parseInt(args[++i]); continue; }
            if (a.equals("--reps") && i + 1 < args.length) { reps = Math.max(1, Integer.parseInt(args[++i])); continue; }
            String dir = a;
            while (dir.length() > 1 && dir.endsWith("/")) dir = dir.substring(0, dir.length() - 1);
            int slash = dir.lastIndexOf('/');
            String name = dir.substring(slash + 1);
            String shared = (slash < 0 ? dir : dir.substring(0, slash)) + "/../shape.json";
            Conform.Timing cold = new Conform.Timing();
            String trace = Conform.runConformCase(dir, shared, cold);
            String expected = Bytes.readFile(dir + "/expected.txt");
            if (expected == null || !expected.equals(trace)) {
                failed++;
                out("FAIL " + name + ": the trace differs from expected.txt (tapc conform " + dir + ")\n");
                continue;
            }
            for (int k = 0; k < warmup; k++) Conform.runConformCase(dir, shared);
            double[] load = new double[reps], run = new double[reps];
            boolean same = true;
            double runMin = Double.MAX_VALUE;
            for (int k = 0; k < reps; k++) {
                Conform.Timing t = new Conform.Timing();
                Conform.runConformCase(dir, shared, t);
                same = same && t.executed == cold.executed;
                load[k] = t.loadNs;
                run[k] = t.scriptNs;
                runMin = Math.min(runMin, t.scriptNs);
            }
            if (!same) {
                failed++;
                out("FAIL " + name + ": a timed run executed a different number of instructions\n");
                continue;
            }
            double runMed = median(run);
            out(String.format(java.util.Locale.ROOT,
                "bench %s executed=%d load_cold_us=%.1f run_cold_us=%.1f load_us=%.1f run_us=%.1f run_min_us=%.1f ns_per_op=%.2f%n",
                name, cold.executed, cold.loadNs / 1e3, cold.scriptNs / 1e3, median(load) / 1e3, runMed / 1e3,
                runMin / 1e3, cold.executed != 0 ? runMed / cold.executed : 0.0));
            OUT.flush();
        }
        return failed != 0 ? 1 : 0;
    }
}
