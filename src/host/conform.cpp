#include "host/conform.h"

#include "host/fixtures.h"
#include "host/tap_host.h"
#include "host/text.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace fs = std::filesystem;

namespace taphost {

uint32_t fnv1a(const void* data, size_t n) {
    uint32_t h = 2166136261u;
    auto* p = static_cast<const uint8_t*>(data);
    for (size_t k = 0; k < n; k++) { h ^= p[k]; h *= 16777619u; }
    return h;
}

static std::string hex(uint32_t v) {
    char b[16];
    snprintf(b, sizeof b, "%08x", v);
    return b;
}

namespace {
struct TraceSink : Sink {
    std::string* out;
    explicit TraceSink(std::string* o) : out(o) {}
    void apply(const std::vector<Change>& changes) override { *out += tapLines(changes); }
};

std::string slurp(const std::string& p, bool& ok) {
    std::ifstream in(p, std::ios::binary);
    ok = (bool) in;
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
}  // namespace

static double nowNs() {
    return (double) std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string runConformCase(const std::string& dir, const std::string& defaultShape, ConformTiming* timing) {
    std::string out;
    bool ok;
    tj::Value fx;
    std::string fxText = slurp(dir + "/fixtures.json", ok);
    if (ok && !tj::parse(fxText, fx)) return "fixtures.json: parse error\n";

    Shape shape;
    std::string err;
    std::string shapePath = fs::exists(dir + "/shape.json") ? dir + "/shape.json" : defaultShape;
    if (!shape.load(shapePath, err)) return "shape: " + err + "\n";

    std::shared_ptr<ManualClock> clock;
    Services services = fixtureServices(fx, clock);
    HostOptions opt;
    opt.ceiling.logPerSec = 10000;   // traces log a lot
    if (const tj::Value* c = fx.get("ceiling")) {
        // Narrow the host's ceiling: a case names only the limits it tests.
        if (!opt.ceiling.read(*c, err)) return "ceiling: " + err + "\n";
    }
    opt.imperial = fx.num("imperial", 0) != 0;

    TraceSink sink(&out);
    TapHost host(sink, opt, services);
    host.onEvent = [&out](const HostEvent& e) {
        out += e.kind + " " + e.instance + " " + std::to_string(e.level) + " " + e.text + "\n";
    };

    auto loadOne = [&](const std::string& inst, const std::string& tapDir) {
        size_t before = host.errors().size();
        if (host.loadTap(inst, tapDir, shape, {}, "doc:conform")) {
            Tap& t = *host.taps().back();
            out += "load " + inst + " ok code=" + std::to_string(t.image.code.size()) + " fnv=" +
                   hex(fnv1a(t.image.code.data(), t.image.code.size())) + " data=" + std::to_string(t.vm->here) +
                   " strings=" + std::to_string(t.image.strings.size()) + "\n";
        } else {
            for (size_t k = before; k < host.errors().size(); k++) {
                // Paths relative to the case, so the trace does not depend on where it ran.
                std::string e = host.errors()[k];
                for (size_t at; (at = e.find(dir + "/")) != std::string::npos;) e.erase(at, dir.size() + 1);
                out += "load error " + e + "\n";
            }
        }
    };
    double t0 = nowNs();
    loadOne("t", dir);
    if (const tj::Value* also = fx.get("also"); also && also->isArr())
        for (auto& a : also->a) loadOne(a.str("instance"), dir + "/" + a.str("dir"));

    uint64_t executedAtLoad = 0;
    for (auto& t : host.taps()) executedAtLoad += t->vm->executed;
    double t1 = nowNs();
    std::string script = slurp(dir + "/script.txt", ok);
    if (!ok) script = "tick\n";
    std::istringstream lines(script);
    std::string line;
    while (std::getline(lines, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ws(line);
        std::string cmd;
        ws >> cmd;
        out += "> " + line + "\n";
        if (cmd == "tick") host.tick();
        else if (cmd == "advance") { double ms; ws >> ms; clock->ms += ms; host.tick(); }
        else if (cmd == "run") {
            double ms; ws >> ms;
            for (double done = 0; done < ms; done += 10) { clock->ms += 10; host.tick(); }
        } else if (cmd == "action") {
            std::string url; ws >> url;
            if (!host.action(url)) out += "no tap for " + url + "\n";
        } else if (cmd == "visible") { int v; ws >> v; host.setVisible(v != 0); }
        else if (cmd == "lower") {
            std::string word, kv;
            ws >> word;
            std::unordered_map<std::string, std::string> b;
            while (ws >> kv) {
                size_t eq = kv.find('=');
                if (eq != std::string::npos) b[kv.substr(0, eq)] = kv.substr(eq + 1);
            }
            if (host.taps().empty()) { out += "no tap\n"; continue; }
            try {
                out += "= " + tapforth::Compiler::lower(host.taps()[0]->image, word, b) + "\n";
            } catch (const tapforth::CompileError& e) {
                out += "lower error " + e.msg + "\n";
            }
        } else if (cmd == "limits") {
            if (host.taps().empty()) { out += "no tap\n"; continue; }
            const TapLimits& l = host.taps()[0]->limits;
            out += "limits";
            for (auto& n : TapLimits::names()) out += " " + n + "=" + std::to_string(*l.field(n));
            out += "\n";
        } else if (cmd == "image") {
            if (host.taps().empty()) { out += "no tap\n"; continue; }
            std::string path = (fs::temp_directory_path() / ("tap-conform-" + std::to_string(::getpid()) + ".tapf")).string();
            if (!host.taps()[0]->image.save(path, &err)) { out += "image error " + err + "\n"; continue; }
            bool rok;
            std::string bytes = slurp(path, rok);
            tapforth::Image back;
            bool loaded = back.load(path, &err);
            fs::remove(path);
            out += "image bytes=" + std::to_string(bytes.size()) + " fnv=" + hex(fnv1a(bytes.data(), bytes.size())) +
                   (loaded && back.code == host.taps()[0]->image.code ? " reload ok" : " reload FAILED " + err) + "\n";
        } else {
            out += "unknown command\n";
        }
    }
    if (timing) {
        timing->loadNs = t1 - t0;
        timing->scriptNs = nowNs() - t1;
        timing->executed = 0;
        for (auto& t : host.taps()) timing->executed += t->vm->executed;
        timing->executed -= executedAtLoad;
    }
    for (auto& t : host.taps())
        out += "stats " + t->instance + " callbacks=" + std::to_string(t->callbacks) + " faults=" +
               std::to_string(t->faults) + " throttled=" + std::to_string(t->throttled) + " logsDropped=" +
               std::to_string(t->logsDropped) + " executed=" + std::to_string(t->vm->executed) + " handles=" +
               std::to_string(t->handles.live()) + " heap=" + std::to_string(t->handles.bytes()) +
               (t->disabled ? " disabled" : "") + "\n";
    return out;
}

}  // namespace taphost
