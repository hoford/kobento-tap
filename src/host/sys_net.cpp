// Syscall groups "json" (a host-native parser; Taps navigate it by path) and "net.http"
// (asynchronous requests to hosts the manifest allows; TLS and decompression are native).
#include "tap_host.h"

#include <cmath>

using tapforth::Cell;
using tapforth::Trap;
using tapforth::Vm;

namespace taphost {

static Cell jsonHandle(Tap& t, std::shared_ptr<tj::Value> root, const tj::Value* node) {
    HandleEntry e;
    e.type = H_JSON;
    e.jroot = std::move(root);
    e.j = node;
    return t.handles.make(std::move(e));
}

static const tj::Value* jnode(Tap& t, Cell h, std::shared_ptr<tj::Value>* root = nullptr) {
    auto& e = t.handles.get(h, H_JSON);
    if (root) *root = e.jroot;
    return e.j;
}

void registerJson(Registry& r) {
    r.add("json-parse", "json", "( s -- j ior )", [](Tap& t, Vm& vm) {
        auto root = std::make_shared<tj::Value>();
        bool ok = tj::parse(t.strOf(vm.pop()), *root);
        vm.push(ok ? jsonHandle(t, root, root.get()) : 0);
        vm.push(ok ? 0 : tapforth::E_PARSE);
    });
    r.add("j@", "json", "( j path -- j' ior )", [](Tap& t, Vm& vm) {
        std::string path = t.strOf(vm.pop());
        std::shared_ptr<tj::Value> root;
        const tj::Value* n = jnode(t, vm.pop(), &root);
        const tj::Value* found = n ? n->path(path) : nullptr;
        vm.push(found ? jsonHandle(t, root, found) : 0);
        vm.push(found ? 0 : tapforth::E_NOTFOUND);
    });
    r.add("j>f", "json", "( j -- ior ) F: ( -- r )", [](Tap& t, Vm& vm) {
        const tj::Value* n = jnode(t, vm.pop());
        bool ok = n && n->isNum();
        vm.fpush(ok ? (float) n->n : 0.0f);
        vm.push(ok ? 0 : tapforth::E_TYPE);
    });
    r.add("j>n", "json", "( j -- n ior )", [](Tap& t, Vm& vm) {
        const tj::Value* n = jnode(t, vm.pop());
        bool ok = n && n->isNum();
        vm.push(ok ? (Cell) std::llround(n->n) : 0);
        vm.push(ok ? 0 : tapforth::E_TYPE);
    });
    r.add("j>s", "json", "( j -- s ior )", [](Tap& t, Vm& vm) {
        const tj::Value* n = jnode(t, vm.pop());
        bool ok = n && n->isStr();
        vm.push(t.str(ok ? n->s : ""));
        vm.push(ok ? 0 : tapforth::E_TYPE);
    });
    r.add("j-len", "json", "( j -- n )", [](Tap& t, Vm& vm) {
        const tj::Value* n = jnode(t, vm.pop());
        vm.push(n ? (Cell) (n->isArr() ? n->a.size() : n->isObj() ? n->o.size() : 0) : 0);
    });
    r.add("j-at", "json", "( j i -- j' ior )", [](Tap& t, Vm& vm) {
        Cell i = vm.pop();
        std::shared_ptr<tj::Value> root;
        const tj::Value* n = jnode(t, vm.pop(), &root);
        const tj::Value* found = (n && i >= 0) ? n->at((size_t) i) : nullptr;
        vm.push(found ? jsonHandle(t, root, found) : 0);
        vm.push(found ? 0 : tapforth::E_NOTFOUND);
    });
    // The most common line in a Tap, in one call: j@ j>f f>field.
    r.add("jf>field", "json", "( j path fid -- ior )", [](Tap& t, Vm& vm) {
        Cell fid = vm.pop();
        std::string path = t.strOf(vm.pop());
        const tj::Value* n = jnode(t, vm.pop());
        const tj::Value* f = n ? n->path(path) : nullptr;
        if (!f) { vm.push(tapforth::E_NOTFOUND); return; }
        if (!f->isNum()) { vm.push(tapforth::E_TYPE); return; }
        t.emit(fid, -1, Value::F(f->n));
        vm.push(0);
    });
}

// "https://api.example.com:443/path" → "api.example.com"
static std::string hostOf(const std::string& url, std::string& scheme) {
    size_t p = url.find("://");
    if (p == std::string::npos) return {};
    scheme = url.substr(0, p);
    size_t start = p + 3, end = url.find_first_of(":/?#", start);
    return url.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

static bool hostAllowed(const Manifest& m, const std::string& host) {
    for (auto& h : m.httpHosts) {
        if (h == host) return true;
        if (h.size() > 2 && h[0] == '*' && h[1] == '.') {
            std::string suffix = h.substr(1);   // ".example.com"
            if (host.size() > suffix.size() && host.compare(host.size() - suffix.size(), suffix.size(), suffix) == 0)
                return true;
        }
    }
    return false;
}

void registerHttp(Registry& r) {
    r.add("http", "net.http", "( method url -- req ior )", [](Tap& t, Vm& vm) {
        std::string url = t.strOf(vm.pop());
        Cell method = vm.pop();
        std::string scheme, host = hostOf(url, scheme);
        if ((scheme != "https" && scheme != "http") || !hostAllowed(t.manifest, host)) {
            t.host->log(t, 2, "http: host '" + host + "' is not in the manifest's allowlist");
            vm.push(0);
            vm.push(tapforth::E_DENIED);
            return;
        }
        HandleEntry e;
        e.type = H_REQ;
        e.req = std::make_shared<HttpReq>();
        e.req->method = method == 1 ? "POST" : "GET";
        e.req->url = url;
        vm.push(t.handles.make(std::move(e)));
        vm.push(0);
    });
    r.add("req-header", "net.http", "( v k req -- )", [](Tap& t, Vm& vm) {
        auto& e = t.handles.get(vm.pop(), H_REQ);
        std::string k = t.strOf(vm.pop()), v = t.strOf(vm.pop());
        e.req->headers.emplace_back(k, v);
    });
    r.add("req-body", "net.http", "( s req -- )", [](Tap& t, Vm& vm) {
        auto& e = t.handles.get(vm.pop(), H_REQ);
        e.req->body = t.strOf(vm.pop());
    });
    r.add("send", "net.http", "( xt req -- ior ) xt: ( resp status -- )", [](Tap& t, Vm& vm) {
        auto req = t.handles.get(vm.pop(), H_REQ).req;
        Cell xt = vm.pop();
        if (xt < 0 || (size_t) xt >= vm.code.size() || !vm.isEntry[(size_t) xt])
            throw Trap(tapforth::E_XT, "send: not an execution token");
        vm.push(t.host->sendHttp(t, req, (uint32_t) xt));
    });
    r.add("resp-json", "net.http", "( resp -- j ior )", [](Tap& t, Vm& vm) {
        auto resp = t.handles.get(vm.pop(), H_RESP).resp;
        auto root = std::make_shared<tj::Value>();
        bool ok = tj::parse(resp->body, *root);
        vm.push(ok ? jsonHandle(t, root, root.get()) : 0);
        vm.push(ok ? 0 : tapforth::E_PARSE);
    });
    r.add("resp-body", "net.http", "( resp -- s )", [](Tap& t, Vm& vm) {
        auto resp = t.handles.get(vm.pop(), H_RESP).resp;
        vm.push(t.str(resp->body.substr(0, 4096)));
    });
}

}  // namespace taphost
