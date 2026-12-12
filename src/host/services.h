// The five service families a host provides to Taps: Web, Storage, Compute, Google and
// System (docs/SERVICES.md). A Tap declares the groups it uses in tap.json "caps"
// ("web.http", "storage.kv", "google.chat", ...). A host that does not provide a group's
// service refuses to load the Tap: it never runs with a missing backend.
//
// The syscalls are shared code (sys_*.cpp), identical in the Java port. These interfaces are
// the bridge: what a platform implements. Everything here is called on the host thread except
// where noted.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace taphost {

// ── Clock and randomness (core, always present) ─────────────────────────

struct Clock {
    virtual ~Clock() = default;
    virtual double nowMs() = 0;        // monotonic
    virtual int64_t epoch() = 0;       // UTC seconds
    virtual int32_t tzOffset() = 0;    // seconds east of UTC
};

struct RealClock : Clock {
    double nowMs() override;
    int64_t epoch() override;
    int32_t tzOffset() override;
};

// A clock that moves only when told to: conformance runs and tests.
struct ManualClock : Clock {
    double ms = 0;
    int64_t epoch0 = 1767225600;   // 2026-01-01T00:00:00Z
    int32_t tz = 0;
    double nowMs() override { return ms; }
    int64_t epoch() override { return epoch0 + (int64_t) (ms / 1000.0); }
    int32_t tzOffset() override { return tz; }
};

// xorshift32: the same sequence in C++ and Java for a given seed.
struct Rng {
    uint32_t s = 2463534242u;
    explicit Rng(uint32_t seed = 2463534242u) : s(seed ? seed : 2463534242u) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
};

// ── Web ─────────────────────────────────────────────────────────────────

struct HttpReq {
    std::string method = "GET", url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    long timeoutMs = 10000;
    size_t maxBytes = 1 << 20;   // response cap (from the Tap's limits)
};
struct HttpResp {
    long status = 0;
    std::string body;
    std::string error;   // non-empty: no response (network, timeout, too large)
};

struct WebService {
    virtual ~WebService() = default;
    // Start a request. `done` may be called on any thread, once.
    virtual void request(const HttpReq& req, std::function<void(HttpResp)> done) = 0;
};

// ── Storage ─────────────────────────────────────────────────────────────
//
// Scopes: "tap:<instance>" (one Tap's own), "doc:<bento>" (shared by the Taps bound to one
// document). Quotas are enforced by the shared syscall code, from the sizes reported here.

struct StorageService {
    virtual ~StorageService() = default;
    virtual bool get(const std::string& scope, const std::string& key, std::string& out) = 0;
    virtual void put(const std::string& scope, const std::string& key, const std::string& value) = 0;
    virtual bool del(const std::string& scope, const std::string& key) = 0;
    // Keys in a scope, sorted; and their total size (keys + values, bytes).
    virtual std::vector<std::string> keys(const std::string& scope) = 0;
    virtual size_t bytes(const std::string& scope) = 0;
    // Files: names are flat ("notes.txt"), checked by the syscall layer.
    virtual bool readFile(const std::string& scope, const std::string& name, std::string& out) = 0;
    virtual void writeFile(const std::string& scope, const std::string& name, const std::string& data) = 0;
    virtual bool deleteFile(const std::string& scope, const std::string& name) = 0;
    virtual std::vector<std::string> files(const std::string& scope) = 0;   // sorted
    virtual size_t fileBytes(const std::string& scope) = 0;
};

// In memory: tests, conformance, and hosts with nowhere to persist.
struct MemoryStorage : StorageService {
    std::map<std::string, std::map<std::string, std::string>> kv, fs;
    bool get(const std::string& sc, const std::string& k, std::string& out) override;
    void put(const std::string& sc, const std::string& k, const std::string& v) override;
    bool del(const std::string& sc, const std::string& k) override;
    std::vector<std::string> keys(const std::string& sc) override;
    size_t bytes(const std::string& sc) override;
    bool readFile(const std::string& sc, const std::string& n, std::string& out) override;
    void writeFile(const std::string& sc, const std::string& n, const std::string& d) override;
    bool deleteFile(const std::string& sc, const std::string& n) override;
    std::vector<std::string> files(const std::string& sc) override;
    size_t fileBytes(const std::string& sc) override;
};

// A directory on disk: <root>/<scope>/kv/<key> and <root>/<scope>/files/<name>.
struct DirStorage : MemoryStorage {
    std::string root;
    explicit DirStorage(std::string r);
    void put(const std::string& sc, const std::string& k, const std::string& v) override;
    bool del(const std::string& sc, const std::string& k) override;
    void writeFile(const std::string& sc, const std::string& n, const std::string& d) override;
    bool deleteFile(const std::string& sc, const std::string& n) override;
private:
    void load();
};

// ── Compute ─────────────────────────────────────────────────────────────

struct ComputeService {
    virtual ~ComputeService() = default;
    // In-place complex FFT, n = re.size() = im.size(), a power of two. Inverse scales by 1/n.
    virtual void fft(std::vector<float>& re, std::vector<float>& im, bool inverse) = 0;
};

// Radix-2, computed in double and rounded to float: the same bits as the Java port.
struct BuiltinCompute : ComputeService {
    void fft(std::vector<float>& re, std::vector<float>& im, bool inverse) override;
};

// ── Google ──────────────────────────────────────────────────────────────
//
// Operations, with string arguments, answered with JSON text:
//   chat.spaces   {}                         → [{"id","name","type","last","unread"}]
//   chat.messages {"space","n"}              → [{"id","text","sender","mine","time"}]
//   chat.send     {"space","text"}           → {"id","time"}
//   calendar.events {"from","to"} (epoch s)  → [{"id","title","start","end","where"}]
// `account()` is the signed-in account ("" when nobody is signed in).

struct GoogleResult {
    int status = 0;          // 0 ok; else an ior (E_DENIED not signed in, E_NET, E_HTTP...)
    std::string json;
    std::string error;
};

struct GoogleService {
    virtual ~GoogleService() = default;
    virtual bool provides(const std::string& group) = 0;   // "google.chat", "google.calendar"
    virtual std::string account() = 0;
    // `done` may be called on any thread, once.
    virtual void call(const std::string& op, const std::map<std::string, std::string>& args,
                      std::function<void(GoogleResult)> done) = 0;
};

// ── System ──────────────────────────────────────────────────────────────

struct CpuTicks {
    std::vector<uint64_t> busy, total;   // per core, cumulative
};
struct ProcRow {
    std::string name;
    double cpuSec = 0;    // cumulative CPU seconds
    double mem = 0;       // resident bytes
    int pid = 0;
};

struct SystemService {
    virtual ~SystemService() = default;
    // Groups: "system.dev", ".cpu", ".mem", ".power", ".disk", ".net", ".wifi", ".proc".
    virtual bool provides(const std::string& group) = 0;
    // Text readings: dev.host dev.os dev.model dev.chip net.ip net.if wifi.ssid.
    virtual std::string text(const std::string& key) = 0;
    // Numbers: uptime loadavg thermal mem.total mem.used swap.used batt.pct batt.charging
    // on.ac batt.mins disk.total disk.free wifi.rssi wifi.on. NaN if unknown.
    virtual double number(const std::string& key) = 0;
    virtual CpuTicks cpu() = 0;
    virtual void netCounters(uint64_t& rx, uint64_t& tx) = 0;
    virtual std::vector<ProcRow> procs() = 0;
    virtual double wallSec() = 0;   // for CPU% of processes
};

// The services a host offers. A null pointer: not provided.
struct Services {
    std::shared_ptr<Clock> clock;
    std::shared_ptr<WebService> web;
    std::shared_ptr<StorageService> storage;
    std::shared_ptr<ComputeService> compute;
    std::shared_ptr<GoogleService> google;
    std::shared_ptr<SystemService> system;
    uint32_t seed = 0;   // 0: seeded from the clock
};

// Providers for the desktop build.
std::shared_ptr<WebService> curlWeb();
std::shared_ptr<SystemService> nativeSystem();   // macOS; null elsewhere

}  // namespace taphost
