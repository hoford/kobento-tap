// kobento-tap-player: the Kobento desktop player (rcplayer, Skia/Metal) with a Tap host.
//
// It loads a Bento (an .rc document plus the Shapes it needs and the Taps bound to them),
// runs the Taps, and writes each committed frame into the document's named variables with
// the engine's host overrides. A click whose host action is "tap://<instance>/<action>?k=v"
// goes back to the Tap that owns <instance>.
//
//   kobento-tap-player bentos/mac-dashboard/bento.json
//   kobento-tap-player bentos/mac-dashboard/bento.json --screenshot out.png --run 4 [w h]
#define GL_SILENCE_DEPRECATION
#include <GLFW/glfw3.h>

#include "rcplayer/Callbacks.h"
#include "rcplayer/CpuRenderBackend.h"
#include "rcplayer/MetalRenderBackend.h"
#include "rcplayer/Player.h"

#include "rccore/CoreDocument.h"
#include "rccore/operations/DrawOperations.h"

#include "host/tap_host.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <thread>

using namespace rcplayer;
using namespace taphost;

namespace {

// A document's exported names (NAMED_VARIABLE ops), wherever they sit in the tree.
void collectNamed(const std::vector<std::unique_ptr<rccore::Operation>>& ops,
                  std::map<std::string, const rccore::NamedVariable*>& out) {
    for (auto& op : ops) {
        if (auto* v = dynamic_cast<const rccore::NamedVariable*>(op.get())) out[v->varName] = v;
        if (!op->mChildren.empty()) collectNamed(op->mChildren, out);
    }
}

const char* rcTypeName(int t) {
    switch (t) {
        case 0: return "string";
        case 1: return "float";
        case 2: return "color";
        case 4: return "int";
        default: return "other";
    }
}

// The player side of a Tap frame: values become sticky host overrides of the document's
// named variables. Names the document does not declare are dropped (the pull model: a
// document gets exactly what it asked for), but kept so a reloaded document gets them.
struct RcSink : Sink {
    std::map<std::string, const rccore::NamedVariable*> vars;
    std::map<std::string, Value> cache;
    std::map<std::string, Value> pinned;   // --pin: fixed values that win over the Taps
    rccore::RemoteContext* bound = nullptr;
    uint64_t applied = 0, dropped = 0, frames = 0;

    void bind() {
        vars.clear();
        if (g.doc) collectNamed(g.doc->getOperations(), vars);
        bound = g.context.get();
        for (auto& [n, v] : cache) set(n, v);
        for (auto& [n, v] : pinned) set(n, v);
        g.needsRedraw = true;
    }

    bool set(const std::string& name, const Value& in) {
        auto pin = pinned.find(name);
        const Value& v = pin != pinned.end() ? pin->second : in;
        auto it = vars.find(name);
        if (it == vars.end() || !g.context) return false;
        const auto* nv = it->second;
        auto& ctx = *g.context;
        switch (nv->varType) {
            case 0: ctx.overrideText(nv->varId, v.text()); return true;   // re-measures (rccore loadText)
            case 1: ctx.overrideFloat(nv->varId, (float) v.num()); return true;
            case 4: ctx.overrideInteger(nv->varId, (int) v.num()); return true;
            case 2: {   // "#RRGGBB" / "#AARRGGBB", or an ARGB number
                uint32_t c = 0;
                if (v.t == Value::Str) {
                    const char* s = v.s.c_str() + (v.s[0] == '#');
                    c = (uint32_t) std::strtoul(s, nullptr, 16);
                    if (std::strlen(s) <= 6) c |= 0xFF000000u;
                } else {
                    c = (uint32_t) (int64_t) v.num();
                }
                ctx.overrideColor(nv->varId, (int) c);
                return true;
            }
            default: return false;
        }
    }

    void apply(const std::vector<Change>& changes) override {
        frames++;
        for (auto& [n, v] : changes) {
            cache[n] = v;
            if (set(n, v)) applied++;
            else dropped++;
        }
        g.needsRedraw = true;
    }
};

// Check the document against the Shapes it is bound to (P3 in tapforth-syscalls.md): every
// name under a bound instance must be a field of that instance's Shape, with a compatible
// type. Reports; does not refuse.
void validate(const RcSink& sink, TapHost& host) {
    int bad = 0, ok = 0;
    for (auto& [name, nv] : sink.vars) {
        size_t dot = name.find('.');
        if (dot == std::string::npos) continue;
        std::string inst = name.substr(0, dot), rest = name.substr(dot + 1);
        Tap* tap = nullptr;
        for (auto& t : host.taps()) if (t->instance == inst) tap = t.get();
        if (!tap) continue;
        // Find the Shape field: scalar, status, list count, or list item (list.i.field).
        const FieldDef* f = nullptr;
        FieldDef status;
        if (rest == "_ok" || rest == "_ts") { status.type = Value::Int; f = &status; }
        else if (rest == "_err") { status.type = Value::Str; f = &status; }
        for (auto& fd : tap->shape.fields) if (fd.name == rest) f = &fd;
        for (auto& l : tap->shape.lists) {
            if (rest == l.name + ".n") { status.type = Value::Int; f = &status; }
            if (rest.rfind(l.name + ".", 0) == 0) {
                std::string tail = rest.substr(l.name.size() + 1);
                size_t d2 = tail.find('.');
                if (d2 != std::string::npos) {
                    int idx = std::atoi(tail.substr(0, d2).c_str());
                    for (auto& fd : l.fields)
                        if (fd.name == tail.substr(d2 + 1) && idx >= 0 && idx < l.capacity) f = &fd;
                }
            }
        }
        if (!f) {
            std::fprintf(stderr, "bind: %s is not in %s@%d\n", name.c_str(), tap->shape.id.c_str(), tap->shape.version);
            bad++;
            continue;
        }
        bool docText = nv->varType == 0, shapeText = f->type == Value::Str;
        if (shapeText && !docText) {
            std::fprintf(stderr, "bind: %s is a string in the Shape but a %s in the document\n", name.c_str(),
                         rcTypeName(nv->varType));
            bad++;
            continue;
        }
        ok++;
    }
    std::fprintf(stderr, "bind: %d document variables bound to Taps, %d problems\n", ok, bad);
}

void hookActions(TapHost& host) {
    if (!g.context) return;
    g.context->hostAction = [&host](int id, const std::string& md) {
        if (!host.action(md)) std::fprintf(stderr, "hostAction(%d, \"%s\"): no Tap\n", id, md.c_str());
        else std::fprintf(stderr, "action %s\n", md.c_str());
    };
    g.context->hostNamedAction = [&host](const std::string& name, int, const std::string& value) {
        std::string url = value.empty() ? name : name + "?v=" + value;
        if (!host.action(url)) std::fprintf(stderr, "hostNamedAction(%s): no Tap\n", name.c_str());
    };
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr,
                     "usage: kobento-tap-player <bento.json> [--cpu] [--imperial] [--verbose] [--pin name=value] [w h]\n"
                     "       kobento-tap-player <bento.json> --screenshot out.png [--run SEC] [--click X,Y@SEC] [w h]\n");
        return 2;
    }
    std::string bentoPath = argv[1], shot;
    double runSec = 3.0;
    bool cpu = false;
    HostOptions opt;
    int w = 800, h = 600;
    std::vector<std::pair<double, std::pair<float, float>>> clicks;
    std::vector<int> sizes;
    std::map<std::string, std::string> pins;
    for (int i = 2; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--screenshot" && i + 1 < argc) shot = argv[++i];
        else if (a == "--run" && i + 1 < argc) runSec = std::atof(argv[++i]);
        else if (a == "--cpu") cpu = true;
        else if (a == "--imperial") opt.imperial = true;
        else if (a == "--verbose") opt.verbose = true;
        else if (a == "--pin" && i + 1 < argc) {
            std::string kv = argv[++i];
            size_t eq = kv.find('=');
            if (eq != std::string::npos) pins[kv.substr(0, eq)] = kv.substr(eq + 1);
        } else if (a == "--click" && i + 1 < argc) {
            float x, y;
            double at = 1.0;
            if (std::sscanf(argv[++i], "%f,%f@%lf", &x, &y, &at) >= 2) clicks.push_back({at, {x, y}});
        } else sizes.push_back(std::atoi(a.c_str()));
    }
    if (sizes.size() >= 2) { w = sizes[0]; h = sizes[1]; }

    Bento bento;
    std::string err;
    if (!bento.load(bentoPath, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }

    RcSink sink;
    for (auto& [n, v] : pins) sink.pinned[n] = Value::S(v);
    TapHost host(sink, opt);
    if (!host.loadBento(bento))
        for (auto& e : host.errors()) std::fprintf(stderr, "error: %s\n", e.c_str());

    g.files = {bento.doc};

    // ── Headless: run the Taps for a while, then render one frame ──────────
    if (!shot.empty()) {
        g.backend = std::make_unique<CpuRenderBackend>();
        ensureSurface(w, h);
        if (!loadFile(bento.doc)) { std::fprintf(stderr, "cannot load %s\n", bento.doc.c_str()); return 1; }
        sink.bind();
        hookActions(host);
        validate(sink, host);
        auto start = std::chrono::steady_clock::now();
        double t = 0, step = 1.0 / 30.0;
        while (t < runSec) {
            for (auto it = clicks.begin(); it != clicks.end();) {
                if (t >= it->first) {
                    g.doc->onClick(*g.context, it->second.first, it->second.second);
                    it = clicks.erase(it);
                } else {
                    ++it;
                }
            }
            host.tick();
            g.animTime = t;
            g.timeVars.updateTime(*g.context, t, step);
            g.doc->paint(*g.context);
            std::this_thread::sleep_for(std::chrono::milliseconds(33));
            t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        }
        host.tick();
        renderFrame(step);
        if (!saveScreenshot(shot)) { std::fprintf(stderr, "cannot write %s\n", shot.c_str()); return 1; }
        std::fprintf(stderr, "frames %llu, values applied %llu, not in document %llu\n",
                     (unsigned long long) sink.frames, (unsigned long long) sink.applied,
                     (unsigned long long) sink.dropped);
        std::printf("%s\n", shot.c_str());
        return 0;
    }

    // ── Window ─────────────────────────────────────────────────────────────
    if (!glfwInit()) { std::fprintf(stderr, "GLFW init failed\n"); return 1; }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    GLFWwindow* window = glfwCreateWindow(w, h, "Kobento Tap Player", nullptr, nullptr);
    if (!window) { std::fprintf(stderr, "window creation failed\n"); return 1; }
    attachWindow(window);
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    if (!cpu) g.backend = MetalRenderBackend::Create(window);
    if (!g.backend) g.backend = std::make_unique<CpuRenderBackend>();
    int winW, winH;
    glfwGetWindowSize(window, &winW, &winH);
    ensureSurface(winW, winH);
    installDefaultCallbacks(window);
    loadCurrentFile();
    sink.bind();
    hookActions(host);
    validate(sink, host);

    auto startTime = std::chrono::steady_clock::now();
    g.lastFrameTime = 0.0;
    bool wasVisible = true;
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime).count();
        double dt = elapsed - g.lastFrameTime;
        g.lastFrameTime = elapsed;
        if (!g.paused) { g.animTime += dt; g.needsRedraw = true; }

        // The document was reloaded or re-initialised (R, resize): rebind names and actions.
        if (g.context.get() != sink.bound) {
            sink.bind();
            hookActions(host);
        }
        bool visible = !glfwGetWindowAttrib(window, GLFW_ICONIFIED);
        if (visible != wasVisible) { host.setVisible(visible); wasVisible = visible; }
        host.tick();

        if (g.needsRedraw) {
            glfwGetWindowSize(window, &winW, &winH);
            ensureSurface(winW, winH);
            renderFrame(dt);
            g.backend->present();
            glfwSwapBuffers(window);
            g.needsRedraw = false;
        }
    }
    g.paintCtx.reset();
    g.context.reset();
    g.doc.reset();
    g.backend.reset();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
