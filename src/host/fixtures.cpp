#include "host/fixtures.h"

#include <cmath>

namespace taphost {

void FixtureWeb::request(const HttpReq& req, std::function<void(HttpResp)> done) {
    HttpResp r;
    const tj::Value* rep = replies.get(req.url);
    if (!rep) {
        r.error = "no fixture for " + req.url;
    } else {
        r.status = (long) rep->num("status", 200);
        r.body = rep->str("body");
        r.error = rep->str("error");
        if (r.error.empty() && r.body.size() > req.maxBytes) { r.body.clear(); r.status = 0; r.error = "response over httpBytes"; }
    }
    done(std::move(r));   // synchronously: the host runs it on its next tick
}

bool FixtureGoogle::provides(const std::string& g) {
    const tj::Value* p = answers.get("provides");
    if (!p || !p->isArr()) return g == "google.chat" || g == "google.calendar";
    for (auto& x : p->a) if (x.s == g) return true;
    return false;
}

std::string FixtureGoogle::account() { return answers.str("account"); }

void FixtureGoogle::call(const std::string& op, const std::map<std::string, std::string>& args,
                         std::function<void(GoogleResult)> done) {
    GoogleResult r;
    if (account().empty()) {
        r.status = -1;   // E_DENIED
        r.error = "not signed in";
    } else if (const tj::Value* a = answers.get(op)) {
        r.status = (int) a->num("status", 0);
        if (const tj::Value* j = a->get("json")) r.json = tj::dump(*j);
        r.error = a->str("error");
    } else {
        r.status = -4;   // E_NOTFOUND
        r.error = "no fixture for " + op;
    }
    // The text sent is echoed into the reply's "echo" so a case can see what went out.
    if (op == "chat.send" && r.status == 0) {
        auto it = args.find("text");
        tj::Value v;
        tj::parse(r.json.empty() ? "{}" : r.json, v);
        if (v.isObj() && it != args.end()) {
            tj::Value e;
            e.t = tj::Value::Str;
            e.s = it->second;
            v.o.emplace_back("echo", e);
            r.json = tj::dump(v);
        }
    }
    done(std::move(r));
}

bool FixtureSystem::provides(const std::string& g) {
    const tj::Value* p = spec.get("provides");
    if (!p || !p->isArr()) return g.rfind("system.", 0) == 0;
    for (auto& x : p->a) if (x.s == g) return true;
    return false;
}

std::string FixtureSystem::text(const std::string& k) {
    const tj::Value* t = spec.get("text");
    return t ? t->str(k) : "";
}

double FixtureSystem::number(const std::string& k) {
    const tj::Value* n = spec.get("number");
    const tj::Value* v = n ? n->get(k) : nullptr;
    return v && v->isNum() ? v->n : NAN;
}

static const tj::Value* nth(const tj::Value* arr, size_t& at) {
    if (!arr || !arr->isArr() || arr->a.empty()) return nullptr;
    const tj::Value* v = &arr->a[std::min(at, arr->a.size() - 1)];
    at++;
    return v;
}

CpuTicks FixtureSystem::cpu() {
    CpuTicks c;
    if (const tj::Value* s = nth(spec.get("cpu"), cpuAt))
        for (auto& core : s->a) {
            c.busy.push_back((uint64_t) core.a.at(0).n);
            c.total.push_back((uint64_t) core.a.at(1).n);
        }
    return c;
}

void FixtureSystem::netCounters(uint64_t& rx, uint64_t& tx) {
    rx = tx = 0;
    if (const tj::Value* s = nth(spec.get("net"), netAt)) {
        rx = (uint64_t) s->a.at(0).n;
        tx = (uint64_t) s->a.at(1).n;
    }
}

std::vector<ProcRow> FixtureSystem::procs() {
    std::vector<ProcRow> rows;
    if (const tj::Value* s = nth(spec.get("procs"), procAt))
        for (auto& p : s->a) rows.push_back({p.str("name"), p.num("cpuSec"), p.num("mem"), (int) p.num("pid")});
    return rows;
}

double FixtureSystem::wallSec() {
    const tj::Value* s = nth(spec.get("wall"), wallAt);
    return s ? s->n : 0;
}

Services fixtureServices(const tj::Value& fx, std::shared_ptr<ManualClock>& clock) {
    Services s;
    clock = std::make_shared<ManualClock>();
    if (const tj::Value* c = fx.get("clock")) {
        clock->epoch0 = (int64_t) c->num("epoch", (double) clock->epoch0);
        clock->tz = (int32_t) c->num("tz", 0);
    }
    s.clock = clock;
    s.seed = (uint32_t) fx.num("seed", 1);
    auto want = [&](const char* name) {
        const tj::Value* l = fx.get("services");
        if (!l || !l->isArr()) return true;
        for (auto& x : l->a) if (x.s == name) return true;
        return false;
    };
    if (want("web")) {
        auto w = std::make_shared<FixtureWeb>();
        if (const tj::Value* h = fx.get("http")) w->replies = *h;
        s.web = w;
    }
    if (want("storage")) s.storage = std::make_shared<MemoryStorage>();
    if (want("compute")) s.compute = std::make_shared<BuiltinCompute>();
    if (want("google")) {
        auto g = std::make_shared<FixtureGoogle>();
        if (const tj::Value* h = fx.get("google")) g->answers = *h;
        s.google = g;
    }
    if (want("system")) {
        auto y = std::make_shared<FixtureSystem>();
        if (const tj::Value* h = fx.get("system")) y->spec = *h;
        s.system = y;
    }
    return s;
}

}  // namespace taphost
