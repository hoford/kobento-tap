// The Taps in a RemoteCompose document (C++ side; the Java side is java/.../RcTest.java).
//
// tests/rc/gauge.rc (tests/rc/make_doc.py) declares t.f, t.g and t.s, and three floats derived
// in the document from the rc-gauge Tap's rc: words, lowered to RC expressions over @t.f and
// @t.g. The Tap (tests/rc/gauge) sends f and g and what its VM computes from them with the same
// words. This test plays the document in rccore (kobento-libs), feeds it the Tap's frames
// through named-variable overrides, as the player does, and checks:
//   - every named variable the document declares under t. is set by the Tap;
//   - the document's derived values equal the VM's, bit for bit (sweep, shape), and trig
//     within a reported number of float ulps (RC evaluates sin/pow its own way).
//
//   tap_rc_test <repo root>
#include "host/fixtures.h"
#include "host/tap_host.h"

#include "rccore/CoreDocument.h"
#include "rccore/RemoteContext.h"
#include "rccore/WireBuffer.h"
#include "rccore/operations/DrawOperations.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace taphost;

static int failures = 0, passed = 0;
#define CHECK(cond, ...)                                                           \
    do {                                                                           \
        if (cond) passed++;                                                        \
        else { failures++; std::fprintf(stderr, "FAIL: "); std::fprintf(stderr, __VA_ARGS__); std::fprintf(stderr, "\n"); } \
    } while (0)

static void collect(const std::vector<std::unique_ptr<rccore::Operation>>& ops,
                    std::map<std::string, const rccore::NamedVariable*>& out) {
    for (const auto& op : ops) {
        if (auto* nv = dynamic_cast<rccore::NamedVariable*>(op.get())) out[nv->varName] = nv;
        if (!op->mChildren.empty()) collect(op->mChildren, out);
    }
}

static int32_t ulps(float a, float b) {
    int32_t x, y;
    std::memcpy(&x, &a, 4);
    std::memcpy(&y, &b, 4);
    if ((x < 0) != (y < 0)) return a == b ? 0 : INT32_MAX;
    return std::abs(x - y);
}

// Applies frames to the document as the player does: sticky overrides of named variables.
struct DocSink : Sink {
    rccore::RemoteContext* ctx;
    std::map<std::string, const rccore::NamedVariable*> vars;
    std::map<std::string, Value> last;   // everything the Tap sent
    std::map<std::string, int> setCount;
    void apply(const std::vector<Change>& changes) override {
        for (auto& [name, v] : changes) {
            last[name] = v;
            auto it = vars.find(name);
            if (it == vars.end()) continue;
            setCount[name]++;
            switch (it->second->varType) {
                case 0: ctx->overrideText(it->second->varId, v.text()); break;
                case 1: ctx->overrideFloat(it->second->varId, (float) v.num()); break;
                case 4: ctx->overrideInteger(it->second->varId, (int) v.num()); break;
            }
        }
    }
};

int main(int argc, char** argv) {
    std::string root = argc > 1 ? argv[1] : ".";
    std::ifstream in(root + "/tests/rc/gauge.rc", std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(!bytes.empty(), "read tests/rc/gauge.rc");
    if (bytes.empty()) return 1;

    rccore::WireBuffer buffer(bytes.data(), bytes.size());
    rccore::CoreDocument doc;
    CHECK(doc.initFromBuffer(buffer), "the document parses");
    rccore::RemoteContext ctx;
    ctx.setDocument(&doc);
    ctx.mWidth = 320;
    ctx.mHeight = 120;
    doc.registerListeners(ctx);
    doc.applyDataOperations(ctx, -2);

    DocSink sink;
    sink.ctx = &ctx;
    collect(doc.getOperations(), sink.vars);
    for (const char* n : {"t.f", "t.g", "t.s", "sweep", "shape", "trig"})
        CHECK(sink.vars.count(n), "the document declares %s", n);

    Shape shape;
    std::string err;
    CHECK(shape.load(root + "/tests/rc/gauge.shape.json", err), "shape: %s", err.c_str());
    std::shared_ptr<ManualClock> clock;
    TapHost host(sink, HostOptions{}, fixtureServices(tj::Value(), clock));
    host.onEvent = [](const HostEvent& e) { if (e.kind != "log") std::fprintf(stderr, "%s %s\n", e.kind.c_str(), e.text.c_str()); };
    CHECK(host.loadTap("t", root + "/tests/rc/gauge", shape, {}), "the Tap loads: %s",
          host.errors().empty() ? "" : host.errors()[0].c_str());

    // Inputs: ordinary values, the clamp's edges, a negative, a tiny and a large one.
    const float inputs[][2] = {{37.5f, 12.25f}, {0, 0}, {-5, 2}, {100, 100}, {150, -3},
                               {99.99f, 0.001f}, {12345.6789f, 0.5f}, {1, -1}, {0.3f, 0.7f}};
    int worstTrig = 0;
    for (auto& in : inputs) {
        char url[128];
        snprintf(url, sizeof url, "tap://t/set?f=%.9g&g=%.9g", in[0], in[1]);
        CHECK(host.action(url), "action %s", url);
        clock->ms += 1000;
        host.tick();
        doc.applyDataOperations(ctx, -2);

        float f = (float) sink.last["t.f"].num(), g = (float) sink.last["t.g"].num();
        CHECK(f == in[0] && g == in[1], "the Tap echoed f=%g g=%g", f, g);
        CHECK(ctx.getFloat(sink.vars["t.f"]->varId) == in[0], "the document holds t.f=%g", in[0]);
        CHECK(ctx.getText(sink.vars["t.s"]->varId) == sink.last["t.s"].text(), "t.s reached the document: '%s'",
              ctx.getText(sink.vars["t.s"]->varId).c_str());
        for (const char* w : {"sweep", "shape"}) {
            float vm = (float) sink.last[std::string("t.vm_") + w].num();
            float rc = ctx.getFloat(sink.vars[w]->varId);
            CHECK(ulps(vm, rc) == 0, "%s(%g, %g): VM %.9g, document %.9g", w, in[0], in[1], vm, rc);
        }
        float vm = (float) sink.last["t.vm_trig"].num(), rc = ctx.getFloat(sink.vars["trig"]->varId);
        int u = ulps(vm, rc);
        worstTrig = std::max(worstTrig, u);
        CHECK(u <= 4, "trig(%g, %g): VM %.9g, document %.9g (%d ulps)", in[0], in[1], vm, rc, u);
    }
    for (const char* n : {"t.f", "t.g", "t.s"}) CHECK(sink.setCount[n] > 0, "%s was set by the Tap", n);

    std::fprintf(stderr, "tap_rc_test: %d passed, %d failed; trig differs by at most %d ulps\n", passed, failures, worstTrig);
    return failures ? 1 : 0;
}
