// The Taps in a RemoteCompose document, Java side (the C++ side is tests/rc_tests.cpp).
//
// The Java Tap host runs tests/rc/gauge and feeds its frames into tests/rc/gauge.rc, played by
// androidx's remote-core (the reference RemoteCompose implementation), through named-variable
// overrides. The document derives sweep, shape and trig from t.f and t.g with the Tap's rc:
// words lowered to RC expressions; the Tap sends what its VM computes with the same words.
// They must agree bit for bit (trig within 4 ulps).
//
//   java/rc-test.sh            (needs remote-core and jspecify jars; see the script)
package dev.kobento.tap.rc;

import androidx.compose.remote.core.CoreDocument;
import androidx.compose.remote.core.Operation;
import androidx.compose.remote.core.RemoteComposeBuffer;
import androidx.compose.remote.core.operations.NamedVariable;
import androidx.compose.remote.core.operations.layout.Container;

import dev.kobento.tap.host.Change;
import dev.kobento.tap.host.Fixtures;
import dev.kobento.tap.host.HostOptions;
import dev.kobento.tap.host.ManualClock;
import dev.kobento.tap.host.Shape;
import dev.kobento.tap.host.Sink;
import dev.kobento.tap.host.TapHost;
import dev.kobento.tap.host.Value;
import dev.kobento.tap.json.JsonValue;

import java.io.FileInputStream;
import java.io.InputStream;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

public final class RcTest {
    static int passed, failed;

    static void check(boolean ok, String what) {
        if (ok) passed++;
        else { failed++; System.err.println("FAIL: " + what); }
    }

    static void collect(List<Operation> ops, Map<String, NamedVariable> out) {
        for (Operation op : ops) {
            if (op instanceof NamedVariable) out.put(((NamedVariable) op).mVarName, (NamedVariable) op);
            if (op instanceof Container) collect(((Container) op).getList(), out);
        }
    }

    static int ulps(float a, float b) {
        int x = Float.floatToRawIntBits(a), y = Float.floatToRawIntBits(b);
        if ((x < 0) != (y < 0)) return a == b ? 0 : Integer.MAX_VALUE;
        return Math.abs(x - y);
    }

    public static void main(String[] args) throws Exception {
        String root = args.length > 0 ? args[0] : ".";
        CoreDocument doc = new CoreDocument();
        try (InputStream in = new FileInputStream(root + "/tests/rc/gauge.rc")) {
            doc.initFromBuffer(RemoteComposeBuffer.fromInputStream(in));
        }
        HeadlessContext ctx = new HeadlessContext();
        doc.initializeContext(ctx);

        Map<String, NamedVariable> vars = new HashMap<>();
        collect(doc.getOperations(), vars);
        for (String n : new String[] {"t.f", "t.g", "t.s", "sweep", "shape", "trig"})
            check(vars.containsKey(n), "the document declares " + n);

        Map<String, Value> last = new HashMap<>();
        Map<String, Integer> setCount = new HashMap<>();
        Sink sink = changes -> {
            for (Change c : changes) {
                last.put(c.name, c.value);
                NamedVariable nv = vars.get(c.name);
                if (nv == null) continue;
                setCount.merge(c.name, 1, Integer::sum);
                switch (nv.mVarType) {
                    case NamedVariable.STRING_TYPE: ctx.overrideText(nv.mVarId, c.value.text()); break;
                    case NamedVariable.FLOAT_TYPE: ctx.overrideFloat(nv.mVarId, (float) c.value.num()); break;
                    case NamedVariable.INT_TYPE: ctx.overrideInteger(nv.mVarId, (int) c.value.num()); break;
                    default: break;
                }
            }
        };

        Shape shape = new Shape();
        String[] err = {""};
        check(shape.load(root + "/tests/rc/gauge.shape.json", err), "shape: " + err[0]);
        ManualClock[] clock = new ManualClock[1];
        TapHost host = new TapHost(sink, new HostOptions(), Fixtures.fixtureServices(new JsonValue(), clock));
        host.onEvent = e -> { if (!e.kind.equals("log")) System.err.println(e.kind + " " + e.text); };
        check(host.loadTap("t", root + "/tests/rc/gauge", shape, new HashMap<>()),
              "the Tap loads: " + (host.errors().isEmpty() ? "" : host.errors().get(0)));

        float[][] inputs = {{37.5f, 12.25f}, {0, 0}, {-5, 2}, {100, 100}, {150, -3},
                            {99.99f, 0.001f}, {12345.6789f, 0.5f}, {1, -1}, {0.3f, 0.7f}};
        int worstTrig = 0;
        for (float[] in : inputs) {
            String url = "tap://t/set?f=" + gText(in[0]) + "&g=" + gText(in[1]);
            check(host.action(url), "action " + url);
            clock[0].ms += 1000;
            host.tick();
            ctx.updateOps();
            doc.applyDataOperations(ctx);

            float f = (float) last.get("t.f").num(), g = (float) last.get("t.g").num();
            check(f == in[0] && g == in[1], "the Tap echoed f=" + f + " g=" + g);
            check(ctx.getFloat(vars.get("t.f").mVarId) == in[0], "the document holds t.f=" + in[0]);
            check(last.get("t.s").text().equals(ctx.getText(vars.get("t.s").mVarId)),
                  "t.s reached the document: '" + ctx.getText(vars.get("t.s").mVarId) + "'");
            for (String w : new String[] {"sweep", "shape"}) {
                float vm = (float) last.get("t.vm_" + w).num();
                float rc = ctx.getFloat(vars.get(w).mVarId);
                check(ulps(vm, rc) == 0, w + "(" + in[0] + ", " + in[1] + "): VM " + vm + ", document " + rc);
            }
            float vm = (float) last.get("t.vm_trig").num(), rc = ctx.getFloat(vars.get("trig").mVarId);
            int u = ulps(vm, rc);
            worstTrig = Math.max(worstTrig, u);
            check(u <= 4, "trig(" + in[0] + ", " + in[1] + "): VM " + vm + ", document " + rc + " (" + u + " ulps)");
        }
        for (String n : new String[] {"t.f", "t.g", "t.s"}) check(setCount.getOrDefault(n, 0) > 0, n + " was set by the Tap");
        host.close();
        System.err.println("RcTest: " + passed + " passed, " + failed + " failed; trig differs by at most " + worstTrig + " ulps");
        System.exit(failed == 0 ? 0 : 1);
    }

    // %.9g of a float, as the C++ test writes the action URL.
    static String gText(float v) { return dev.kobento.tap.host.Text.g(v, 9); }
}
