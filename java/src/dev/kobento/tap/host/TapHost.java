package dev.kobento.tap.host;

import dev.kobento.tap.Bytes;
import dev.kobento.tap.json.JsonValue;
import dev.kobento.tap.vm.CompileError;
import dev.kobento.tap.vm.CompileHost;
import dev.kobento.tap.vm.Compiler;
import dev.kobento.tap.vm.Err;
import dev.kobento.tap.vm.Trap;
import dev.kobento.tap.vm.Vm;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Iterator;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import java.util.function.Consumer;

// The Tap host (src/host/tap_host.h, tap_host.cpp): loads Shapes, Tap manifests and a Bento,
// compiles/links each Tap's TapForth against the capabilities its manifest grants and the
// services this host provides, runs its callbacks (timers, actions, service completions) under
// its Tap Limits, and turns committed frames into named-variable updates for a Sink (the RC
// player, stdout tap lines, or a kobento-net device).
//
// Everything runs on one host thread (the one calling tick); service completions may arrive
// from any thread through complete().
public final class TapHost {
    private final Sink sink;
    private final HostOptions opt;
    private final Services services;
    private Rng rng;
    private final List<Tap> taps = new ArrayList<>();
    private final List<String> errors = new ArrayList<>();
    private final Map<String, String> lastSent = new TreeMap<>();   // dedupe: name → text

    private static final class Timer {
        final int id; final Tap tap; final int xt; final long interval; double next; final boolean repeat; int backoff = 1;
        Timer(int id, Tap tap, int xt, long interval, double next, boolean repeat) {
            this.id = id; this.tap = tap; this.xt = xt; this.interval = interval; this.next = next; this.repeat = repeat;
        }
    }
    private final List<Timer> timers = new ArrayList<>();
    private int nextTimer = 1;
    private ArrayDeque<Object[]> actions = new ArrayDeque<>();   // {Tap, String url}
    private boolean visible = true;

    private static final class Done {
        final Tap tap; final int xt; final Consumer<Vm> setup; final Runnable after;
        Done(Tap tap, int xt, Consumer<Vm> setup, Runnable after) { this.tap = tap; this.xt = xt; this.setup = setup; this.after = after; }
    }
    private final Object mu = new Object();
    private ArrayDeque<Done> done = new ArrayDeque<>();

    // Also printed to stderr unless set.
    public Consumer<HostEvent> onEvent;

    // Services default to: the real clock, HttpURLConnection web, the built-in compute. No
    // storage, Google or system readings unless given.
    public TapHost(Sink sink) { this(sink, new HostOptions()); }
    public TapHost(Sink sink, HostOptions opt) { this(sink, opt, defaultServices()); }

    public TapHost(Sink sink, HostOptions opt, Services services) {
        this.sink = sink;
        this.opt = opt;
        this.services = services.copy();
        if (this.services.clock == null) this.services.clock = new RealClock();
        int seed = this.services.seed != 0 ? this.services.seed : (int) (this.services.clock.epoch() * 2654435761L) | 1;
        rng = new Rng(seed);
    }

    public static Services defaultServices() {
        Services s = new Services();
        s.clock = new RealClock();
        s.web = new UrlWeb();
        s.compute = new BuiltinCompute();
        return s;
    }

    // Providers may call back from their own threads: stop them while the inbox still exists.
    public void close() {
        if (services.web instanceof AutoCloseable) {
            try { ((AutoCloseable) services.web).close(); } catch (Exception ignored) { }
        }
        services.web = null;
        services.google = null;
    }

    public List<String> errors() { return errors; }
    public List<Tap> taps() { return taps; }
    public HostOptions options() { return opt; }
    public Services services() { return services; }
    public Sink sink() { return sink; }
    public double nowMs() { return services.clock.nowMs(); }
    public int random() { return rng.next(); }

    public boolean provides(String g) {
        String s = Groups.serviceOf(g);
        if (s.equals("core")) return true;
        if (g.equals("web.json") || g.equals("compute.vec")) return true;   // pure, built in
        if (s.equals("web")) return services.web != null;
        if (s.equals("storage")) return services.storage != null;
        if (s.equals("compute")) return services.compute != null;
        if (s.equals("google")) return services.google != null && (g.equals("google.account") || services.google.provides(g));
        if (s.equals("system")) return services.system != null && services.system.provides(g);
        if (s.equals("media")) return services.media != null && services.media.provides(g);
        KeyedService k = services.keyed.get(s);
        if (k != null) return k.provides(g);
        return false;
    }

    private static final String[] LEVELS = {"debug", "info", "warn", "error"};

    void event(Tap t, String kind, int level, String text) {
        HostEvent e = new HostEvent(t.instance, kind, text, level);
        if (onEvent != null) { onEvent.accept(e); return; }
        if (level <= 0 && !opt.verbose) return;
        byte[] b = Bytes.array("[" + t.instance + " " + LEVELS[Math.max(0, Math.min(3, level))] + "] " + text + "\n");
        System.err.write(b, 0, b.length);
        System.err.flush();
    }

    public void log(Tap t, int level, String msg) {
        if (!t.logRate.allow(nowMs(), 1000, t.limits.logPerSec)) {
            t.logsDropped++;
            return;
        }
        event(t, "log", level, msg);
    }

    // Load every binding of a Bento. Returns false (with messages in errors()) if any Tap
    // failed to compile or link; the others still run.
    public boolean loadBento(Bento b) {
        boolean ok = true;
        for (Binding need : b.needs) {
            int at = need.shape.indexOf('@');
            String shapeId = at < 0 ? need.shape : need.shape.substring(0, at);
            Shape shape = new Shape();
            String[] err = {""};
            if (!shape.load(b.shapesDir + "/" + shapeId + ".json", err)) {
                errors.add(need.instance + ": " + err[0]);
                ok = false;
                continue;
            }
            if (!loadTap(need.instance, b.tapsDir + "/" + need.tap, shape, need.config, "doc:" + b.id)) ok = false;
        }
        return ok;
    }

    public boolean loadTap(String instance, String tapDir, Shape shape, Map<String, JsonValue> config) {
        return loadTap(instance, tapDir, shape, config, "doc:default");
    }

    // Load one Tap from its directory, bound as `instance`.
    public boolean loadTap(String instance, String tapDir, Shape shape, Map<String, JsonValue> config, String docScope) {
        Tap t = new Tap();
        t.host = this;
        t.instance = instance;
        t.docScope = docScope;
        t.shape = shape;
        String[] err = {""};
        if (!t.manifest.load(tapDir, err)) { errors.add(instance + ": " + err[0]); return false; }
        String want = shape.id + "@" + shape.version;
        String impl = t.manifest.implements_;
        int at = impl.indexOf('@');
        String implId = at < 0 ? impl : impl.substring(0, at);
        String implVer;
        if (at < 0) implVer = "";
        else {
            int dot = impl.indexOf('.', at);
            implVer = dot < 0 ? impl.substring(at + 1) : impl.substring(at + 1, Math.max(at + 1, dot));
        }
        if (!implId.equals(shape.id) || !implVer.equals(Integer.toString(shape.version))) {
            errors.add(instance + ": tap '" + t.manifest.tap + "' implements " + impl + ", binding needs " + want);
            return false;
        }
        // Every capability group must be one this host knows and provides: a Tap never runs
        // without the backend it declared.
        for (String g : t.manifest.caps.keySet()) {
            if (!Groups.knownGroup(g)) {
                errors.add(instance + ": unknown capability group \"" + g + "\"");
                return false;
            }
            if (!provides(g)) {
                errors.add(instance + ": needs service \"" + Groups.serviceOf(g) + "\" (" + g +
                           "), which this host does not provide");
                return false;
            }
        }
        t.limits = t.manifest.limits.capped(opt.ceiling);
        t.handles.maxLive = t.limits.handles;
        t.handles.maxBytes = t.limits.heapBytes;

        // Config: manifest defaults, overridden by the binding.
        for (Manifest.ConfigDef cd : t.manifest.config) t.config.put(cd.name, cd.def);
        if (config != null) t.config.putAll(config);

        t.vm = new Vm(t.limits.vmLimits());
        final Tap tp = t;
        t.vm.stringLiteral = k -> k < tp.image.strings.size() ? tp.str(tp.image.strings.get(k)) : 0;

        // What the compiler may use: the Shape's fields, lists and actions; the config; and the
        // host's constants (units, styles, methods).
        CompileHost ch = new CompileHost();
        Map<String, CompileHost.Const> cs = ch.constants;
        for (int k = 0; k < shape.fields.size(); k++) cs.put("#" + shape.fields.get(k).name, CompileHost.Const.ofInt(k));
        for (int li = 0; li < shape.lists.size(); li++) {
            ListDef l = shape.lists.get(li);
            cs.put("#" + l.name, CompileHost.Const.ofInt(li));
            cs.put("#" + l.name + ".cap", CompileHost.Const.ofInt(l.capacity));
            for (int fi = 0; fi < l.fields.size(); fi++)
                cs.put("#" + l.name + "." + l.fields.get(fi).name, CompileHost.Const.ofInt(Shape.itemFid(li, fi)));
        }
        for (int k = 0; k < shape.actions.size(); k++) cs.put("act:" + shape.actions.get(k), CompileHost.Const.ofInt(k));
        for (Map.Entry<String, JsonValue> e : t.config.entrySet()) {
            String name = e.getKey();
            JsonValue v = e.getValue();
            String type = "float";
            for (Manifest.ConfigDef cd : t.manifest.config) if (cd.name.equals(name)) type = cd.type;
            if (type.equals("string") || v.isStr()) cs.put("cfg:" + name, CompileHost.Const.ofStr(v.isStr() ? v.s : ""));
            else if (type.equals("int")) cs.put("cfg:" + name, CompileHost.Const.ofInt((int) v.n));   // saturates, as arm64 fcvtzs
            else cs.put("cfg:" + name, CompileHost.Const.ofFloat((float) v.n));
        }
        String[] units = {"none", "pct", "bytes", "Bps", "degC", "s", "kmh", "mm", "hPa", "mins"};
        for (int k = 0; k < units.length; k++) cs.put("u:" + units[k], CompileHost.Const.ofInt(k));
        ci(cs, "st:short", 0); ci(cs, "st:long", 1); ci(cs, "st:value", 2);
        ci(cs, "t:hm", 0); ci(cs, "t:hms", 1); ci(cs, "t:date", 2); ci(cs, "t:dow", 3); ci(cs, "t:rel", 4);
        ci(cs, "GET", 0); ci(cs, "POST", 1);
        ci(cs, "l:debug", 0); ci(cs, "l:info", 1); ci(cs, "l:warn", 2); ci(cs, "l:error", 3);
        ci(cs, "sort:cpu", 0); ci(cs, "sort:mem", 1);

        Registry reg = Registry.defaultRegistry();
        ch.isSyscall = n -> reg.find(n) != null;
        ch.link = (n, fn, e) -> {
            SysDef d = reg.find(n);
            if (d == null) { e[0] = "unknown syscall '" + n + "'"; return false; }
            if (!tp.manifest.grants(d.cap)) {
                e[0] = "'" + n + "' needs capability \"" + d.cap + "\", which " + tp.manifest.tap + "/tap.json does not grant";
                return false;
            }
            SysDef.Fn impl2 = d.fn;
            fn[0] = vm -> impl2.call(tp, vm);
            return true;
        };
        ch.checkLiteralArg = (sys, lit, e) -> {
            Value.Type wantT;
            if (sys.equals("f>field") || sys.equals("f>item")) wantT = Value.Type.Float;
            else if (sys.equals("n>field") || sys.equals("n>item")) wantT = Value.Type.Int;
            else if (sys.equals("s>field") || sys.equals("s>item")) wantT = Value.Type.Str;
            else return true;
            int[] li = {-1};
            FieldDef f = tp.field(lit, li);
            if (f == null) { e[0] = sys + ": no field with id " + lit; return false; }
            boolean item = sys.contains("item");
            if (item != (li[0] >= 0)) {
                e[0] = sys + ": '" + f.name + "' is " + (li[0] >= 0 ? "a list item field" : "not a list item field");
                return false;
            }
            boolean numeric = wantT != Value.Type.Str, fieldNumeric = f.type != Value.Type.Str;
            if (numeric != fieldNumeric) {
                e[0] = sys + ": field '" + f.name + "' is " + (fieldNumeric ? "a number" : "a string") +
                       " in " + tp.shape.id + "@" + tp.shape.version;
                return false;
            }
            return true;
        };

        String srcPath = tapDir + "/" + t.manifest.source;
        String source = Bytes.readFile(srcPath);
        if (source == null) { errors.add(instance + ": cannot read " + srcPath); return false; }
        try {
            Compiler comp = new Compiler(t.vm, t.image, ch);
            comp.compile(source);
            t.handles.endFrame();
            Integer mainXt = comp.find("main");
            if (mainXt == null) {
                errors.add(instance + ": " + srcPath + " defines no 'main'");
                return false;
            }
            taps.add(t);
            event(t, "log", 1, "loaded " + t.manifest.tap + " " + t.manifest.version + " as " + want + " (" +
                      t.image.code.length + " bytes code, " + Integer.toUnsignedString(t.vm.here) +
                      " bytes data, " + t.image.imports.size() + " syscalls)");
            budgetLeft(t);
            invoke(t, mainXt);
        } catch (CompileError e) {
            errors.add(instance + ": " + srcPath + ":" + e.line + ": " + e.msg);
            return false;
        } catch (Trap e) {
            errors.add(instance + ": " + srcPath + ": top-level code faulted: " + e.msg);
            return false;
        }
        return true;
    }

    private static void ci(Map<String, CompileHost.Const> cs, String n, int v) { cs.put(n, CompileHost.Const.ofInt(v)); }

    // false: the Tap has spent this second's fuel
    boolean budgetLeft(Tap t) {
        double window = Math.floor(nowMs() / 1000.0) * 1000.0;
        if (window != t.fuelWindow) {
            t.fuelWindow = window;
            t.fuelUsed = 0;
        }
        return t.fuelUsed < t.limits.fuelPerSec;
    }

    public void invoke(Tap t, int xt) { invoke(t, xt, null); }

    // Run a callback with arguments already pushed by `setup`.
    public void invoke(Tap t, int xt, Consumer<Vm> setup) {
        if (t.disabled) return;
        Vm vm = t.vm;
        vm.resetStacks();
        vm.fuel = t.limits.fuel;
        try {
            if (setup != null) setup.accept(vm);
            vm.execute(xt);
            if (vm.depth() != 0 && opt.verbose)
                log(t, 2, "callback left " + vm.depth() + " cells on the stack");
        } catch (Trap e) {
            t.fuelUsed += t.limits.fuel - vm.fuel;
            vm.fuel = 0;
            t.callbacks++;
            t.handles.endFrame();
            fault(t, e.msg, e.code);
            return;
        } catch (RuntimeException e) {   // std::exception
            t.fuelUsed += t.limits.fuel - vm.fuel;
            t.callbacks++;
            t.handles.endFrame();
            fault(t, String.valueOf(e.getMessage()), Err.E_BADOP);
            return;
        }
        t.fuelUsed += t.limits.fuel - vm.fuel;
        t.callbacks++;
        t.handles.endFrame();
    }

    public void fault(Tap t, String why, int code) {
        t.faults++;
        t.lastError = why;
        event(t, "fault", 3, "fault (" + Err.errName(code) + "): " + why);
        // The values stay as they were; the status says why they may be stale.
        t.pending.clear();
        t.frameErr = true;
        t.frameErrText = Err.errName(code);
        t.lastCommitMs = -1e18;
        t.commit();
        if (code == Err.E_FUEL)
            for (Timer tm : timers)
                if (tm.tap == t) tm.backoff = Math.min(tm.backoff * 2, 8);
        if (t.faults >= t.limits.faults) {
            t.disabled = true;
            event(t, "disabled", 3, "disabled after " + t.faults + " faults");
            return;
        }
        if (t.errorXt >= 0 && code != Err.E_FUEL) {
            int xt = t.errorXt;
            t.errorXt = -1;   // an error in the error handler must not loop
            invoke(t, xt, vm -> vm.push(code));
            t.errorXt = xt;
        }
    }

    void publish(Tap t, List<Change> frame) {
        List<Change> changed = new ArrayList<>();
        for (Change c : frame) {
            String text = c.value.text();
            String prev = lastSent.get(c.name);
            if (prev != null && prev.equals(text)) continue;
            lastSent.put(c.name, text);
            changed.add(c);
        }
        if (!changed.isEmpty()) sink.apply(changed);
    }

    // ── Timers ──
    public int addTimer(Tap t, int xt, long ms, boolean repeat) {
        if (ms < t.limits.minIntervalMs) ms = t.limits.minIntervalMs;
        long count = 0;
        for (Timer tm : timers) if (tm.tap == t) count++;
        if (count >= t.limits.timers) throw new Trap(Err.E_BUSY, "too many timers");
        int id = nextTimer++;
        timers.add(new Timer(id, t, xt, ms, nowMs() + (double) ms, repeat));
        return id;
    }

    public void cancelTimer(Tap t, int id) {
        // A Tap can cancel only its own timers.
        timers.removeIf(x -> x.id == id && x.tap == t);
    }

    // Service completions, from any thread: run `xt` as a callback of `t` on the next tick.
    public void complete(Tap t, int xt, Consumer<Vm> setup, Runnable after) {
        synchronized (mu) {
            done.addLast(new Done(t, xt, setup, after));
        }
    }

    // Run everything due: completions, timers, queued actions. Call often (each frame).
    public void tick() {
        // 1. Actions from the document first: they are what the user is waiting on. A Tap over
        //    its fuel for this second keeps its actions queued, in order, for the next second.
        ArrayDeque<Object[]> later = new ArrayDeque<>();
        while (!actions.isEmpty()) {
            Object[] a = actions.pollFirst();
            Tap tap = (Tap) a[0];
            String url = (String) a[1];
            if (!budgetLeft(tap)) { later.addLast(a); continue; }
            int q = url.indexOf('?');
            String name = q < 0 ? url : url.substring(0, q);
            tap.actionArgs.clear();
            if (q >= 0) {
                for (String kv : getlineSplit(url.substring(q + 1), '&')) {
                    int eq = kv.indexOf('=');
                    tap.actionArgs.put(formDecode(eq < 0 ? kv : kv.substring(0, eq)), eq < 0 ? "" : formDecode(kv.substring(eq + 1)));
                }
            }
            for (int k = 0; k < tap.shape.actions.size(); k++) {
                if (!tap.shape.actions.get(k).equals(name)) continue;
                Integer xt = tap.actionXt.get(k);
                if (xt != null) invoke(tap, xt);
            }
            tap.actionArgs.clear();
        }
        actions = later;

        // 2. Service completions (HTTP, Google), in arrival order.
        ArrayDeque<Done> ds;
        synchronized (mu) {
            ds = done;
            done = new ArrayDeque<>();
        }
        ArrayDeque<Done> held = new ArrayDeque<>();
        for (Done d : ds) {
            if (!budgetLeft(d.tap)) { held.addLast(d); continue; }
            if (d.after != null) d.after.run();
            invoke(d.tap, d.xt, d.setup);
        }
        if (!held.isEmpty()) {
            synchronized (mu) {
                for (Iterator<Done> it = held.descendingIterator(); it.hasNext();) done.addFirst(it.next());
            }
        }

        // 3. Timers. Callbacks may add or cancel timers, so run from a snapshot of due ids. A
        //    Tap over its fuel for this second has its due timers moved to the next second.
        double now = nowMs();
        List<Integer> due = new ArrayList<>();
        for (Timer tm : timers) if (tm.next <= now) due.add(tm.id);
        for (int id : due) {
            int idx = -1;
            for (int k = 0; k < timers.size(); k++) if (timers.get(k).id == id) { idx = k; break; }
            if (idx < 0) continue;
            Timer it = timers.get(idx);
            if (!budgetLeft(it.tap)) {
                it.next = Math.floor(now / 1000.0) * 1000.0 + 1000.0;
                it.tap.throttled++;
                event(it.tap, "throttle", 2, "fuelPerSec spent: timer moved to the next second");
                continue;
            }
            if (it.repeat) it.next = now + (double) (it.interval * it.backoff);
            else timers.remove(idx);
            invoke(it.tap, it.xt);
        }

        // 4. Commits held back by max_hz.
        for (Tap t : taps)
            if (t.commitDue >= 0 && nowMs() >= t.commitDue) t.commit();
    }

    // std::getline(stream, item, sep) over `s`: no item for an empty string or after a final separator.
    // An action argument's key or value, form-decoded: "+" is a space and "%XX" the byte XX (so
    // UTF-8 text arrives as its bytes, the runtime's string form). A "%" not followed by two hex
    // digits stays as it is.
    static String formDecode(String s) {
        if (s.indexOf('%') < 0 && s.indexOf('+') < 0) return s;
        StringBuilder b = new StringBuilder(s.length());
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c == '+') {
                b.append(' ');
            } else if (c == '%' && i + 2 < s.length() && hex(s.charAt(i + 1)) >= 0 && hex(s.charAt(i + 2)) >= 0) {
                b.append((char) (hex(s.charAt(i + 1)) * 16 + hex(s.charAt(i + 2))));
                i += 2;
            } else {
                b.append(c);
            }
        }
        return b.toString();
    }

    private static int hex(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    static List<String> getlineSplit(String s, char sep) {
        List<String> out = new ArrayList<>();
        int p = 0;
        while (p < s.length()) {
            int e = s.indexOf(sep, p);
            if (e < 0) { out.add(s.substring(p)); break; }
            out.add(s.substring(p, e));
            p = e + 1;
        }
        return out;
    }

    // Route a document action: "tap://<instance>/<action>?k=v&k2=v2". True if it matched.
    public boolean action(String url) {
        String scheme = "tap://";
        if (!url.startsWith(scheme)) return false;
        String rest = url.substring(scheme.length());
        int slash = rest.indexOf('/');
        if (slash < 0) return false;
        String inst = rest.substring(0, slash);
        for (Tap t : taps) {
            if (!t.instance.equals(inst)) continue;
            actions.addLast(new Object[] {t, rest.substring(slash + 1)});
            return true;
        }
        return false;
    }

    public void setVisible(boolean v) {
        if (v == visible) return;
        visible = v;
        for (Tap t : taps)
            if (t.visibleXt >= 0) invoke(t, t.visibleXt, vm -> vm.push(v ? -1 : 0));
    }

    public List<Tap> tapsView() { return Collections.unmodifiableList(taps); }
}
