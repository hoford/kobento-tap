package dev.kobento.tap.host;

import dev.kobento.tap.json.JsonValue;
import dev.kobento.tap.vm.Err;
import dev.kobento.tap.vm.Image;
import dev.kobento.tap.vm.Trap;
import dev.kobento.tap.vm.Vm;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

// ── Taps ──
public final class Tap {
    public TapHost host;
    public String instance = "";     // binding name, the prefix of every field it emits
    public String docScope = "";     // "doc:<bento>": storage shared by the Bento's Taps
    public Manifest manifest = new Manifest();
    public TapLimits limits = new TapLimits();   // effective: the manifest's, capped by the host
    public Shape shape = new Shape();
    public final Map<String, JsonValue> config = new TreeMap<>();
    public Image image = new Image();
    public Vm vm;
    public final Handles handles = new Handles();

    // The open frame.
    public final TreeMap<String, Value> pending = new TreeMap<>();
    public boolean frameErr = false;
    public String frameErrText = "";
    public double lastCommitMs = -1e18;
    public double commitDue = -1;    // a commit held back by the Shape's max_hz

    // Handlers.
    public final TreeMap<Integer, Integer> actionXt = new TreeMap<>();   // action id → xt
    public int errorXt = -1, visibleXt = -1;
    public final TreeMap<String, String> actionArgs = new TreeMap<>();   // during an action callback

    // Stats and health.
    public long callbacks = 0, faults = 0, throttled = 0, logsDropped = 0;
    public int httpInflight = 0, googleInflight = 0;
    public boolean disabled = false;
    public String lastError = "";

    // Limits bookkeeping.
    public double fuelWindow = -1;   // start of the current 1 s window
    public long fuelUsed = 0;        // in that window
    public final Rate httpRate = new Rate(), googleRate = new Rate(), writeRate = new Rate(), logRate = new Rate();

    // Sampler state the system syscalls keep per Tap (CPU ticks, net counters...).
    public final Map<String, Object> state = new HashMap<>();

    // The field def for `fid`; listIndex[0] = the list (-1 for a scalar field). Null if none.
    public FieldDef field(int fid, int[] listIndex) {
        if (fid >= 0 && fid < shape.fields.size()) {
            if (listIndex != null) listIndex[0] = -1;
            return shape.fields.get(fid);
        }
        int li = fid / 0x100 - 1, fi = fid % 0x100;
        if (fid >= 0x100 && li < shape.lists.size() && fi < shape.lists.get(li).fields.size()) {
            if (listIndex != null) listIndex[0] = li;
            return shape.lists.get(li).fields.get(fi);
        }
        return null;
    }

    // index -1 for scalar fields
    public void emit(int fid, int index, Value v) {
        int[] li = {-1};
        FieldDef f = field(fid, li);
        if (f == null) throw new Trap(Err.E_RANGE, "no field id " + fid);
        String name;
        if (li[0] < 0) {
            if (index >= 0) throw new Trap(Err.E_TYPE, "field '" + f.name + "' is not a list item");
            name = instance + "." + f.name;
        } else {
            ListDef l = shape.lists.get(li[0]);
            if (index < 0 || index >= l.capacity)
                throw new Trap(Err.E_RANGE, "list '" + l.name + "' index " + index + " outside capacity " + l.capacity);
            name = instance + "." + l.name + "." + index + "." + f.name;
        }
        // Numbers convert between int and float; a number into a string field is formatted; a
        // string into a number field is a type error (the Shape is the contract).
        if (f.type == Value.Type.Str && v.t != Value.Type.Str) v = Value.S(v.text());
        else if (f.type != Value.Type.Str && v.t == Value.Type.Str)
            throw new Trap(Err.E_TYPE, "field '" + f.name + "' is a number, got a string");
        else if (f.type == Value.Type.Int && v.t == Value.Type.Float) v = Value.I(llround(v.f));
        else if (f.type == Value.Type.Float && v.t == Value.Type.Int) v = Value.F((double) v.i);
        pending.put(name, v);
    }

    // std::llround: half away from zero.
    static long llround(double x) {
        if (Double.isNaN(x)) return 0;
        double ax = Math.abs(x);
        if (ax >= 4503599627370496.0) return (long) x;   // 2^52: already an integer
        double r = Math.floor(ax);
        if (ax - r >= 0.5) r += 1.0;
        return (long) Math.copySign(r, x);
    }

    public void commit() {
        double now = host.nowMs();
        if (shape.maxHz > 0) {
            double minGap = 1000.0 / shape.maxHz;
            if (now - lastCommitMs < minGap) {   // too soon: hold the frame, the host commits it later
                commitDue = lastCommitMs + minGap;
                return;
            }
        }
        commitDue = -1;
        lastCommitMs = now;
        List<Change> frame = new ArrayList<>();
        for (Map.Entry<String, Value> e : pending.entrySet()) frame.add(new Change(e.getKey(), e.getValue()));
        pending.clear();
        frame.add(new Change(instance + "._ok", Value.I(frameErr ? 0 : 1)));
        frame.add(new Change(instance + "._err", Value.S(frameErr ? frameErrText : "")));
        frame.add(new Change(instance + "._ts", Value.I(host.services().clock.epoch())));
        frameErr = false;
        frameErrText = "";
        host.publish(this, frame);
    }

    // A string handle; E_NOMEM over strBytes.
    public int str(String s) {
        if ((long) s.length() > limits.strBytes)
            throw new Trap(Err.E_NOMEM, "string of " + s.length() + " bytes is over strBytes");
        HandleEntry e = new HandleEntry();
        e.type = HandleEntry.H_STR;
        e.s = s;
        e.bytes = s.length();
        return handles.make(e);
    }

    public String strOf(int h) { return handles.get(h, HandleEntry.H_STR).s; }

    // Spend `units` of this callback's fuel on a syscall's work: E_FUEL when there is not enough.
    public void charge(long units) {
        if (units <= 0) return;
        if (units > vm.fuel) {
            vm.fuel = 0;
            throw new Trap(Err.E_FUEL, "out of fuel");
        }
        vm.fuel -= units;
    }

    public String scope() { return "tap:" + instance; }
}
