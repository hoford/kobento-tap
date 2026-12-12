package dev.kobento.tap.host;

import dev.kobento.tap.Bytes;
import dev.kobento.tap.json.Json;
import dev.kobento.tap.json.JsonValue;
import dev.kobento.tap.vm.CompileError;
import dev.kobento.tap.vm.Compiler;
import dev.kobento.tap.vm.Image;

import java.io.File;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

// The conformance runner (src/host/conform.h, conform.cpp): runs one case directory with
// deterministic services and returns its trace (a byte string). A case passes when the C++ and
// the Java runner both print exactly its expected.txt.
//
// A case directory holds:
//   tap.json, main.fs     the Tap (bound as instance "t")
//   shape.json            optional; else conformance/shape.json
//   fixtures.json         optional; services, clock, seed, canned replies (Fixtures),
//                         "ceiling": {limits}, "also": [{"instance", "dir"}] more Taps
//   script.txt            optional; else "tick". One command a line:
//                           tick                    run what is due
//                           advance <ms>            move the clock, then tick
//                           run <ms>                advance in 10 ms steps, ticking each
//                           action <url>            queue a document action (tap://t/...)
//                           visible 0|1
//                           lower <word> [in=expr]  lower an rc: word of Tap t
//                           image                   save and reload t's image; print its hash
//                           limits                  t's effective Tap Limits
//                           # comment
//   expected.txt          the trace both runners must print
public final class Conform {
    private Conform() {}

    // FNV-1a 32, for code and image hashes in traces.
    public static int fnv1a(byte[] data) {
        int h = 0x811C9DC5;   // 2166136261
        for (byte b : data) { h ^= b & 0xFF; h *= 16777619; }
        return h;
    }

    private static String hex(int v) { return String.format("%08x", v); }

    // Paths are byte strings (UTF-8 bytes); the file system takes Java text.
    private static String slurp(String p) { return Bytes.readFile(p); }

    // operator>> on an istringstream: whitespace-separated words.
    private static final class Words {
        final String s;
        int p = 0;
        Words(String s) { this.s = s; }
        String next() {
            while (p < s.length() && isWs(s.charAt(p))) p++;
            if (p >= s.length()) return null;
            int b = p;
            while (p < s.length() && !isWs(s.charAt(p))) p++;
            return s.substring(b, p);
        }
        static boolean isWs(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
    }

    // `ws >> double`: 0 when there is no number.
    private static double numberOf(String w) {
        if (w == null) return 0;
        int[] end = {0};
        double d = dev.kobento.tap.CLib.strtod(w, 0, end);
        return end[0] == 0 ? 0 : d;
    }

    /** Where a run spent its time (C++: ConformTiming in host/conform.h). */
    public static final class Timing {
        public double loadNs, scriptNs;
        public long executed;
    }

    public static String runConformCase(String dir, String defaultShape) { return runConformCase(dir, defaultShape, null); }

    public static String runConformCase(String dir, String defaultShape, Timing timing) {
        StringBuilder out = new StringBuilder();
        JsonValue fx = new JsonValue();
        String fxText = slurp(dir + "/fixtures.json");
        if (fxText != null && !Json.parse(fxText, fx)) return "fixtures.json: parse error\n";

        Shape shape = new Shape();
        String[] err = {""};
        String shapePath = new File(Bytes.text(dir + "/shape.json")).exists() ? dir + "/shape.json" : defaultShape;
        if (!shape.load(shapePath, err)) return "shape: " + err[0] + "\n";

        ManualClock[] clockRef = {null};
        Services services = Fixtures.fixtureServices(fx, clockRef);
        ManualClock clock = clockRef[0];
        HostOptions opt = new HostOptions();
        opt.ceiling.logPerSec = 10000;   // traces log a lot
        JsonValue c = fx.get("ceiling");
        if (c != null) {
            // Narrow the host's ceiling: a case names only the limits it tests.
            if (!opt.ceiling.read(c, err)) return "ceiling: " + err[0] + "\n";
        }
        opt.imperial = fx.num("imperial", 0) != 0;

        Sink sink = changes -> out.append(Sink.tapLines(changes));
        TapHost host = new TapHost(sink, opt, services);
        host.onEvent = e -> out.append(e.kind).append(' ').append(e.instance).append(' ').append(e.level).append(' ')
                               .append(e.text).append('\n');

        long t0 = System.nanoTime();
        loadOne(host, out, shape, dir, "t", dir);
        JsonValue also = fx.get("also");
        if (also != null && also.isArr())
            for (JsonValue a : also.a) loadOne(host, out, shape, dir, a.str("instance"), dir + "/" + a.str("dir"));

        long executedAtLoad = 0;
        for (Tap t : host.taps()) executedAtLoad += t.vm.executed;
        long t1 = System.nanoTime();
        String script = slurp(dir + "/script.txt");
        if (script == null) script = "tick\n";
        for (String line : TapHost.getlineSplit(script, '\n')) {
            int e = line.length();
            while (e > 0 && (line.charAt(e - 1) == '\r' || line.charAt(e - 1) == ' ')) e--;
            line = line.substring(0, e);
            if (line.isEmpty() || line.charAt(0) == '#') continue;
            Words ws = new Words(line);
            String cmd = ws.next();
            if (cmd == null) cmd = "";
            out.append("> ").append(line).append('\n');
            if (cmd.equals("tick")) host.tick();
            else if (cmd.equals("advance")) { double ms = numberOf(ws.next()); clock.ms += ms; host.tick(); }
            else if (cmd.equals("run")) {
                double ms = numberOf(ws.next());
                for (double done = 0; done < ms; done += 10) { clock.ms += 10; host.tick(); }
            } else if (cmd.equals("action")) {
                String url = ws.next();
                if (url == null) url = "";
                if (!host.action(url)) out.append("no tap for ").append(url).append('\n');
            } else if (cmd.equals("visible")) {
                String w = ws.next();
                int v = 0;
                if (w != null) { int[] n = {0}; Text.parseInt(w, n); v = n[0]; }
                host.setVisible(v != 0);
            } else if (cmd.equals("lower")) {
                String word = ws.next();
                if (word == null) word = "";
                Map<String, String> b = new HashMap<>();
                for (String kv; (kv = ws.next()) != null;) {
                    int eq = kv.indexOf('=');
                    if (eq >= 0) b.put(kv.substring(0, eq), kv.substring(eq + 1));
                }
                if (host.taps().isEmpty()) { out.append("no tap\n"); continue; }
                try {
                    String lowered = Compiler.lower(host.taps().get(0).image, word, b);
                    out.append("= ").append(lowered).append('\n');
                } catch (CompileError ce) {
                    out.append("lower error ").append(ce.msg).append('\n');
                }
            } else if (cmd.equals("limits")) {
                if (host.taps().isEmpty()) { out.append("no tap\n"); continue; }
                TapLimits l = host.taps().get(0).limits;
                out.append("limits");
                for (String n : TapLimits.names()) out.append(' ').append(n).append('=').append(l.get(n));
                out.append('\n');
            } else if (cmd.equals("image")) {
                if (host.taps().isEmpty()) { out.append("no tap\n"); continue; }
                Image img = host.taps().get(0).image;
                byte[] bytes = img.toBytes();
                Image back = new Image();
                String[] lerr = {""};
                boolean loaded = back.load(bytes, lerr);
                out.append("image bytes=").append(bytes.length).append(" fnv=").append(hex(fnv1a(bytes)))
                   .append(loaded && Arrays.equals(back.code, img.code) ? " reload ok" : " reload FAILED " + lerr[0]).append('\n');
            } else {
                out.append("unknown command\n");
            }
        }
        if (timing != null) {
            timing.loadNs = t1 - t0;
            timing.scriptNs = System.nanoTime() - t1;
            timing.executed = 0;
            for (Tap t : host.taps()) timing.executed += t.vm.executed;
            timing.executed -= executedAtLoad;
        }
        for (Tap t : host.taps())
            out.append("stats ").append(t.instance).append(" callbacks=").append(t.callbacks).append(" faults=")
               .append(t.faults).append(" throttled=").append(t.throttled).append(" logsDropped=")
               .append(t.logsDropped).append(" executed=").append(t.vm.executed).append(" handles=")
               .append(t.handles.live()).append(" heap=").append(t.handles.bytes())
               .append(t.disabled ? " disabled" : "").append('\n');
        host.close();
        return out.toString();
    }

    private static void loadOne(TapHost host, StringBuilder out, Shape shape, String dir, String inst, String tapDir) {
        int before = host.errors().size();
        if (host.loadTap(inst, tapDir, shape, null, "doc:conform")) {
            List<Tap> taps = host.taps();
            Tap t = taps.get(taps.size() - 1);
            out.append("load ").append(inst).append(" ok code=").append(t.image.code.length).append(" fnv=")
               .append(hex(fnv1a(t.image.code))).append(" data=").append(Integer.toUnsignedString(t.vm.here))
               .append(" strings=").append(t.image.strings.size()).append('\n');
        } else {
            for (int k = before; k < host.errors().size(); k++) {
                // Paths relative to the case, so the trace does not depend on where it ran.
                String e = host.errors().get(k);
                String prefix = dir + "/";
                for (int at; (at = e.indexOf(prefix)) >= 0;) e = e.substring(0, at) + e.substring(at + prefix.length());
                out.append("load error ").append(e).append('\n');
            }
        }
    }
}
