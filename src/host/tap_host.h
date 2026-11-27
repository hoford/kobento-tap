// The Tap host: loads Shapes, Tap manifests and a Bento, compiles/links each Tap's TapForth
// against the capabilities its manifest grants, runs its callbacks (timers, actions, HTTP
// completions) under a fuel budget, and turns committed frames into named-variable updates
// for a Sink (the RC player, stdout tap lines, or a kobento-net device).
#pragma once

#include "json/json.h"
#include "vm/tapforth.h"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace taphost {

using tapforth::Cell;
using tapforth::Vm;

// ── Values and sinks ────────────────────────────────────────────────────

struct Value {
    enum Type { Float, Int, Str } t = Int;
    double f = 0;
    int64_t i = 0;
    std::string s;
    static Value F(double v) { Value x; x.t = Float; x.f = v; return x; }
    static Value I(int64_t v) { Value x; x.t = Int; x.i = v; return x; }
    static Value S(std::string v) { Value x; x.t = Str; x.s = std::move(v); return x; }
    std::string text() const;   // the tap-line form: 19.4, 3, or the string
    double num() const { return t == Float ? f : t == Int ? (double) i : std::strtod(s.c_str(), nullptr); }
};

using Change = std::pair<std::string, Value>;

struct Sink {
    virtual ~Sink() = default;
    // One committed frame: apply all of it, then repaint once.
    virtual void apply(const std::vector<Change>& changes) = 0;
};

// Prints tap lines (kobento-net /named format), one frame per block, ending in @commit.
struct LineSink : Sink {
    void apply(const std::vector<Change>& changes) override;
};

// Posts each frame to a kobento-net device: POST http://host:port/named.
struct NetSink : Sink {
    std::string url;   // http://host:8937/named
    explicit NetSink(std::string u) : url(std::move(u)) {}
    void apply(const std::vector<Change>& changes) override;
};

struct MultiSink : Sink {
    std::vector<Sink*> sinks;
    void apply(const std::vector<Change>& changes) override { for (auto* s : sinks) s->apply(changes); }
};

// ── Shapes and manifests ────────────────────────────────────────────────

struct FieldDef {
    std::string name;
    Value::Type type = Value::Float;
    std::string unit;
};
struct ListDef {
    std::string name;
    int capacity = 0;
    std::vector<FieldDef> fields;
};
struct Shape {
    std::string id;       // "sys.cpu"
    int version = 1;
    double maxHz = 0;     // 0: no limit
    std::vector<FieldDef> fields;
    std::vector<ListDef> lists;
    std::vector<std::string> actions;
    bool load(const std::string& path, std::string& err);
    // Field ids: scalar fields are 0..n-1; a list item field is 0x100*(list+1) + field.
    static int itemFid(int list, int field) { return 0x100 * (list + 1) + field; }
};

struct Manifest {
    std::string tap, version, implements, source, dir;
    std::map<std::string, tj::Value> caps;   // group → options
    struct ConfigDef { std::string name, type; tj::Value def; };
    std::vector<ConfigDef> config;
    std::vector<std::string> httpHosts;
    tapforth::Limits limits;
    int maxInflight = 2;
    bool load(const std::string& dir, std::string& err);
    bool grants(const std::string& cap) const;
};

// ── Handles ─────────────────────────────────────────────────────────────

enum HType : uint8_t { H_STR = 1, H_JSON = 3, H_REQ = 4, H_RESP = 5 };

struct HttpReq {
    std::string method = "GET", url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    long timeoutMs = 10000;
};
struct HttpResp {
    long status = 0;
    std::string body;
    std::string error;
};

struct HandleEntry {
    uint8_t type = 0, gen = 0;
    bool live = false, kept = false;
    std::string s;
    std::shared_ptr<tj::Value> jroot;   // owning root, shared by nodes into it
    const tj::Value* j = nullptr;
    std::shared_ptr<HttpReq> req;
    std::shared_ptr<HttpResp> resp;
};

class Handles {
public:
    explicit Handles(size_t maxLive = 4096) : maxLive_(maxLive) {}
    Cell make(HandleEntry e);         // frame-scoped until keep()
    HandleEntry& get(Cell h, uint8_t type);   // throws Trap E_STALE / E_TYPE
    void keep(Cell h);
    void release(Cell h);
    void endFrame();                  // free everything created this frame and not kept
    size_t live() const { return live_; }
private:
    std::vector<HandleEntry> slots_;
    std::vector<uint32_t> free_, frame_;
    size_t live_ = 0, maxLive_;
};

// ── Taps ────────────────────────────────────────────────────────────────

class TapHost;

struct Tap {
    TapHost* host = nullptr;
    std::string instance;       // binding name, the prefix of every field it emits
    Manifest manifest;
    Shape shape;
    std::map<std::string, tj::Value> config;
    tapforth::Image image;
    std::unique_ptr<Vm> vm;
    Handles handles;

    // The open frame.
    std::map<std::string, Value> pending;
    bool frameErr = false;
    std::string frameErrText;
    double lastCommitMs = -1e18;
    double commitDue = -1;      // a commit held back by the Shape's max_hz

    // Handlers.
    std::map<int, uint32_t> actionXt;     // action id → xt
    int32_t errorXt = -1, visibleXt = -1;
    std::map<std::string, std::string> actionArgs;   // during an action callback

    // Stats and health.
    uint64_t callbacks = 0, faults = 0;
    int inflight = 0;
    bool disabled = false;
    std::string lastError;

    // Sampler state the system syscalls keep per Tap (CPU ticks, net counters...).
    std::unordered_map<std::string, std::shared_ptr<void>> state;

    std::string fieldName(int fid) const;    // "load", "hist.3.v" (needs index)
    const FieldDef* field(int fid, int* listIndex = nullptr) const;
    void emit(int fid, int index, Value v);   // index -1 for scalar fields
    void commit();
    Cell str(const std::string& s) { HandleEntry e; e.type = H_STR; e.s = s; return handles.make(std::move(e)); }
    const std::string& strOf(Cell h) { return handles.get(h, H_STR).s; }
};

// A syscall: name, the capability group that grants it, its stack effect (for docs and
// `tapc --syscalls`), and the implementation.
struct SysDef {
    std::string name, cap, effect;
    std::function<void(Tap&, Vm&)> fn;
};

class Registry {
public:
    void add(const std::string& name, const std::string& cap, const std::string& effect,
             std::function<void(Tap&, Vm&)> fn) { defs_[name] = SysDef{name, cap, effect, std::move(fn)}; }
    const SysDef* find(const std::string& name) const {
        auto it = defs_.find(name);
        return it == defs_.end() ? nullptr : &it->second;
    }
    const std::map<std::string, SysDef>& all() const { return defs_; }
private:
    std::map<std::string, SysDef> defs_;
};

// Built-in syscall groups (sys_*.cpp / sys_mac.mm).
void registerCore(Registry& r);     // core, str, fmt
void registerJson(Registry& r);     // json
void registerHttp(Registry& r);     // net.http
void registerSystem(Registry& r);   // dev, cpu, mem, power, disk, net.if, wifi, proc (macOS)
Registry& defaultRegistry();

struct Binding {
    std::string instance, shape, tap;
    std::map<std::string, tj::Value> config;
};

struct Bento {
    std::string dir, doc, shapesDir, tapsDir;
    std::vector<Binding> needs;
    bool load(const std::string& path, std::string& err);
};

// Options for the whole host.
struct HostOptions {
    bool imperial = false;   // user preference for fmt-unit: °F instead of °C
    bool verbose = false;
};

class TapHost {
public:
    explicit TapHost(Sink& sink, HostOptions opt = {});
    ~TapHost();

    // Load every binding of a Bento. Returns false (with messages in errors()) if any Tap
    // failed to compile or link; the others still run.
    bool loadBento(const Bento& b);
    // Load one Tap from its directory, bound as `instance`.
    bool loadTap(const std::string& instance, const std::string& tapDir, const Shape& shape,
                 const std::map<std::string, tj::Value>& config);

    // Run everything due: HTTP completions, timers, queued actions. Call often (each frame).
    void tick();
    // Route a document action: "tap://<instance>/<action>?k=v&k2=v2". True if it matched.
    bool action(const std::string& url);
    void setVisible(bool v);

    const std::vector<std::string>& errors() const { return errors_; }
    std::vector<std::unique_ptr<Tap>>& taps() { return taps_; }
    const HostOptions& options() const { return opt_; }
    Sink& sink() { return sink_; }
    double nowMs() const;           // monotonic
    void log(const Tap& t, int level, const std::string& msg);

    // Timers
    Cell addTimer(Tap& t, uint32_t xt, int64_t ms, bool repeat);
    void cancelTimer(Cell id);

    // HTTP
    int sendHttp(Tap& t, std::shared_ptr<HttpReq> req, uint32_t xt);

    // Run a callback with arguments already pushed by `setup`.
    void invoke(Tap& t, uint32_t xt, const std::function<void(Vm&)>& setup = {});
    void fault(Tap& t, const std::string& why, int32_t code);

private:
    Sink& sink_;
    HostOptions opt_;
    std::vector<std::unique_ptr<Tap>> taps_;
    std::vector<std::string> errors_;
    std::map<std::string, std::string> lastSent_;   // dedupe: name → text

    struct Timer { Cell id; Tap* tap; uint32_t xt; int64_t interval; double next; bool repeat; int backoff = 1; };
    std::vector<Timer> timers_;
    Cell nextTimer_ = 1;
    std::deque<std::pair<Tap*, std::string>> actions_;
    bool visible_ = true;

    // HTTP worker
    struct Job { Tap* tap; uint32_t xt; std::shared_ptr<HttpReq> req; std::shared_ptr<HttpResp> resp; };
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<Job> todo_, done_;
    std::thread worker_;
    bool stop_ = false;
    void workerLoop();

    friend struct Tap;
    void publish(Tap& t, std::vector<Change> frame);
};

}  // namespace taphost
