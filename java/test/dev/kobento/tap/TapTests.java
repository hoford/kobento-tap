package dev.kobento.tap;

import dev.kobento.tap.host.Change;
import dev.kobento.tap.host.Shape;
import dev.kobento.tap.host.Sink;
import dev.kobento.tap.host.TapHost;
import dev.kobento.tap.host.Text;
import dev.kobento.tap.vm.CompileError;
import dev.kobento.tap.vm.CompileHost;
import dev.kobento.tap.vm.Compiler;
import dev.kobento.tap.vm.Image;
import dev.kobento.tap.vm.Limits;
import dev.kobento.tap.vm.Trap;
import dev.kobento.tap.vm.Vm;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

import static dev.kobento.tap.vm.Err.*;

// kobento-tap tests (tests/tap_tests.cpp, check for check): the VM, the compiler, lowering,
// images, and the host's capability and Shape checks; plus the printf-compatible formatting the
// two ports share. A plain main: run from the repository root.
public final class TapTests {
    private static int failures = 0, passed = 0;

    private static void CHECK(boolean cond, String what) {
        if (cond) passed++;
        else {
            failures++;
            StackTraceElement at = Thread.currentThread().getStackTrace()[2];
            System.err.println("FAIL TapTests.java:" + at.getLineNumber() + ": " + what);
        }
    }

    // Compile `src` with no syscalls, then run word `w`. Keeps the data stack.
    static final class Run {
        final Vm vm;
        final Image img = new Image();
        final CompileHost ch = new CompileHost();
        int trap = 0;
        String error = "";

        Run(String src) { this(src, "", new Limits()); }
        Run(String src, String w) { this(src, w, new Limits()); }
        Run(String src, String w, Limits lim) {
            vm = new Vm(lim);
            ch.isSyscall = n -> false;
            try {
                Compiler c = new Compiler(vm, img, ch);
                c.compile(src);
                if (!w.isEmpty()) {
                    Integer xt = c.find(w);
                    if (xt == null) { error = "no word " + w; return; }
                    vm.resetStacks();
                    vm.fuel = lim.fuel;
                    vm.execute(xt);
                }
            } catch (Trap t) {
                trap = t.code;
                error = t.msg;
            } catch (CompileError e) {
                error = e.msg;
            }
        }
        int top() { return vm.depth() != 0 ? vm.dataStackAt(vm.depth() - 1) : -999999; }
    }

    static void testArithmetic() {
        CHECK(new Run(": t 2 3 + 4 * ;", "t").top() == 20, "2 3 + 4 *");
        CHECK(new Run(": t 7 2 mod ;", "t").top() == 1, "mod");
        CHECK(new Run(": t -7 abs 3 max ;", "t").top() == 7, "abs max");
        CHECK(new Run(": t 0x10 $10 + ;", "t").top() == 32, "hex");
        CHECK(new Run(": t 1 2 swap - ;", "t").top() == 1, "swap");
        CHECK(new Run(": t 1 2 3 rot ;", "t").top() == 1, "rot");
        CHECK(new Run(": t 5 >r 1 r> + ;", "t").top() == 6, ">r r>");
    }

    static void testControlFlow() {
        CHECK(new Run(": t 1 if 10 else 20 then ;", "t").top() == 10, "if true");
        CHECK(new Run(": t 0 if 10 else 20 then ;", "t").top() == 20, "if false");
        CHECK(new Run(": t 0 10 0 do i + loop ;", "t").top() == 45, "do loop");
        CHECK(new Run(": t 0 0 10 do i + -2 +loop ;", "t").top() == 30, "+loop down");   // 10 8 6 4 2 0
        CHECK(new Run(": t 0 begin 1+ dup 5 = until ;", "t").top() == 5, "until");
        CHECK(new Run(": t 0 begin dup 3 < while 1+ repeat ;", "t").top() == 3, "while repeat");
        CHECK(new Run(": fact dup 1 > if dup 1- recurse * then ; : t 5 fact ;", "t").top() == 120, "recurse");
        CHECK(new Run(": t 0 3 0 do 2 0 do 1+ loop loop ;", "t").top() == 6, "nested loops");
    }

    static void testMemoryAndDefinitions() {
        CHECK(new Run("variable x : t 42 x ! x @ ;", "t").top() == 42, "variable");
        CHECK(new Run("6 7 * constant k : t k ;", "t").top() == 42, "constant");
        CHECK(new Run("create tbl 10 , 20 , 30 , : t tbl 2 cells + @ ;", "t").top() == 30, "create ,");
        CHECK(new Run("variable c : t 5 c ! 3 c +! c @ ;", "t").top() == 8, "+!");
    }

    static void testFloats() {
        Run r = new Run(": t 1.5e 2e f* f>s ;", "t");
        CHECK(r.top() == 3, "f*");
        CHECK(new Run(": t 10 s>f 4e f/ 100e f* f>s ;", "t").top() == 250, "f/");
        CHECK(new Run(": t 2e 3e f< ;", "t").top() == -1, "f<");
        CHECK(new Run(": t 5e 0e 1e fclamp 10e f* f>s ;", "t").top() == 10, "fclamp");
        CHECK(new Run(": t -1 1e 2e fifelse f>s ;", "t").top() == 1, "fifelse");
        CHECK(new Run("fvariable v : t 2.5 v f! v f@ 2e f* f>s ;", "t").top() == 5, "fvariable");
    }

    static void testSandbox() {
        Limits small = new Limits();
        small.fuel = 1000;
        Run spin = new Run(": t begin again ;", "t", small);
        CHECK(spin.trap == E_FUEL, "fuel");
        CHECK(new Run(": t 99999999 @ ;", "t").trap == E_ADDR, "addr high");
        CHECK(new Run(": t -4 @ ;", "t").trap == E_ADDR, "addr negative");
        CHECK(new Run(": t 1 0 / ;", "t").trap == E_DIV0, "div0");
        CHECK(new Run(": t drop ;", "t").trap == E_STACK, "underflow");
        CHECK(new Run(": t 12345 execute ;", "t").trap == E_XT, "bad xt");
        CHECK(new Run(": t r> ;", "t").trap == E_RSTACK, "r> without >r");
        Limits tiny = new Limits();
        tiny.dstack = 8;
        CHECK(new Run(": t 1 1 1 1 1 1 1 1 1 ;", "t", tiny).trap == E_STACK, "overflow");
        // CATCH turns a fault into an ior; fuel is not catchable.
        CHECK(new Run(": bad 1 0 / ; : t ['] bad catch ;", "t").top() == E_DIV0, "catch");
        CHECK(new Run(": ok 7 ; : t ['] ok catch ;", "t").top() == 0, "catch ok");
        CHECK(new Run(": t -5 throw ;", "t").trap == -5, "throw");
    }

    static void testCompileErrors() {
        CHECK(new Run(": t nosuchword ;").error.contains("unknown word"), "unknown word");
        CHECK(new Run(": t 1 if 2 ;").error.contains("unbalanced"), "unbalanced");
        CHECK(new Run(": t then ;").error.contains("then without if"), "then without if");
        CHECK(new Run("if").error.contains("compile-only"), "compile-only");
        // rc: words are checked for purity as they compile.
        CHECK(new Run("rc: p ( F: a -- b ) 1 + ;").error.contains("rc: word"), "rc: impure int");
        CHECK(new Run("rc: p ( F: a -- b ) dup ;").error.contains("rc: word"), "rc: impure dup");
        CHECK(new Run("rc: p ( F: a -- b ) 2e f* ;").error.isEmpty(), "rc: pure");
    }

    static Map<String, String> map(String... kv) {
        Map<String, String> m = new HashMap<>();
        for (int i = 0; i + 1 < kv.length; i += 2) m.put(kv[i], kv[i + 1]);
        return m;
    }

    static void testLowering() {
        Run r = new Run("rc: pct-of ( F: used total -- pct ) f/ 100e f* ;\n"
                      + "rc: sweep ( F: pct -- deg ) 0e 100e fclamp 2.7e f* ;\n"
                      + "rc: both ( F: u t -- deg ) pct-of sweep ;");
        CHECK(r.error.isEmpty(), "rc: library compiles");
        String e = Compiler.lower(r.img, "pct-of", map("used", "@mem.used", "total", "@mem.total"));
        CHECK(e.equals("((@mem.used / @mem.total) * 100.0)"), "lower pct-of");
        String s = Compiler.lower(r.img, "both", map("u", "@a", "t", "@b"));
        CHECK(s.equals("(min(max(((@a / @b) * 100.0), 0.0), 100.0) * 2.7)"), "lower both");
        // The same word, run in the VM, gives the value the expression describes.
        Run v = new Run("rc: pct-of ( F: used total -- pct ) f/ 100e f* ; : t 3e 4e pct-of f>s ;", "t");
        CHECK(v.top() == 75, "rc: word runs");
    }

    static void testImageRoundTrip() throws IOException {
        Run r = new Run(": sq dup * ; : t 7 sq ; rc: half ( F: x -- y ) 0.5 f* ;");
        CHECK(r.error.isEmpty(), "image source compiles");
        File good = File.createTempFile("kobento-tap-test", ".tapf");
        File bad = File.createTempFile("kobento-tap-bad", ".tapf");
        try {
            CHECK(r.img.save(good.getPath(), null), "save");
            Image back = new Image();
            String[] err = {""};
            CHECK(back.load(good.getPath(), err), "load");
            CHECK(java.util.Arrays.equals(back.code, r.img.code), "code round trip");
            CHECK(back.words.size() == 3, "words round trip");
            CHECK(back.rcWords.size() == 1 && back.rcWords.get(0).inputs.size() == 1, "rc words round trip");
            Vm vm = new Vm();
            vm.code.assign(back.code);
            vm.isEntry.assign(back.isEntry);
            int xt = 0;
            for (Image.WordXt w : back.words) if (w.name.equals("t")) xt = w.xt;
            vm.fuel = 1000;
            vm.execute(xt);
            CHECK(vm.depth() == 1 && vm.dataStackAt(0) == 49, "reloaded image runs");
            // A corrupted image is refused, not run.
            try (FileOutputStream f = new FileOutputStream(bad)) {
                f.write(Bytes.array("TAPF\u0000\u0000\u0001\u0000garbage"));
            }
            CHECK(!back.load(bad.getPath(), err), "corrupt image refused");
        } finally {
            good.delete();
            bad.delete();
        }
    }

    static final class CaptureSink implements Sink {
        final List<Change> all = new ArrayList<>();
        @Override public void apply(List<Change> c) { all.addAll(c); }
    }

    static void testHost() {
        Shape shape = new Shape();
        String[] err = {""};
        CHECK(shape.load("tests/fixtures/test.shape.json", err), "test shape loads");
        {
            CaptureSink sink = new CaptureSink();
            TapHost host = new TapHost(sink);
            CHECK(host.loadTap("x", "tests/fixtures/good", shape, null), "good loads");
            // main emitted value=21*2 and label="hi", then committed.
            boolean sawValue = false, sawLabel = false, sawOk = false, sawItem = false;
            for (Change c : sink.all) {
                if (c.name.equals("x.value") && c.value.num() == 42) sawValue = true;
                if (c.name.equals("x.label") && c.value.text().equals("hi")) sawLabel = true;
                if (c.name.equals("x._ok") && c.value.num() == 1) sawOk = true;
                if (c.name.equals("x.items.1.v") && c.value.num() == 2.5) sawItem = true;
            }
            CHECK(sawValue && sawLabel && sawOk && sawItem, "good emits every kind of field");
            // Actions route by instance and name; arguments reach the Tap.
            sink.all.clear();
            CHECK(host.action("tap://x/bump?by=5"), "action routes");
            CHECK(!host.action("tap://nobody/bump"), "unknown instance");
            host.tick();
            boolean bumped = false;
            for (Change c : sink.all) if (c.name.equals("x.value") && c.value.num() == 47) bumped = true;
            CHECK(bumped, "action argument");
            // Commits are deduplicated: an unchanged frame sends nothing.
            sink.all.clear();
            CHECK(host.action("tap://x/same"), "same routes");
            host.tick();
            CHECK(sink.all.isEmpty(), "dedupe");
            host.close();
        }
        {
            TapHost host = new TapHost(new CaptureSink());
            CHECK(!host.loadTap("d", "tests/fixtures/denied", shape, null), "denied refused");
            CHECK(!host.errors().isEmpty() && host.errors().get(0).contains("needs capability \"web.http\""), "denied message");
            host.close();
        }
        {
            TapHost host = new TapHost(new CaptureSink());
            CHECK(!host.loadTap("b", "tests/fixtures/badtype", shape, null), "badtype refused");
            CHECK(!host.errors().isEmpty() && host.errors().get(0).contains("is a number"), "badtype message");
            host.close();
        }
        {
            // A Tap that loops forever is stopped by fuel; the host reports it as stale data.
            CaptureSink sink = new CaptureSink();
            TapHost host = new TapHost(sink);
            host.onEvent = e -> { };
            CHECK(host.loadTap("s", "tests/fixtures/spin", shape, null), "spin loads");
            boolean sawFuel = false;
            for (Change c : sink.all) if (c.name.equals("s._err") && c.value.text().equals("fuel")) sawFuel = true;
            CHECK(sawFuel, "spin reports fuel");
            CHECK(host.taps().get(0).faults == 1, "spin faulted once");
            host.close();
        }
    }

    // printf parity, from C on macOS (snprintf "%.*g" / "%.*f").
    static void testText() {
        CHECK(Text.g(0.1 + 0.2, 17).equals("0.30000000000000004"), "%.17g");
        CHECK(Text.g(1e21, 6).equals("1e+21"), "%g exponent");
        CHECK(Text.g(0.0001, 6).equals("0.0001"), "%g -4");
        CHECK(Text.g(0.00001, 6).equals("1e-05"), "%g -5");
        CHECK(Text.g(123456789, 9).equals("123456789"), "%.9g");
        CHECK(Text.g(-0.0, 6).equals("-0"), "%g -0");
        CHECK(Text.g(Double.NaN, 6).equals("nan"), "nan");
        CHECK(Text.g(Double.NEGATIVE_INFINITY, 6).equals("-inf"), "-inf");
        CHECK(Text.g(999999.5, 6).equals("1e+06"), "%g rounds up an exponent");
        CHECK(Text.fixed(2.5, 0).equals("2"), "%.0f half even");
        CHECK(Text.fixed(3.5, 0).equals("4"), "%.0f half even up");
        CHECK(Text.fixed(2.675, 2).equals("2.67"), "%.2f binary value");
        CHECK(Text.fixed(-0.0001, 2).equals("-0.00"), "%.2f negative zero");
        CHECK(Text.fixed(1e22, 0).equals("10000000000000000000000"), "%.0f large");
        int[] n = {0};
        CHECK(Text.parseInt("  -2147483649x", n) && n[0] == Integer.MIN_VALUE, "parseInt saturates");
        double[] d = {0};
        CHECK(Text.parseFloat(" 1.5e3e", d) && d[0] == 1500, "parseFloat prefix");
        CHECK(!Text.parseFloat("e5", d), "parseFloat needs digits");
        Text.Civil c = Text.civil(1767225600L);
        CHECK(c.year == 2026 && c.month == 1 && c.day == 1 && c.weekday == 4, "civil");
    }

    public static void main(String[] args) throws Exception {
        testArithmetic();
        testControlFlow();
        testMemoryAndDefinitions();
        testFloats();
        testSandbox();
        testCompileErrors();
        testLowering();
        testImageRoundTrip();
        testHost();
        testText();
        System.err.println(passed + " passed, " + failures + " failed");
        System.exit(failures != 0 ? 1 : 0);
    }
}
