#include "tap_host.h"
#include "host/text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace fs = std::filesystem;
using tapforth::Trap;

namespace taphost {

// An action argument's key or value, form-decoded: "+" is a space and "%XX" the byte XX (so UTF-8
// text arrives as its bytes). A "%" not followed by two hex digits stays as it is.
static int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static std::string formDecode(const std::string& s) {
    if (s.find_first_of("%+") == std::string::npos) return s;
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c == '+') {
            out += ' ';
        } else if (c == '%' && i + 2 < s.size() && hexDigit(s[i + 1]) >= 0 && hexDigit(s[i + 2]) >= 0) {
            out += (char) (hexDigit(s[i + 1]) * 16 + hexDigit(s[i + 2]));
            i += 2;
        } else {
            out += c;
        }
    }
    return out;
}

// ── Values and sinks ────────────────────────────────────────────────────

std::string Value::text() const {
    if (t == Str) return s;
    if (t == Int) return std::to_string(i);
    return text::g(f, 6);
}

std::string tapLines(const std::vector<Change>& changes) {
    std::string out;
    for (auto& [name, v] : changes) {
        std::string text = v.text();
        // A tap line is one line: newlines in a string value are flattened.
        std::replace(text.begin(), text.end(), '\n', ' ');
        out += name + "=" + text + "\n";
    }
    return out + "@commit\n";
}

void LineSink::apply(const std::vector<Change>& changes) {
    std::fputs(tapLines(changes).c_str(), stdout);
    std::fflush(stdout);
}

// ── Tap Limits ──────────────────────────────────────────────────────────

const std::vector<std::string>& TapLimits::names() {
    static const std::vector<std::string> n = {
        "fuel", "fuelPerSec", "data", "code", "dstack", "rstack", "fstack", "handles", "strBytes",
        "heapBytes", "timers", "minIntervalMs", "logPerSec", "faults", "httpInflight", "httpPerMin",
        "httpBytes", "httpTimeoutMs", "kvKeys", "kvBytes", "files", "fileBytes", "writesPerMin",
        "googleInflight", "googlePerMin", "fftMax"};
    return n;
}

int64_t* TapLimits::field(const std::string& n) {
    return const_cast<int64_t*>(static_cast<const TapLimits*>(this)->field(n));
}

const int64_t* TapLimits::field(const std::string& n) const {
    if (n == "fuel") return &fuel;
    if (n == "fuelPerSec") return &fuelPerSec;
    if (n == "data") return &data;
    if (n == "code") return &code;
    if (n == "dstack") return &dstack;
    if (n == "rstack") return &rstack;
    if (n == "fstack") return &fstack;
    if (n == "handles") return &handles;
    if (n == "strBytes") return &strBytes;
    if (n == "heapBytes") return &heapBytes;
    if (n == "timers") return &timers;
    if (n == "minIntervalMs") return &minIntervalMs;
    if (n == "logPerSec") return &logPerSec;
    if (n == "faults") return &faults;
    if (n == "httpInflight") return &httpInflight;
    if (n == "httpPerMin") return &httpPerMin;
    if (n == "httpBytes") return &httpBytes;
    if (n == "httpTimeoutMs") return &httpTimeoutMs;
    if (n == "kvKeys") return &kvKeys;
    if (n == "kvBytes") return &kvBytes;
    if (n == "files") return &files;
    if (n == "fileBytes") return &fileBytes;
    if (n == "writesPerMin") return &writesPerMin;
    if (n == "googleInflight") return &googleInflight;
    if (n == "googlePerMin") return &googlePerMin;
    if (n == "fftMax") return &fftMax;
    return nullptr;
}

bool TapLimits::read(const tj::Value& obj, std::string& err) {
    if (!obj.isObj()) { err = "\"limits\" must be an object"; return false; }
    for (auto& [k, v] : obj.o) {
        int64_t* f = field(k);
        if (!f) { err = "unknown limit \"" + k + "\""; return false; }
        if (!v.isNum() || v.n < 0) { err = "limit \"" + k + "\" must be a number >= 0"; return false; }
        *f = v.n >= 9.0e18 ? INT64_MAX : (int64_t) v.n;
    }
    return true;
}

TapLimits TapLimits::capped(const TapLimits& ceiling) const {
    TapLimits out = *this;
    for (auto& n : names()) *out.field(n) = std::min(*field(n), *ceiling.field(n));
    // minIntervalMs is a floor: the host's is the least a Tap may have.
    out.minIntervalMs = std::max(minIntervalMs, ceiling.minIntervalMs);
    return out;
}

tapforth::Limits TapLimits::vmLimits() const {
    tapforth::Limits l;
    l.dataBytes = (uint32_t) std::min<int64_t>(data, 1 << 26);
    l.codeBytes = (uint32_t) std::min<int64_t>(code, 1 << 26);
    l.dstack = (int) std::max<int64_t>(1, std::min<int64_t>(dstack, 65536));
    l.rstack = (int) std::max<int64_t>(2, std::min<int64_t>(rstack, 65536));
    l.fstack = (int) std::max<int64_t>(1, std::min<int64_t>(fstack, 65536));
    l.fuel = (uint64_t) fuel;
    return l;
}

TapLimits TapLimits::hostCeiling() {
    TapLimits c;
    c.fuel = 5000000; c.fuelPerSec = 20000000;
    c.data = 262144; c.code = 262144; c.dstack = 1024; c.rstack = 256; c.fstack = 64;
    c.handles = 4096; c.strBytes = 65536; c.heapBytes = 4 << 20;
    c.timers = 64; c.minIntervalMs = 10; c.logPerSec = 100; c.faults = 20;
    c.httpInflight = 8; c.httpPerMin = 600; c.httpBytes = 4 << 20; c.httpTimeoutMs = 30000;
    c.kvKeys = 1024; c.kvBytes = 1 << 20; c.files = 256; c.fileBytes = 4 << 20; c.writesPerMin = 600;
    c.googleInflight = 4; c.googlePerMin = 120; c.fftMax = 65536;
    return c;
}

bool Rate::allow(double now, double windowMs, int64_t max) {
    while (!at.empty() && at.front() <= now - windowMs) at.pop_front();
    if ((int64_t) at.size() >= max) return false;
    at.push_back(now);
    return true;
}

// ── Capability groups and services ──────────────────────────────────────

std::string serviceOf(const std::string& g) {
    if (g == "core" || g == "str") return "core";
    size_t dot = g.find('.');
    return dot == std::string::npos ? g : g.substr(0, dot);
}

std::string canonicalGroup(const std::string& g) {
    static const std::map<std::string, std::string> legacy = {
        {"net.http", "web.http"}, {"json", "web.json"}, {"dev", "system.dev"}, {"cpu", "system.cpu"},
        {"mem", "system.mem"}, {"power", "system.power"}, {"disk", "system.disk"},
        {"net.if", "system.net"}, {"wifi", "system.wifi"}, {"proc", "system.proc"}};
    auto it = legacy.find(g);
    return it == legacy.end() ? g : it->second;
}

static bool knownGroup(const std::string& g) {
    static const char* groups[] = {
        "core", "str", "web.http", "web.json", "storage.kv", "storage.doc", "storage.file",
        "compute.vec", "compute.fft", "google.account", "google.chat", "google.calendar", "google.photos",
        "system.dev", "system.cpu", "system.mem", "system.power", "system.disk", "system.net",
        "system.wifi", "system.proc", "system.loc", "media.session", "notify.feed", "audio.volume", "sensor.env",
        "speech.say", "speech.listen", "xr.head", "xr.hand", "xr.room"};
    for (auto* x : groups) if (g == x) return true;
    return false;
}

bool TapHost::provides(const std::string& g) const {
    std::string s = serviceOf(g);
    if (s == "core") return true;
    if (g == "web.json" || g == "compute.vec") return true;   // pure, built in
    if (s == "web") return services_.web != nullptr;
    if (s == "storage") return services_.storage != nullptr;
    if (s == "compute") return services_.compute != nullptr;
    if (s == "google") return services_.google && (g == "google.account" || services_.google->provides(g));
    if (s == "system") return services_.system && services_.system->provides(g);
    if (s == "media") return services_.media && services_.media->provides(g);
    auto k = services_.keyed.find(s);
    if (k != services_.keyed.end()) return k->second && k->second->provides(g);
    return false;
}

// ── Shapes, manifests, bentos ───────────────────────────────────────────

static Value::Type typeOf(const std::string& s) {
    if (s == "int" || s == "integer" || s == "enum" || s == "bool") return Value::Int;
    if (s == "string" || s == "text") return Value::Str;
    return Value::Float;
}

static void loadFields(const tj::Value* obj, std::vector<FieldDef>& out) {
    if (!obj || !obj->isObj()) return;
    for (auto& [name, def] : obj->o) {
        FieldDef f;
        f.name = name;
        f.type = typeOf(def.isStr() ? def.s : def.str("type", "float"));
        f.unit = def.isObj() ? def.str("unit") : "";
        out.push_back(f);
    }
}

bool Shape::load(const std::string& path, std::string& err) {
    tj::Value v;
    if (!tj::parseFile(path, v, &err)) return false;
    return parse(v, path, err);
}

bool Shape::parse(const tj::Value& v, const std::string& where, std::string& err) {
    id = v.str("shape");
    version = (int) v.num("version", 1);
    maxHz = v.num("max_hz", 0);
    loadFields(v.get("fields"), fields);
    if (auto* lists = v.get("lists"); lists && lists->isObj()) {
        for (auto& [name, def] : lists->o) {
            ListDef l;
            l.name = name;
            l.capacity = (int) def.num("capacity", 8);
            loadFields(def.get("fields"), l.fields);
            this->lists.push_back(l);
        }
    }
    if (auto* acts = v.get("actions")) {
        if (acts->isArr()) for (auto& a : acts->a) actions.push_back(a.s);
        else if (acts->isObj()) for (auto& [n, _] : acts->o) actions.push_back(n);
    }
    if (id.empty()) { err = where + ": no \"shape\" id"; return false; }
    return true;
}

bool Manifest::load(const std::string& d, std::string& err) {
    dir = d;
    tj::Value v;
    if (!tj::parseFile(d + "/tap.json", v, &err)) return false;
    return parse(v, d + "/tap.json", err);
}

bool Manifest::parse(const tj::Value& v, const std::string& where, std::string& err) {
    tap = v.str("tap");
    version = v.str("version");
    implements = v.str("implements");
    source = v.str("source", "main.fs");
    if (auto* c = v.get("caps"); c && c->isObj()) {
        for (auto& [raw, opts] : c->o) {
            std::string name = canonicalGroup(raw);
            caps[name] = opts;
            if (name == "web.http")
                if (auto* hs = opts.get("hosts"); hs && hs->isArr())
                    for (auto& h : hs->a) httpHosts.push_back(h.s);
        }
    }
    if (auto* c = v.get("config"); c && c->isObj()) {
        for (auto& [name, def] : c->o) {
            ConfigDef cd{name, def.str("type", "float"), {}};
            if (auto* dv = def.get("default")) cd.def = *dv;
            config.push_back(cd);
        }
    }
    // "budget" is the proof of concept's spelling of a few limits.
    if (auto* b = v.get("budget"); b && b->isObj()) {
        if (b->get("fuel")) limits.fuel = (int64_t) b->num("fuel");
        if (b->get("data")) limits.data = (int64_t) b->num("data");
        if (b->get("code")) limits.code = (int64_t) b->num("code");
        if (b->get("inflight")) limits.httpInflight = (int64_t) b->num("inflight");
    }
    if (auto* l = v.get("limits"))
        if (!limits.read(*l, err)) { err = where + ": " + err; return false; }
    if (tap.empty()) { err = where + ": no \"tap\" name"; return false; }
    return true;
}

bool Manifest::grants(const std::string& group) const {
    if (group == "core" || group == "str") return true;   // every Tap gets these
    if (caps.count(group)) return true;
    // google.account comes with any other google group.
    if (group == "google.account")
        for (auto& [g, _] : caps) if (serviceOf(g) == "google") return true;
    return false;
}

bool Bento::load(const std::string& path, std::string& err) {
    tj::Value v;
    if (!tj::parseFile(path, v, &err)) return false;
    dir = fs::path(path).parent_path().string();
    if (dir.empty()) dir = ".";
    id = v.str("id", fs::path(dir).filename().string());
    auto rel = [&](const std::string& p) { return p.empty() ? p : (fs::path(dir) / p).lexically_normal().string(); };
    doc = rel(v.str("doc"));
    shapesDir = rel(v.str("shapes", "shapes"));
    tapsDir = rel(v.str("taps", "taps"));
    if (auto* n = v.get("needs"); n && n->isObj()) {
        for (auto& [inst, def] : n->o) {
            Binding b;
            b.instance = inst;
            b.shape = def.str("shape");
            b.tap = def.str("tap");
            if (auto* c = def.get("config"); c && c->isObj())
                for (auto& [k, cv] : c->o) b.config[k] = cv;
            needs.push_back(b);
        }
    }
    return true;
}

// ── Handles ─────────────────────────────────────────────────────────────

Cell Handles::make(HandleEntry e) {
    if (live_ >= maxLive) throw Trap(tapforth::E_NOMEM, "too many live handles");
    if (bytes_ + e.bytes > maxBytes) throw Trap(tapforth::E_NOMEM, "heap limit reached");
    uint32_t idx;
    if (!free_.empty()) { idx = free_.back(); free_.pop_back(); }
    else {
        if (slots_.size() >= 0xFFFF) throw Trap(tapforth::E_NOMEM, "handle table full");
        idx = (uint32_t) slots_.size();
        slots_.emplace_back();
    }
    uint8_t gen = (uint8_t) (slots_[idx].gen + 1);
    e.gen = gen;
    e.live = true;
    e.kept = false;
    slots_[idx] = std::move(e);
    live_++;
    bytes_ += slots_[idx].bytes;
    frame_.push_back(idx);
    return (Cell) (((uint32_t) slots_[idx].type << 24) | ((uint32_t) gen << 16) | idx);
}

HandleEntry& Handles::get(Cell h, uint8_t type) {
    uint32_t u = (uint32_t) h, idx = u & 0xFFFF;
    uint8_t ty = (uint8_t) (u >> 24), gen = (uint8_t) ((u >> 16) & 0xFF);
    if (idx >= slots_.size() || !slots_[idx].live || slots_[idx].gen != gen)
        throw Trap(tapforth::E_STALE, "stale or invalid handle");
    if (ty != type || slots_[idx].type != type) throw Trap(tapforth::E_TYPE, "wrong handle type");
    return slots_[idx];
}

void Handles::keep(Cell h) {
    uint32_t u = (uint32_t) h, idx = u & 0xFFFF;
    if (idx < slots_.size() && slots_[idx].live && slots_[idx].gen == (uint8_t) ((u >> 16) & 0xFF))
        slots_[idx].kept = true;
}

void Handles::drop(uint32_t idx) {
    uint8_t gen = slots_[idx].gen;
    bytes_ -= slots_[idx].bytes;
    slots_[idx] = HandleEntry();
    slots_[idx].gen = gen;
    free_.push_back(idx);
    live_--;
}

void Handles::release(Cell h) {
    uint32_t u = (uint32_t) h, idx = u & 0xFFFF;
    if (idx < slots_.size() && slots_[idx].live && slots_[idx].gen == (uint8_t) ((u >> 16) & 0xFF)) drop(idx);
}

void Handles::endFrame() {
    for (uint32_t idx : frame_)
        if (idx < slots_.size() && slots_[idx].live && !slots_[idx].kept) drop(idx);
    frame_.clear();
}

// ── Tap ─────────────────────────────────────────────────────────────────

const FieldDef* Tap::field(int fid, int* listIndex) const {
    if (fid >= 0 && fid < (int) shape.fields.size()) {
        if (listIndex) *listIndex = -1;
        return &shape.fields[fid];
    }
    int li = fid / 0x100 - 1, fi = fid % 0x100;
    if (fid >= 0x100 && li < (int) shape.lists.size() && fi < (int) shape.lists[li].fields.size()) {
        if (listIndex) *listIndex = li;
        return &shape.lists[li].fields[fi];
    }
    return nullptr;
}

void Tap::emit(int fid, int index, Value v) {
    int li = -1;
    const FieldDef* f = field(fid, &li);
    if (!f) throw Trap(tapforth::E_RANGE, "no field id " + std::to_string(fid));
    std::string name;
    if (li < 0) {
        if (index >= 0) throw Trap(tapforth::E_TYPE, "field '" + f->name + "' is not a list item");
        name = instance + "." + f->name;
    } else {
        if (index < 0 || index >= shape.lists[li].capacity)
            throw Trap(tapforth::E_RANGE, "list '" + shape.lists[li].name + "' index " + std::to_string(index) +
                       " outside capacity " + std::to_string(shape.lists[li].capacity));
        name = instance + "." + shape.lists[li].name + "." + std::to_string(index) + "." + f->name;
    }
    // Numbers convert between int and float; a number into a string field is formatted; a
    // string into a number field is a type error (the Shape is the contract).
    if (f->type == Value::Str && v.t != Value::Str) v = Value::S(v.text());
    else if (f->type != Value::Str && v.t == Value::Str)
        throw Trap(tapforth::E_TYPE, "field '" + f->name + "' is a number, got a string");
    else if (f->type == Value::Int && v.t == Value::Float) v = Value::I((int64_t) std::llround(v.f));
    else if (f->type == Value::Float && v.t == Value::Int) v = Value::F((double) v.i);
    pending[name] = std::move(v);
}

void Tap::commit() {
    double now = host->nowMs();
    if (shape.maxHz > 0) {
        double minGap = 1000.0 / shape.maxHz;
        if (now - lastCommitMs < minGap) {   // too soon: hold the frame, the host commits it later
            commitDue = lastCommitMs + minGap;
            return;
        }
    }
    commitDue = -1;
    lastCommitMs = now;
    std::vector<Change> frame;
    for (auto& [n, v] : pending) frame.emplace_back(n, v);
    pending.clear();
    frame.emplace_back(instance + "._ok", Value::I(frameErr ? 0 : 1));
    frame.emplace_back(instance + "._err", Value::S(frameErr ? frameErrText : ""));
    frame.emplace_back(instance + "._ts", Value::I(host->services().clock->epoch()));
    frameErr = false;
    frameErrText.clear();
    host->publish(*this, std::move(frame));
}

Cell Tap::str(const std::string& s) {
    if ((int64_t) s.size() > limits.strBytes)
        throw Trap(tapforth::E_NOMEM, "string of " + std::to_string(s.size()) + " bytes is over strBytes");
    HandleEntry e;
    e.type = H_STR;
    e.s = s;
    e.bytes = s.size();
    return handles.make(std::move(e));
}

void Tap::charge(int64_t units) {
    if (units <= 0) return;
    if ((uint64_t) units > vm->fuel) {
        vm->fuel = 0;
        throw Trap(tapforth::E_FUEL, "out of fuel");
    }
    vm->fuel -= (uint64_t) units;
}

// ── Host ────────────────────────────────────────────────────────────────

Registry& defaultRegistry() {
    static Registry r = [] {
        Registry x;
        registerCore(x);
        registerJson(x);
        registerHttp(x);
        registerStorage(x);
        registerCompute(x);
        registerGoogle(x);
        registerSystem(x);
        registerMedia(x);
        registerKeyed(x);
        return x;
    }();
    return r;
}

static Services desktopServices() {
    Services s;
    s.clock = std::make_shared<RealClock>();
    s.web = curlWeb();
    s.compute = std::make_shared<BuiltinCompute>();
    s.system = nativeSystem();
    return s;
}

TapHost::TapHost(Sink& sink, HostOptions opt) : TapHost(sink, opt, desktopServices()) {}

TapHost::TapHost(Sink& sink, HostOptions opt, Services services)
    : sink_(sink), opt_(opt), services_(std::move(services)) {
    if (!services_.clock) services_.clock = std::make_shared<RealClock>();
    uint32_t seed = services_.seed ? services_.seed : (uint32_t) (services_.clock->epoch() * 2654435761u) | 1u;
    rng_ = Rng(seed);
}

TapHost::~TapHost() {
    // Providers may call back from their own threads: stop them while the inbox still exists.
    // (A provider shared with something else must stop calling back once the host is gone.)
    services_.web.reset();
    services_.google.reset();
}

void TapHost::event(Tap& t, const std::string& kind, int level, const std::string& text) {
    HostEvent e{t.instance, kind, text, level};
    if (onEvent) { onEvent(e); return; }
    static const char* names[] = {"debug", "info", "warn", "error"};
    if (level <= 0 && !opt_.verbose) return;
    std::fprintf(stderr, "[%s %s] %s\n", t.instance.c_str(), names[std::clamp(level, 0, 3)], text.c_str());
}

void TapHost::log(Tap& t, int level, const std::string& msg) {
    if (!t.logRate.allow(nowMs(), 1000, t.limits.logPerSec)) {
        t.logsDropped++;
        return;
    }
    event(t, "log", level, msg);
}

bool TapHost::loadBento(const Bento& b) {
    bool ok = true;
    for (auto& need : b.needs) {
        std::string shapeId = need.shape.substr(0, need.shape.find('@'));
        Shape shape;
        std::string err;
        if (!shape.load(b.shapesDir + "/" + shapeId + ".json", err)) {
            errors_.push_back(need.instance + ": " + err);
            ok = false;
            continue;
        }
        if (!loadTap(need.instance, b.tapsDir + "/" + need.tap, shape, need.config, "doc:" + b.id)) ok = false;
    }
    return ok;
}

bool TapHost::loadTap(const std::string& instance, const std::string& tapDir, const Shape& shape,
                      const std::map<std::string, tj::Value>& config, const std::string& docScope) {
    auto tap = std::make_unique<Tap>();
    Tap& t = *tap;
    t.host = this;
    t.instance = instance;
    t.docScope = docScope;
    t.shape = shape;
    std::string err;
    if (!t.manifest.load(tapDir, err)) { errors_.push_back(instance + ": " + err); return false; }
    std::string want = shape.id + "@" + std::to_string(shape.version);
    std::string impl = t.manifest.implements;
    size_t at = impl.find('@');
    std::string implId = impl.substr(0, at);
    std::string implVer = at == std::string::npos ? "" : impl.substr(at + 1, impl.find('.', at) - at - 1);
    if (implId != shape.id || implVer != std::to_string(shape.version)) {
        errors_.push_back(instance + ": tap '" + t.manifest.tap + "' implements " + impl + ", binding needs " + want);
        return false;
    }
    // Every capability group must be one this host knows and provides: a Tap never runs
    // without the backend it declared.
    for (auto& [g, _] : t.manifest.caps) {
        if (!knownGroup(g)) {
            errors_.push_back(instance + ": unknown capability group \"" + g + "\"");
            return false;
        }
        if (!provides(g)) {
            errors_.push_back(instance + ": needs service \"" + serviceOf(g) + "\" (" + g +
                              "), which this host does not provide");
            return false;
        }
    }
    t.limits = t.manifest.limits.capped(opt_.ceiling);
    t.handles.maxLive = (size_t) t.limits.handles;
    t.handles.maxBytes = (size_t) t.limits.heapBytes;

    // Config: manifest defaults, overridden by the binding.
    for (auto& cd : t.manifest.config) t.config[cd.name] = cd.def;
    for (auto& [k, v] : config) t.config[k] = v;

    t.vm = std::make_unique<Vm>(t.limits.vmLimits());
    Tap* tp = &t;
    t.vm->stringLiteral = [tp](uint16_t k) -> Cell {
        return k < tp->image.strings.size() ? tp->str(tp->image.strings[k]) : 0;
    };

    // What the compiler may use: the Shape's fields, lists and actions; the config; and the
    // host's constants (units, styles, methods).
    tapforth::CompileHost ch;
    using C = tapforth::CompileHost::Const;
    auto ci = [&](const std::string& n, Cell v) { ch.constants[n] = C{C::Int, v, 0, {}}; };
    for (size_t k = 0; k < shape.fields.size(); k++) ci("#" + shape.fields[k].name, (Cell) k);
    for (size_t li = 0; li < shape.lists.size(); li++) {
        ci("#" + shape.lists[li].name, (Cell) li);
        ci("#" + shape.lists[li].name + ".cap", shape.lists[li].capacity);
        for (size_t fi = 0; fi < shape.lists[li].fields.size(); fi++)
            ci("#" + shape.lists[li].name + "." + shape.lists[li].fields[fi].name, Shape::itemFid((int) li, (int) fi));
    }
    for (size_t k = 0; k < shape.actions.size(); k++) ci("act:" + shape.actions[k], (Cell) k);
    for (auto& [name, v] : t.config) {
        std::string type = "float";
        for (auto& cd : t.manifest.config) if (cd.name == name) type = cd.type;
        if (type == "string" || v.isStr()) ch.constants["cfg:" + name] = C{C::Str, 0, 0, v.isStr() ? v.s : ""};
        else if (type == "int") ci("cfg:" + name, (Cell) v.n);
        else ch.constants["cfg:" + name] = C{C::Float, 0, (float) v.n, {}};
    }
    const char* units[] = {"none", "pct", "bytes", "Bps", "degC", "s", "kmh", "mm", "hPa", "mins"};
    for (int k = 0; k < (int) (sizeof units / sizeof *units); k++) ci(std::string("u:") + units[k], k);
    ci("st:short", 0); ci("st:long", 1); ci("st:value", 2);
    ci("t:hm", 0); ci("t:hms", 1); ci("t:date", 2); ci("t:dow", 3); ci("t:rel", 4);
    ci("GET", 0); ci("POST", 1);
    ci("l:debug", 0); ci("l:info", 1); ci("l:warn", 2); ci("l:error", 3);
    ci("sort:cpu", 0); ci("sort:mem", 1);

    Registry& reg = defaultRegistry();
    ch.isSyscall = [&reg](const std::string& n) { return reg.find(n) != nullptr; };
    ch.link = [&reg, tp](const std::string& n, std::function<void(Vm&)>& fn, std::string& e) {
        const SysDef* d = reg.find(n);
        if (!d) { e = "unknown syscall '" + n + "'"; return false; }
        if (!tp->manifest.grants(d->cap)) {
            e = "'" + n + "' needs capability \"" + d->cap + "\", which " + tp->manifest.tap + "/tap.json does not grant";
            return false;
        }
        auto impl = d->fn;
        fn = [tp, impl](Vm& vm) { impl(*tp, vm); };
        return true;
    };
    ch.checkLiteralArg = [tp](const std::string& sys, Cell lit, std::string& e) {
        Value::Type want;
        if (sys == "f>field" || sys == "f>item") want = Value::Float;
        else if (sys == "n>field" || sys == "n>item") want = Value::Int;
        else if (sys == "s>field" || sys == "s>item") want = Value::Str;
        else return true;
        int li = -1;
        const FieldDef* f = tp->field(lit, &li);
        if (!f) { e = sys + ": no field with id " + std::to_string(lit); return false; }
        bool item = sys.find("item") != std::string::npos;
        if (item != (li >= 0)) { e = sys + ": '" + f->name + "' is " + (li >= 0 ? "a list item field" : "not a list item field"); return false; }
        bool numeric = want != Value::Str, fieldNumeric = f->type != Value::Str;
        if (numeric != fieldNumeric) {
            e = sys + ": field '" + f->name + "' is " + (fieldNumeric ? "a number" : "a string") +
                " in " + tp->shape.id + "@" + std::to_string(tp->shape.version);
            return false;
        }
        return true;
    };

    std::string srcPath = tapDir + "/" + t.manifest.source;
    std::ifstream in(srcPath, std::ios::binary);
    if (!in) { errors_.push_back(instance + ": cannot read " + srcPath); return false; }
    std::stringstream ss;
    ss << in.rdbuf();
    try {
        tapforth::Compiler comp(*t.vm, t.image, ch);
        comp.compile(ss.str());
        t.handles.endFrame();
        uint32_t mainXt;
        if (!comp.find("main", mainXt)) {
            errors_.push_back(instance + ": " + srcPath + " defines no 'main'");
            return false;
        }
        taps_.push_back(std::move(tap));
        event(t, "log", 1, "loaded " + t.manifest.tap + " " + t.manifest.version + " as " + want + " (" +
                  std::to_string(t.image.code.size()) + " bytes code, " + std::to_string(t.vm->here) +
                  " bytes data, " + std::to_string(t.image.imports.size()) + " syscalls)");
        budgetLeft(t);
        invoke(t, mainXt);
    } catch (const tapforth::CompileError& e) {
        errors_.push_back(instance + ": " + srcPath + ":" + std::to_string(e.line) + ": " + e.msg);
        return false;
    } catch (const Trap& e) {
        errors_.push_back(instance + ": " + srcPath + ": top-level code faulted: " + e.msg);
        return false;
    }
    return true;
}

bool TapHost::budgetLeft(Tap& t) {
    double window = std::floor(nowMs() / 1000.0) * 1000.0;
    if (window != t.fuelWindow) {
        t.fuelWindow = window;
        t.fuelUsed = 0;
    }
    return t.fuelUsed < t.limits.fuelPerSec;
}

void TapHost::invoke(Tap& t, uint32_t xt, const std::function<void(Vm&)>& setup) {
    if (t.disabled) return;
    Vm& vm = *t.vm;
    vm.resetStacks();
    vm.fuel = (uint64_t) t.limits.fuel;
    try {
        if (setup) setup(vm);
        vm.execute(xt);
        if (vm.depth() != 0 && opt_.verbose)
            log(t, 2, "callback left " + std::to_string(vm.depth()) + " cells on the stack");
    } catch (const Trap& e) {
        t.fuelUsed += t.limits.fuel - (int64_t) vm.fuel;
        vm.fuel = 0;
        t.callbacks++;
        t.handles.endFrame();
        fault(t, e.msg, e.code);
        return;
    } catch (const std::exception& e) {
        t.fuelUsed += t.limits.fuel - (int64_t) vm.fuel;
        t.callbacks++;
        t.handles.endFrame();
        fault(t, e.what(), tapforth::E_BADOP);
        return;
    }
    t.fuelUsed += t.limits.fuel - (int64_t) vm.fuel;
    t.callbacks++;
    t.handles.endFrame();
}

void TapHost::fault(Tap& t, const std::string& why, int32_t code) {
    t.faults++;
    t.lastError = why;
    event(t, "fault", 3, std::string("fault (") + tapforth::errName(code) + "): " + why);
    // The values stay as they were; the status says why they may be stale.
    t.pending.clear();
    t.frameErr = true;
    t.frameErrText = tapforth::errName(code);
    t.lastCommitMs = -1e18;
    t.commit();
    if (code == tapforth::E_FUEL)
        for (auto& tm : timers_)
            if (tm.tap == &t) tm.backoff = std::min(tm.backoff * 2, 8);
    if ((int64_t) t.faults >= t.limits.faults) {
        t.disabled = true;
        event(t, "disabled", 3, "disabled after " + std::to_string(t.faults) + " faults");
        return;
    }
    if (t.errorXt >= 0 && code != tapforth::E_FUEL) {
        int32_t xt = t.errorXt;
        t.errorXt = -1;   // an error in the error handler must not loop
        invoke(t, (uint32_t) xt, [code](Vm& vm) { vm.push(code); });
        t.errorXt = xt;
    }
}

void TapHost::publish(Tap&, std::vector<Change> frame) {
    std::vector<Change> changed;
    for (auto& c : frame) {
        std::string text = c.second.text();
        auto it = lastSent_.find(c.first);
        if (it != lastSent_.end() && it->second == text) continue;
        lastSent_[c.first] = text;
        changed.push_back(std::move(c));
    }
    if (!changed.empty()) sink_.apply(changed);
}

Cell TapHost::addTimer(Tap& t, uint32_t xt, int64_t ms, bool repeat) {
    if (ms < t.limits.minIntervalMs) ms = t.limits.minIntervalMs;
    int64_t count = 0;
    for (auto& tm : timers_) if (tm.tap == &t) count++;
    if (count >= t.limits.timers) throw Trap(tapforth::E_BUSY, "too many timers");
    Cell id = nextTimer_++;
    timers_.push_back(Timer{id, &t, xt, ms, nowMs() + (double) ms, repeat});
    return id;
}

void TapHost::cancelTimer(Tap& t, Cell id) {
    // A Tap can cancel only its own timers.
    timers_.erase(std::remove_if(timers_.begin(), timers_.end(),
                                 [&](const Timer& x) { return x.id == id && x.tap == &t; }),
                  timers_.end());
}

void TapHost::complete(Tap& t, uint32_t xt, std::function<void(Vm&)> setup, std::function<void()> after) {
    std::lock_guard<std::mutex> g(mu_);
    done_.push_back(Done{&t, xt, std::move(setup), std::move(after)});
}

void TapHost::tick() {
    // 1. Actions from the document first: they are what the user is waiting on. A Tap over
    //    its fuel for this second keeps its actions queued, in order, for the next second.
    std::deque<std::pair<Tap*, std::string>> later;
    while (!actions_.empty()) {
        auto [tap, url] = actions_.front();
        actions_.pop_front();
        if (!budgetLeft(*tap)) { later.emplace_back(tap, url); continue; }
        size_t q = url.find('?');
        std::string name = url.substr(0, q);
        tap->actionArgs.clear();
        if (q != std::string::npos) {
            std::stringstream qs(url.substr(q + 1));
            std::string kv;
            while (std::getline(qs, kv, '&')) {
                size_t eq = kv.find('=');
                tap->actionArgs[formDecode(kv.substr(0, eq))] = eq == std::string::npos ? "" : formDecode(kv.substr(eq + 1));
            }
        }
        for (size_t k = 0; k < tap->shape.actions.size(); k++) {
            if (tap->shape.actions[k] != name) continue;
            auto it = tap->actionXt.find((int) k);
            if (it != tap->actionXt.end()) invoke(*tap, it->second);
        }
        tap->actionArgs.clear();
    }
    actions_.swap(later);

    // 2. Service completions (HTTP, Google), in arrival order.
    std::deque<Done> done;
    {
        std::lock_guard<std::mutex> g(mu_);
        done.swap(done_);
    }
    std::deque<Done> held;
    for (auto& d : done) {
        if (!budgetLeft(*d.tap)) { held.push_back(std::move(d)); continue; }
        if (d.after) d.after();
        invoke(*d.tap, d.xt, d.setup);
    }
    if (!held.empty()) {
        std::lock_guard<std::mutex> g(mu_);
        for (auto it = held.rbegin(); it != held.rend(); ++it) done_.push_front(std::move(*it));
    }

    // 3. Timers. Callbacks may add or cancel timers, so run from a snapshot of due ids. A
    //    Tap over its fuel for this second has its due timers moved to the next second.
    double now = nowMs();
    std::vector<Cell> due;
    for (auto& tm : timers_) if (tm.next <= now) due.push_back(tm.id);
    for (Cell id : due) {
        auto it = std::find_if(timers_.begin(), timers_.end(), [id](const Timer& t) { return t.id == id; });
        if (it == timers_.end()) continue;
        if (!budgetLeft(*it->tap)) {
            it->next = std::floor(now / 1000.0) * 1000.0 + 1000.0;
            it->tap->throttled++;
            event(*it->tap, "throttle", 2, "fuelPerSec spent: timer moved to the next second");
            continue;
        }
        Timer tm = *it;
        if (tm.repeat) it->next = now + (double) (tm.interval * tm.backoff);
        else timers_.erase(it);
        invoke(*tm.tap, tm.xt);
    }

    // 4. Commits held back by max_hz.
    for (auto& t : taps_)
        if (t->commitDue >= 0 && nowMs() >= t->commitDue) t->commit();
}

bool TapHost::action(const std::string& url) {
    const std::string scheme = "tap://";
    if (url.compare(0, scheme.size(), scheme) != 0) return false;
    std::string rest = url.substr(scheme.size());
    size_t slash = rest.find('/');
    if (slash == std::string::npos) return false;
    std::string inst = rest.substr(0, slash);
    for (auto& t : taps_) {
        if (t->instance != inst) continue;
        actions_.emplace_back(t.get(), rest.substr(slash + 1));
        return true;
    }
    return false;
}

void TapHost::setVisible(bool v) {
    if (v == visible_) return;
    visible_ = v;
    for (auto& t : taps_)
        if (t->visibleXt >= 0) invoke(*t, (uint32_t) t->visibleXt, [v](Vm& vm) { vm.push(v ? -1 : 0); });
}

}  // namespace taphost
