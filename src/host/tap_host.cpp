#include "tap_host.h"

#include <curl/curl.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace fs = std::filesystem;
using tapforth::Trap;

namespace taphost {

// ── Values and sinks ────────────────────────────────────────────────────

std::string Value::text() const {
    if (t == Str) return s;
    if (t == Int) return std::to_string(i);
    char b[32];
    snprintf(b, sizeof b, "%.6g", f);
    return b;
}

static std::string linesOf(const std::vector<Change>& changes) {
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
    std::fputs(linesOf(changes).c_str(), stdout);
    std::fflush(stdout);
}

static size_t discard(char*, size_t s, size_t n, void*) { return s * n; }

void NetSink::apply(const std::vector<Change>& changes) {
    // Synchronous and short: a LAN device. kobento-net ignores the @commit line today
    // (lines without '=' are skipped), so sending it is forward-compatible.
    CURL* c = curl_easy_init();
    if (!c) return;
    std::string body = linesOf(changes);
    struct curl_slist* h = curl_slist_append(nullptr, "Content-Type: text/plain");
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, 1500L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, discard);
    CURLcode rc = curl_easy_perform(c);
    if (rc != CURLE_OK) std::fprintf(stderr, "kobento-net: %s: %s\n", url.c_str(), curl_easy_strerror(rc));
    curl_slist_free_all(h);
    curl_easy_cleanup(c);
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
    if (id.empty()) { err = path + ": no \"shape\" id"; return false; }
    return true;
}

bool Manifest::load(const std::string& d, std::string& err) {
    dir = d;
    tj::Value v;
    if (!tj::parseFile(d + "/tap.json", v, &err)) return false;
    tap = v.str("tap");
    version = v.str("version");
    implements = v.str("implements");
    source = v.str("source", "main.fs");
    if (auto* c = v.get("caps"); c && c->isObj()) {
        for (auto& [name, opts] : c->o) {
            caps[name] = opts;
            if (name == "net.http")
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
    if (auto* b = v.get("budget"); b && b->isObj()) {
        limits.fuel = (uint64_t) b->num("fuel", (double) limits.fuel);
        limits.dataBytes = (uint32_t) b->num("data", limits.dataBytes);
        limits.codeBytes = (uint32_t) b->num("code", limits.codeBytes);
        maxInflight = (int) b->num("inflight", maxInflight);
    }
    if (tap.empty()) { err = d + "/tap.json: no \"tap\" name"; return false; }
    return true;
}

bool Manifest::grants(const std::string& cap) const {
    if (cap == "core" || cap == "str") return true;   // every Tap gets these
    return caps.count(cap) > 0;
}

bool Bento::load(const std::string& path, std::string& err) {
    tj::Value v;
    if (!tj::parseFile(path, v, &err)) return false;
    dir = fs::path(path).parent_path().string();
    if (dir.empty()) dir = ".";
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
    if (live_ >= maxLive_) throw Trap(tapforth::E_NOMEM, "too many live handles");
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
    uint32_t idx = (uint32_t) h & 0xFFFF;
    if (idx < slots_.size() && slots_[idx].live) slots_[idx].kept = true;
}

void Handles::release(Cell h) {
    uint32_t u = (uint32_t) h, idx = u & 0xFFFF;
    if (idx < slots_.size() && slots_[idx].live && slots_[idx].gen == (uint8_t) ((u >> 16) & 0xFF)) {
        uint8_t gen = slots_[idx].gen;
        slots_[idx] = HandleEntry();
        slots_[idx].gen = gen;
        free_.push_back(idx);
        live_--;
    }
}

void Handles::endFrame() {
    for (uint32_t idx : frame_) {
        if (idx < slots_.size() && slots_[idx].live && !slots_[idx].kept) {
            uint8_t gen = slots_[idx].gen;
            slots_[idx] = HandleEntry();
            slots_[idx].gen = gen;
            free_.push_back(idx);
            live_--;
        }
    }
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
    frame.emplace_back(instance + "._ts", Value::I((int64_t) std::time(nullptr)));
    frameErr = false;
    frameErrText.clear();
    host->publish(*this, std::move(frame));
}

// ── Host ────────────────────────────────────────────────────────────────

Registry& defaultRegistry() {
    static Registry r = [] {
        Registry x;
        registerCore(x);
        registerJson(x);
        registerHttp(x);
        registerSystem(x);
        return x;
    }();
    return r;
}

TapHost::TapHost(Sink& sink, HostOptions opt) : sink_(sink), opt_(opt) {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    worker_ = std::thread([this] { workerLoop(); });
}

TapHost::~TapHost() {
    {
        std::lock_guard<std::mutex> g(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

double TapHost::nowMs() const {
    using namespace std::chrono;
    static const auto t0 = steady_clock::now();
    return duration<double, std::milli>(steady_clock::now() - t0).count();
}

void TapHost::log(const Tap& t, int level, const std::string& msg) {
    static const char* names[] = {"debug", "info", "warn", "error"};
    if (level <= 0 && !opt_.verbose) return;
    std::fprintf(stderr, "[%s %s] %s\n", t.instance.c_str(), names[std::clamp(level, 0, 3)], msg.c_str());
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
        if (!loadTap(need.instance, b.tapsDir + "/" + need.tap, shape, need.config)) ok = false;
    }
    return ok;
}

bool TapHost::loadTap(const std::string& instance, const std::string& tapDir, const Shape& shape,
                      const std::map<std::string, tj::Value>& config) {
    auto tap = std::make_unique<Tap>();
    Tap& t = *tap;
    t.host = this;
    t.instance = instance;
    t.shape = shape;
    std::string err;
    if (!t.manifest.load(tapDir, err)) { errors_.push_back(instance + ": " + err); return false; }
    std::string want = shape.id + "@" + std::to_string(shape.version);
    std::string impl = t.manifest.implements;
    if (impl.substr(0, impl.find('@')) != shape.id ||
        impl.substr(impl.find('@') + 1, impl.find('.', impl.find('@')) - impl.find('@') - 1) != std::to_string(shape.version)) {
        errors_.push_back(instance + ": tap '" + t.manifest.tap + "' implements " + impl + ", binding needs " + want);
        return false;
    }
    // Config: manifest defaults, overridden by the binding.
    for (auto& cd : t.manifest.config) t.config[cd.name] = cd.def;
    for (auto& [k, v] : config) t.config[k] = v;

    t.vm = std::make_unique<Vm>(t.manifest.limits);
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
    std::ifstream in(srcPath);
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
        invoke(t, mainXt);
        log(t, 1, "loaded " + t.manifest.tap + " " + t.manifest.version + " as " + want + " (" +
                  std::to_string(t.image.code.size()) + " bytes code, " + std::to_string(t.vm->here) +
                  " bytes data, " + std::to_string(t.image.imports.size()) + " syscalls)");
    } catch (const tapforth::CompileError& e) {
        errors_.push_back(instance + ": " + srcPath + ":" + std::to_string(e.line) + ": " + e.msg);
        return false;
    } catch (const Trap& e) {
        errors_.push_back(instance + ": " + srcPath + ": top-level code faulted: " + e.msg);
        return false;
    }
    return true;
}

void TapHost::invoke(Tap& t, uint32_t xt, const std::function<void(Vm&)>& setup) {
    if (t.disabled) return;
    Vm& vm = *t.vm;
    vm.resetStacks();
    try {
        if (setup) setup(vm);
        vm.fuel = t.manifest.limits.fuel;
        vm.execute(xt);
        if (vm.depth() != 0 && opt_.verbose)
            log(t, 2, "callback left " + std::to_string(vm.depth()) + " cells on the stack");
    } catch (const Trap& e) {
        fault(t, e.msg, e.code);
    } catch (const std::exception& e) {
        fault(t, e.what(), tapforth::E_BADOP);
    }
    t.callbacks++;
    t.handles.endFrame();
}

void TapHost::fault(Tap& t, const std::string& why, int32_t code) {
    t.faults++;
    t.lastError = why;
    log(t, 3, std::string("fault (") + tapforth::errName(code) + "): " + why);
    // The values stay as they were; the status says why they may be stale.
    t.pending.clear();
    t.frameErr = true;
    t.frameErrText = tapforth::errName(code);
    t.lastCommitMs = -1e18;
    t.commit();
    if (code == tapforth::E_FUEL)
        for (auto& tm : timers_)
            if (tm.tap == &t) tm.backoff = std::min(tm.backoff * 2, 8);
    if (t.faults >= 20) {
        t.disabled = true;
        log(t, 3, "disabled after 20 faults");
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
    if (ms < 10) ms = 10;
    int count = 0;
    for (auto& tm : timers_) if (tm.tap == &t) count++;
    if (count >= 16) throw Trap(tapforth::E_BUSY, "too many timers");
    Cell id = nextTimer_++;
    timers_.push_back(Timer{id, &t, xt, ms, nowMs() + (double) ms, repeat});
    return id;
}

void TapHost::cancelTimer(Cell id) {
    timers_.erase(std::remove_if(timers_.begin(), timers_.end(), [id](const Timer& t) { return t.id == id; }),
                  timers_.end());
}

int TapHost::sendHttp(Tap& t, std::shared_ptr<HttpReq> req, uint32_t xt) {
    if (t.inflight >= t.manifest.maxInflight) return tapforth::E_BUSY;
    t.inflight++;
    {
        std::lock_guard<std::mutex> g(mu_);
        todo_.push_back(Job{&t, xt, std::move(req), nullptr});
    }
    cv_.notify_one();
    return 0;
}

static size_t collect(char* p, size_t s, size_t n, void* ud) {
    auto* out = static_cast<std::string*>(ud);
    if (out->size() + s * n > 4 * 1024 * 1024) return 0;   // cap at 4 MB
    out->append(p, s * n);
    return s * n;
}

void TapHost::workerLoop() {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> g(mu_);
            cv_.wait(g, [this] { return stop_ || !todo_.empty(); });
            if (stop_) return;
            job = std::move(todo_.front());
            todo_.pop_front();
        }
        auto resp = std::make_shared<HttpResp>();
        CURL* c = curl_easy_init();
        if (c) {
            struct curl_slist* hs = nullptr;
            for (auto& [k, v] : job.req->headers) hs = curl_slist_append(hs, (k + ": " + v).c_str());
            curl_easy_setopt(c, CURLOPT_URL, job.req->url.c_str());
            curl_easy_setopt(c, CURLOPT_HTTPHEADER, hs);
            curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, job.req->timeoutMs);
            curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);   // redirects would bypass the host allowlist
            curl_easy_setopt(c, CURLOPT_USERAGENT, "kobento-tap/0.1");
            curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, collect);
            curl_easy_setopt(c, CURLOPT_WRITEDATA, &resp->body);
            curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
            if (job.req->method == "POST") curl_easy_setopt(c, CURLOPT_POSTFIELDS, job.req->body.c_str());
            CURLcode rc = curl_easy_perform(c);
            if (rc == CURLE_OK) curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &resp->status);
            else resp->error = curl_easy_strerror(rc);
            curl_slist_free_all(hs);
            curl_easy_cleanup(c);
        } else {
            resp->error = "curl init failed";
        }
        job.resp = resp;
        std::lock_guard<std::mutex> g(mu_);
        done_.push_back(std::move(job));
    }
}

void TapHost::tick() {
    // 1. Actions from the document first: they are what the user is waiting on.
    while (!actions_.empty()) {
        auto [tap, url] = actions_.front();
        actions_.pop_front();
        // url is "<action>?query"; the id was resolved when it was queued.
        size_t q = url.find('?');
        std::string name = url.substr(0, q);
        tap->actionArgs.clear();
        if (q != std::string::npos) {
            std::stringstream qs(url.substr(q + 1));
            std::string kv;
            while (std::getline(qs, kv, '&')) {
                size_t eq = kv.find('=');
                tap->actionArgs[kv.substr(0, eq)] = eq == std::string::npos ? "" : kv.substr(eq + 1);
            }
        }
        for (size_t k = 0; k < tap->shape.actions.size(); k++) {
            if (tap->shape.actions[k] != name) continue;
            auto it = tap->actionXt.find((int) k);
            if (it != tap->actionXt.end()) invoke(*tap, it->second);
        }
        tap->actionArgs.clear();
    }

    // 2. Network completions.
    std::deque<Job> done;
    {
        std::lock_guard<std::mutex> g(mu_);
        done.swap(done_);
    }
    for (auto& job : done) {
        Tap& t = *job.tap;
        t.inflight--;
        auto resp = job.resp;
        invoke(t, job.xt, [&t, resp](Vm& vm) {
            HandleEntry e;
            e.type = H_RESP;
            e.resp = resp;
            vm.push(t.handles.make(std::move(e)));
            vm.push(resp->error.empty() ? (Cell) resp->status : tapforth::E_NET);
        });
    }

    // 3. Timers. Callbacks may add or cancel timers, so run from a snapshot of due ids.
    double now = nowMs();
    std::vector<Cell> due;
    for (auto& tm : timers_) if (tm.next <= now) due.push_back(tm.id);
    for (Cell id : due) {
        auto it = std::find_if(timers_.begin(), timers_.end(), [id](const Timer& t) { return t.id == id; });
        if (it == timers_.end()) continue;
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
