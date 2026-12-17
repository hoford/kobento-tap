// The Tap host: loads Shapes, Tap manifests and a Bento, compiles/links each Tap's TapForth
// against the capabilities its manifest grants and the services this host provides, runs its
// callbacks (timers, actions, service completions) under its Tap Limits, and turns committed
// frames into named-variable updates for a Sink (the RC player, stdout tap lines, or a
// kobento-net device).
//
// The Java port (java/) mirrors this file class for class; docs/PARITY.md says how the two are
// kept the same.
#pragma once

#include "host/services.h"
#include "json/json.h"
#include "vm/tapforth.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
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

std::string tapLines(const std::vector<Change>& changes);

// ── Tap Limits (docs/TAP_LIMITS.md) ─────────────────────────────────────
//
// What one Tap may use. A manifest asks for limits under "limits"; the host caps each at its
// own ceiling (effective = min(asked, ceiling)); a limit not asked for gets the default. A
// Tap can never get more than the host allows, whatever its manifest says.

struct TapLimits {
    // CPU
    int64_t fuel = 200000;          // VM instructions (and syscall cost) per callback
    int64_t fuelPerSec = 2000000;   // per Tap, per second of host time
    // Memory
    int64_t data = 16384;           // data arena bytes
    int64_t code = 65536;           // bytecode bytes
    int64_t dstack = 256, rstack = 128, fstack = 64;   // cells
    int64_t handles = 1024;         // live host objects
    int64_t strBytes = 4096;        // longest string
    int64_t heapBytes = 1 << 20;    // bytes held by live strings and JSON documents
    // Scheduling
    int64_t timers = 16;
    int64_t minIntervalMs = 10;
    int64_t logPerSec = 20;         // log lines; more are dropped (counted)
    int64_t faults = 20;            // faults before the Tap is disabled
    // Web
    int64_t httpInflight = 2;
    int64_t httpPerMin = 60;
    int64_t httpBytes = 1 << 20;    // response body cap
    int64_t httpTimeoutMs = 10000;
    // Storage
    int64_t kvKeys = 64;
    int64_t kvBytes = 16384;        // keys + values, per scope
    int64_t files = 16;
    int64_t fileBytes = 65536;      // all files, per scope
    int64_t writesPerMin = 60;      // kv and file writes and deletes
    // Google
    int64_t googleInflight = 2;
    int64_t googlePerMin = 30;
    // Compute
    int64_t fftMax = 4096;          // largest FFT

    // Names, in the order docs/TAP_LIMITS.md lists them; get/set by name.
    static const std::vector<std::string>& names();
    int64_t* field(const std::string& name);
    const int64_t* field(const std::string& name) const;
    // Overrides from a JSON object ("limits"); unknown names are an error.
    bool read(const tj::Value& obj, std::string& err);
    // min(this, ceiling) for every limit, except minIntervalMs: max(this, the host's floor).
    TapLimits capped(const TapLimits& ceiling) const;
    tapforth::Limits vmLimits() const;
    // The default ceiling of a host: the most a Tap gets unless the host says otherwise.
    static TapLimits hostCeiling();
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
    bool parse(const tj::Value& v, const std::string& where, std::string& err);
    // Field ids: scalar fields are 0..n-1; a list item field is 0x100*(list+1) + field.
    static int itemFid(int list, int field) { return 0x100 * (list + 1) + field; }
};

struct Manifest {
    std::string tap, version, implements, source, dir;
    std::map<std::string, tj::Value> caps;   // group → options (legacy names mapped)
    struct ConfigDef { std::string name, type; tj::Value def; };
    std::vector<ConfigDef> config;
    std::vector<std::string> httpHosts;
    TapLimits limits;                       // as asked (before the host's ceiling)
    bool load(const std::string& dir, std::string& err);
    bool parse(const tj::Value& v, const std::string& where, std::string& err);
    bool grants(const std::string& group) const;
};

// The service family of a capability group: "web.http" → "web". "core" and "str" → "core".
std::string serviceOf(const std::string& group);
// Old group names from the proof of concept: "net.http" → "web.http", "cpu" → "system.cpu"...
std::string canonicalGroup(const std::string& group);

// ── Handles ─────────────────────────────────────────────────────────────

enum HType : uint8_t { H_STR = 1, H_JSON = 3, H_REQ = 4, H_RESP = 5 };

struct HandleEntry {
    uint8_t type = 0, gen = 0;
    bool live = false, kept = false;
    size_t bytes = 0;                    // counted against heapBytes
    std::string s;
    std::shared_ptr<tj::Value> jroot;   // owning root, shared by nodes into it
    const tj::Value* j = nullptr;
    std::shared_ptr<HttpReq> req;
    std::shared_ptr<HttpResp> resp;
};

class Handles {
public:
    Cell make(HandleEntry e);         // frame-scoped until keep()
    HandleEntry& get(Cell h, uint8_t type);   // throws Trap E_STALE / E_TYPE
    void keep(Cell h);
    void release(Cell h);
    void endFrame();                  // free everything created this frame and not kept
    size_t live() const { return live_; }
    size_t bytes() const { return bytes_; }
    size_t maxLive = 1024, maxBytes = 1 << 20;
private:
    std::vector<HandleEntry> slots_;
    std::vector<uint32_t> free_, frame_;
    size_t live_ = 0, bytes_ = 0;
    void drop(uint32_t idx);
};

// ── Taps ────────────────────────────────────────────────────────────────

class TapHost;

// A sliding count of events in the last window (rate limits).
struct Rate {
    std::deque<double> at;
    bool allow(double now, double windowMs, int64_t max);
};

struct Tap {
    TapHost* host = nullptr;
    std::string instance;       // binding name, the prefix of every field it emits
    std::string docScope;       // "doc:<bento>": storage shared by the Bento's Taps
    Manifest manifest;
    TapLimits limits;           // effective: the manifest's, capped by the host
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
    uint64_t callbacks = 0, faults = 0, throttled = 0, logsDropped = 0;
    int httpInflight = 0, googleInflight = 0;
    bool disabled = false;
    std::string lastError;

    // Limits bookkeeping.
    double fuelWindow = -1;     // start of the current 1 s window
    int64_t fuelUsed = 0;       // in that window
    Rate httpRate, googleRate, writeRate, logRate;

    // Sampler state the system syscalls keep per Tap (CPU ticks, net counters...).
    std::unordered_map<std::string, std::shared_ptr<void>> state;

    std::string fieldName(int fid) const;    // "load", "hist.3.v" (needs index)
    const FieldDef* field(int fid, int* listIndex = nullptr) const;
    void emit(int fid, int index, Value v);   // index -1 for scalar fields
    void commit();
    Cell str(const std::string& s);
    const std::string& strOf(Cell h) { return handles.get(h, H_STR).s; }
    // Spend `units` of this callback's fuel on a syscall's work: E_FUEL when there is not enough.
    void charge(int64_t units);
    std::string scope() const { return "tap:" + instance; }
};

// A syscall: name, the capability group that grants it, its stack effect (for docs and
// `tapc syscalls`), and the implementation.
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

// Syscall groups (sys_*.cpp): the same names, effects and semantics as the Java port.
void registerCore(Registry& r);      // core, str
void registerJson(Registry& r);      // web.json
void registerHttp(Registry& r);      // web.http
void registerStorage(Registry& r);   // storage.kv, storage.doc, storage.file
void registerCompute(Registry& r);   // compute.vec, compute.fft
void registerGoogle(Registry& r);    // google.account, google.chat, google.calendar, google.photos
void registerKeyed(Registry& r);     // notify, audio, sensor, speech, xr (services.h)
void registerMedia(Registry& r);     // media.session
void registerSystem(Registry& r);    // system.dev, .cpu, .mem, .power, .disk, .net, .wifi, .proc
Registry& defaultRegistry();

struct Binding {
    std::string instance, shape, tap;
    std::map<std::string, tj::Value> config;
};

struct Bento {
    std::string id, dir, doc, shapesDir, tapsDir;
    std::vector<Binding> needs;
    bool load(const std::string& path, std::string& err);
};

// Options for the whole host.
struct HostOptions {
    bool imperial = false;   // user preference for fmt-unit: °F instead of °C
    bool verbose = false;
    TapLimits ceiling = TapLimits::hostCeiling();   // the most any Tap may have
};

// Something the host reports besides frames: faults, logs, throttling (taprun, conformance).
struct HostEvent {
    std::string instance, kind, text;   // kind: log, fault, throttle, disabled
    int level = 1;
};

class TapHost {
public:
    // Services default to the desktop's: real clock, curl web, built-in compute, the native
    // system readings where there are any. No storage and no Google unless given.
    explicit TapHost(Sink& sink, HostOptions opt = {});
    TapHost(Sink& sink, HostOptions opt, Services services);
    ~TapHost();

    // Load every binding of a Bento. Returns false (with messages in errors()) if any Tap
    // failed to compile or link; the others still run.
    bool loadBento(const Bento& b);
    // Load one Tap from its directory, bound as `instance`.
    bool loadTap(const std::string& instance, const std::string& tapDir, const Shape& shape,
                 const std::map<std::string, tj::Value>& config, const std::string& docScope = "doc:default");

    // Run everything due: completions, timers, queued actions. Call often (each frame).
    void tick();
    // Route a document action: "tap://<instance>/<action>?k=v&k2=v2". True if it matched.
    bool action(const std::string& url);
    void setVisible(bool v);

    const std::vector<std::string>& errors() const { return errors_; }
    std::vector<std::unique_ptr<Tap>>& taps() { return taps_; }
    const HostOptions& options() const { return opt_; }
    Services& services() { return services_; }
    bool provides(const std::string& group) const;
    Sink& sink() { return sink_; }
    double nowMs() const { return services_.clock->nowMs(); }
    uint32_t random() { return rng_.next(); }
    void log(Tap& t, int level, const std::string& msg);
    std::function<void(const HostEvent&)> onEvent;   // also printed to stderr unless set

    // Timers
    Cell addTimer(Tap& t, uint32_t xt, int64_t ms, bool repeat);
    void cancelTimer(Tap& t, Cell id);

    // Service completions, from any thread: run `cb` as a callback of `t` on the next tick.
    void complete(Tap& t, uint32_t xt, std::function<void(Vm&)> setup, std::function<void()> after = {});

    // Run a callback with arguments already pushed by `setup`.
    void invoke(Tap& t, uint32_t xt, const std::function<void(Vm&)>& setup = {});
    void fault(Tap& t, const std::string& why, int32_t code);

private:
    Sink& sink_;
    HostOptions opt_;
    Services services_;
    Rng rng_;
    std::vector<std::unique_ptr<Tap>> taps_;
    std::vector<std::string> errors_;
    std::map<std::string, std::string> lastSent_;   // dedupe: name → text

    struct Timer { Cell id; Tap* tap; uint32_t xt; int64_t interval; double next; bool repeat; int backoff = 1; };
    std::vector<Timer> timers_;
    Cell nextTimer_ = 1;
    std::deque<std::pair<Tap*, std::string>> actions_;
    bool visible_ = true;

    struct Done { Tap* tap; uint32_t xt; std::function<void(Vm&)> setup; std::function<void()> after; };
    std::mutex mu_;
    std::deque<Done> done_;

    bool budgetLeft(Tap& t);   // false: the Tap has spent this second's fuel

    friend struct Tap;
    void publish(Tap& t, std::vector<Change> frame);
    void event(Tap& t, const std::string& kind, int level, const std::string& text);
};

}  // namespace taphost
