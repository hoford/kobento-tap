// kobento-tap tests: the VM, the compiler, lowering, images, and the host's capability and
// Shape checks. Run from the repository root (ctest does).
#include "host/tap_host.h"
#include "vm/tapforth.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

using namespace tapforth;
using namespace taphost;

static int failures = 0, passed = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (cond) passed++;                                                               \
        else { failures++; std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

// Compile `src` with no syscalls, then run word `w`. Returns the data stack.
struct Run {
    Vm vm;
    Image img;
    CompileHost ch;
    int32_t trap = 0;
    std::string error;
    explicit Run(const std::string& src, const std::string& w = "", Limits lim = {}) : vm(lim) {
        ch.isSyscall = [](const std::string&) { return false; };
        try {
            Compiler c(vm, img, ch);
            c.compile(src);
            if (!w.empty()) {
                uint32_t xt;
                if (!c.find(w, xt)) { error = "no word " + w; return; }
                vm.resetStacks();
                vm.fuel = lim.fuel;
                vm.execute(xt);
            }
        } catch (const Trap& t) {
            trap = t.code;
            error = t.msg;
        } catch (const CompileError& e) {
            error = e.msg;
        }
    }
    Cell top() { return vm.depth() ? vm.dataStack()[vm.depth() - 1] : -999999; }
};

static void testArithmetic() {
    CHECK(Run(": t 2 3 + 4 * ;", "t").top() == 20);
    CHECK(Run(": t 7 2 mod ;", "t").top() == 1);
    CHECK(Run(": t -7 abs 3 max ;", "t").top() == 7);
    CHECK(Run(": t 0x10 $10 + ;", "t").top() == 32);
    CHECK(Run(": t 1 2 swap - ;", "t").top() == 1);
    CHECK(Run(": t 1 2 3 rot ;", "t").top() == 1);
    CHECK(Run(": t 5 >r 1 r> + ;", "t").top() == 6);
}

static void testControlFlow() {
    CHECK(Run(": t 1 if 10 else 20 then ;", "t").top() == 10);
    CHECK(Run(": t 0 if 10 else 20 then ;", "t").top() == 20);
    CHECK(Run(": t 0 10 0 do i + loop ;", "t").top() == 45);
    CHECK(Run(": t 0 0 10 do i + -2 +loop ;", "t").top() == 30);   // 10 8 6 4 2 0
    CHECK(Run(": t 0 begin 1+ dup 5 = until ;", "t").top() == 5);
    CHECK(Run(": t 0 begin dup 3 < while 1+ repeat ;", "t").top() == 3);
    CHECK(Run(": fact dup 1 > if dup 1- recurse * then ; : t 5 fact ;", "t").top() == 120);
    CHECK(Run(": t 0 3 0 do 2 0 do 1+ loop loop ;", "t").top() == 6);
}

static void testMemoryAndDefinitions() {
    CHECK(Run("variable x : t 42 x ! x @ ;", "t").top() == 42);
    CHECK(Run("6 7 * constant k : t k ;", "t").top() == 42);
    CHECK(Run("create tbl 10 , 20 , 30 , : t tbl 2 cells + @ ;", "t").top() == 30);
    CHECK(Run("variable c : t 5 c ! 3 c +! c @ ;", "t").top() == 8);
}

static void testFloats() {
    Run r(": t 1.5e 2e f* f>s ;", "t");
    CHECK(r.top() == 3);
    CHECK(Run(": t 10 s>f 4e f/ 100e f* f>s ;", "t").top() == 250);
    CHECK(Run(": t 2e 3e f< ;", "t").top() == -1);
    CHECK(Run(": t 5e 0e 1e fclamp 10e f* f>s ;", "t").top() == 10);
    CHECK(Run(": t -1 1e 2e fifelse f>s ;", "t").top() == 1);
    CHECK(Run("fvariable v : t 2.5 v f! v f@ 2e f* f>s ;", "t").top() == 5);
}

static void testSandbox() {
    Limits small;
    small.fuel = 1000;
    Run spin(": t begin again ;", "t", small);
    CHECK(spin.trap == E_FUEL);
    CHECK(Run(": t 99999999 @ ;", "t").trap == E_ADDR);
    CHECK(Run(": t -4 @ ;", "t").trap == E_ADDR);
    CHECK(Run(": t 1 0 / ;", "t").trap == E_DIV0);
    CHECK(Run(": t drop ;", "t").trap == E_STACK);
    CHECK(Run(": t 12345 execute ;", "t").trap == E_XT);
    CHECK(Run(": t r> ;", "t").trap == E_RSTACK);
    Limits tiny;
    tiny.dstack = 8;
    CHECK(Run(": t 1 1 1 1 1 1 1 1 1 ;", "t", tiny).trap == E_STACK);
    // CATCH turns a fault into an ior; fuel is not catchable.
    CHECK(Run(": bad 1 0 / ; : t ['] bad catch ;", "t").top() == E_DIV0);
    CHECK(Run(": ok 7 ; : t ['] ok catch ;", "t").top() == 0);
    CHECK(Run(": t -5 throw ;", "t").trap == -5);
}

static void testCompileErrors() {
    CHECK(Run(": t nosuchword ;").error.find("unknown word") != std::string::npos);
    CHECK(Run(": t 1 if 2 ;").error.find("unbalanced") != std::string::npos);
    CHECK(Run(": t then ;").error.find("then without if") != std::string::npos);
    CHECK(Run("if").error.find("compile-only") != std::string::npos);
    // rc: words are checked for purity as they compile.
    CHECK(Run("rc: p ( F: a -- b ) 1 + ;").error.find("rc: word") != std::string::npos);
    CHECK(Run("rc: p ( F: a -- b ) dup ;").error.find("rc: word") != std::string::npos);
    CHECK(Run("rc: p ( F: a -- b ) 2e f* ;").error.empty());
}

static void testLowering() {
    Run r("rc: pct-of ( F: used total -- pct ) f/ 100e f* ;\n"
          "rc: sweep ( F: pct -- deg ) 0e 100e fclamp 2.7e f* ;\n"
          "rc: both ( F: u t -- deg ) pct-of sweep ;");
    CHECK(r.error.empty());
    std::string e = Compiler::lower(r.img, "pct-of", {{"used", "@mem.used"}, {"total", "@mem.total"}});
    CHECK(e == "((@mem.used / @mem.total) * 100.0)");
    std::string s = Compiler::lower(r.img, "both", {{"u", "@a"}, {"t", "@b"}});
    CHECK(s == "(min(max(((@a / @b) * 100.0), 0.0), 100.0) * 2.7)");
    // The same word, run in the VM, gives the value the expression describes.
    Run v("rc: pct-of ( F: used total -- pct ) f/ 100e f* ; : t 3e 4e pct-of f>s ;", "t");
    CHECK(v.top() == 75);
}

static void testImageRoundTrip() {
    Run r(": sq dup * ; : t 7 sq ; rc: half ( F: x -- y ) 0.5 f* ;");
    CHECK(r.error.empty());
    CHECK(r.img.save("/tmp/kobento-tap-test.tapf", nullptr));
    Image back;
    std::string err;
    CHECK(back.load("/tmp/kobento-tap-test.tapf", &err));
    CHECK(back.code == r.img.code);
    CHECK(back.words.size() == 3);
    CHECK(back.rcWords.size() == 1 && back.rcWords[0].inputs.size() == 1);
    Vm vm;
    vm.code = back.code;
    vm.isEntry = back.isEntry;
    uint32_t xt = 0;
    for (auto& [n, x] : back.words) if (n == "t") xt = x;
    vm.fuel = 1000;
    vm.execute(xt);
    CHECK(vm.depth() == 1 && vm.dataStack()[0] == 49);
    // A corrupted image is refused, not run.
    std::FILE* f = std::fopen("/tmp/kobento-tap-bad.tapf", "wb");
    std::fputs("TAPF\x00\x00\x01\x00garbage", f);
    std::fclose(f);
    CHECK(!back.load("/tmp/kobento-tap-bad.tapf", &err));
}

struct CaptureSink : Sink {
    std::vector<Change> all;
    void apply(const std::vector<Change>& c) override { all.insert(all.end(), c.begin(), c.end()); }
};

static void testHost() {
    Shape shape;
    std::string err;
    CHECK(shape.load("tests/fixtures/test.shape.json", err));
    {
        CaptureSink sink;
        TapHost host(sink);
        CHECK(host.loadTap("x", "tests/fixtures/good", shape, {}));
        // main emitted value=21*2 and label="hi", then committed.
        bool sawValue = false, sawLabel = false, sawOk = false, sawItem = false;
        for (auto& [n, v] : sink.all) {
            if (n == "x.value" && v.num() == 42) sawValue = true;
            if (n == "x.label" && v.text() == "hi") sawLabel = true;
            if (n == "x._ok" && v.num() == 1) sawOk = true;
            if (n == "x.items.1.v" && v.num() == 2.5) sawItem = true;
        }
        CHECK(sawValue && sawLabel && sawOk && sawItem);
        // Actions route by instance and name; arguments reach the Tap.
        sink.all.clear();
        CHECK(host.action("tap://x/bump?by=5"));
        CHECK(!host.action("tap://nobody/bump"));
        host.tick();
        bool bumped = false;
        for (auto& [n, v] : sink.all) if (n == "x.value" && v.num() == 47) bumped = true;
        CHECK(bumped);
        // Commits are deduplicated: an unchanged frame sends nothing.
        sink.all.clear();
        CHECK(host.action("tap://x/same"));
        host.tick();
        CHECK(sink.all.empty());
    }
    {
        CaptureSink sink;
        TapHost host(sink);
        CHECK(!host.loadTap("d", "tests/fixtures/denied", shape, {}));
        CHECK(!host.errors().empty() && host.errors()[0].find("needs capability \"net.http\"") != std::string::npos);
    }
    {
        CaptureSink sink;
        TapHost host(sink);
        CHECK(!host.loadTap("b", "tests/fixtures/badtype", shape, {}));
        CHECK(!host.errors().empty() && host.errors()[0].find("is a number") != std::string::npos);
    }
    {
        // A Tap that loops forever is stopped by fuel; the host reports it as stale data.
        CaptureSink sink;
        TapHost host(sink);
        CHECK(host.loadTap("s", "tests/fixtures/spin", shape, {}));
        bool sawFuel = false;
        for (auto& [n, v] : sink.all) if (n == "s._err" && v.text() == "fuel") sawFuel = true;
        CHECK(sawFuel);
        CHECK(host.taps()[0]->faults == 1);
    }
}

int main() {
    testArithmetic();
    testControlFlow();
    testMemoryAndDefinitions();
    testFloats();
    testSandbox();
    testCompileErrors();
    testLowering();
    testImageRoundTrip();
    testHost();
    std::fprintf(stderr, "%d passed, %d failed\n", passed, failures);
    return failures ? 1 : 0;
}
