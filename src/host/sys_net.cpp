// Web service syscalls: "web.json" (a host-native parser; Taps navigate it by path) and
// "web.http" (asynchronous requests, through the host's WebService, to hosts the manifest
// allows). Also the curl WebService and the kobento-net sink for the desktop build.
#include "tap_host.h"

#include <curl/curl.h>

#include <cmath>
#include <condition_variable>
#include <thread>

using tapforth::Cell;
using tapforth::Trap;
using tapforth::Vm;

namespace taphost {

Cell jsonHandle(Tap& t, std::shared_ptr<tj::Value> root, const tj::Value* node, size_t bytes) {
    HandleEntry e;
    e.type = H_JSON;
    e.jroot = std::move(root);
    e.j = node;
    e.bytes = bytes;
    return t.handles.make(std::move(e));
}

static const tj::Value* jnode(Tap& t, Cell h, std::shared_ptr<tj::Value>* root = nullptr) {
    auto& e = t.handles.get(h, H_JSON);
    if (root) *root = e.jroot;
    return e.j;
}

// Parse `text` into a JSON handle: ( -- j ior ). Charged one fuel per 32 bytes.
void pushJson(Tap& t, Vm& vm, const std::string& text) {
    t.charge((int64_t) text.size() / 32);
    auto root = std::make_shared<tj::Value>();
    bool ok = tj::parse(text, *root);
    vm.push(ok ? jsonHandle(t, root, root.get(), text.size()) : 0);
    vm.push(ok ? 0 : tapforth::E_PARSE);
}

void registerJson(Registry& r) {
    r.add("json-parse", "web.json", "( s -- j ior )", [](Tap& t, Vm& vm) { pushJson(t, vm, t.strOf(vm.pop())); });
    r.add("j@", "web.json", "( j path -- j' ior )", [](Tap& t, Vm& vm) {
        std::string path = t.strOf(vm.pop());
        std::shared_ptr<tj::Value> root;
        const tj::Value* n = jnode(t, vm.pop(), &root);
        const tj::Value* found = n ? n->path(path) : nullptr;
        vm.push(found ? jsonHandle(t, root, found, 0) : 0);
        vm.push(found ? 0 : tapforth::E_NOTFOUND);
    });
    r.add("j>f", "web.json", "( j -- ior ) F: ( -- r )", [](Tap& t, Vm& vm) {
        const tj::Value* n = jnode(t, vm.pop());
        bool ok = n && n->isNum();
        vm.fpush(ok ? (float) n->n : 0.0f);
        vm.push(ok ? 0 : tapforth::E_TYPE);
    });
    r.add("j>n", "web.json", "( j -- n ior )", [](Tap& t, Vm& vm) {
        const tj::Value* n = jnode(t, vm.pop());
        bool ok = n && n->isNum();
        Cell v = 0;
        if (ok) {
            double d = std::round(n->n);
            v = d >= 2147483647.0 ? INT32_MAX : d <= -2147483648.0 ? INT32_MIN : (Cell) d;
        }
        vm.push(v);
        vm.push(ok ? 0 : tapforth::E_TYPE);
    });
    r.add("j>s", "web.json", "( j -- s ior )", [](Tap& t, Vm& vm) {
        const tj::Value* n = jnode(t, vm.pop());
        bool ok = n && n->isStr();
        vm.push(t.str(ok ? n->s : ""));
        vm.push(ok ? 0 : tapforth::E_TYPE);
    });
    r.add("j-len", "web.json", "( j -- n )", [](Tap& t, Vm& vm) {
        const tj::Value* n = jnode(t, vm.pop());
        vm.push(n ? (Cell) (n->isArr() ? n->a.size() : n->isObj() ? n->o.size() : 0) : 0);
    });
    r.add("j-at", "web.json", "( j i -- j' ior )", [](Tap& t, Vm& vm) {
        Cell i = vm.pop();
        std::shared_ptr<tj::Value> root;
        const tj::Value* n = jnode(t, vm.pop(), &root);
        const tj::Value* found = (n && i >= 0) ? n->at((size_t) i) : nullptr;
        vm.push(found ? jsonHandle(t, root, found, 0) : 0);
        vm.push(found ? 0 : tapforth::E_NOTFOUND);
    });
    // The most common line in a Tap, in one call: j@ j>f f>field.
    r.add("jf>field", "web.json", "( j path fid -- ior )", [](Tap& t, Vm& vm) {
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
    r.add("http", "web.http", "( method url -- req ior )", [](Tap& t, Vm& vm) {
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
        e.req->timeoutMs = (long) t.limits.httpTimeoutMs;
        e.req->maxBytes = (size_t) t.limits.httpBytes;
        vm.push(t.handles.make(std::move(e)));
        vm.push(0);
    });
    r.add("req-header", "web.http", "( v k req -- )", [](Tap& t, Vm& vm) {
        auto& e = t.handles.get(vm.pop(), H_REQ);
        std::string k = t.strOf(vm.pop()), v = t.strOf(vm.pop());
        if (e.req->headers.size() >= 32) throw Trap(tapforth::E_NOMEM, "too many headers");
        e.req->headers.emplace_back(k, v);
    });
    r.add("req-body", "web.http", "( s req -- )", [](Tap& t, Vm& vm) {
        auto& e = t.handles.get(vm.pop(), H_REQ);
        e.req->body = t.strOf(vm.pop());
    });
    // ior: 0 sent; E_BUSY over httpInflight or httpPerMin (nothing is sent).
    r.add("send", "web.http", "( xt req -- ior ) xt: ( resp status -- )", [](Tap& t, Vm& vm) {
        auto req = t.handles.get(vm.pop(), H_REQ).req;
        Cell xt = vm.pop();
        if (xt < 0 || (size_t) xt >= vm.code.size() || !vm.isEntry[(size_t) xt])
            throw Trap(tapforth::E_XT, "send: not an execution token");
        t.charge(100);
        if (t.httpInflight >= t.limits.httpInflight) { vm.push(tapforth::E_BUSY); return; }
        if (!t.httpRate.allow(t.host->nowMs(), 60000, t.limits.httpPerMin)) {
            t.host->log(t, 2, "http: httpPerMin reached");
            vm.push(tapforth::E_BUSY);
            return;
        }
        t.httpInflight++;
        Tap* tp = &t;
        TapHost* host = t.host;
        uint32_t x = (uint32_t) xt;
        host->services().web->request(*req, [host, tp, x](HttpResp resp) {
            auto rp = std::make_shared<HttpResp>(std::move(resp));
            host->complete(*tp, x, [tp, rp](Vm& v) {
                HandleEntry e;
                e.type = H_RESP;
                e.resp = rp;
                e.bytes = rp->body.size();
                v.push(tp->handles.make(std::move(e)));
                v.push(rp->error.empty() ? (Cell) rp->status : tapforth::E_NET);
            }, [tp] { tp->httpInflight--; });
        });
        vm.push(0);
    });
    r.add("resp-json", "web.http", "( resp -- j ior )", [](Tap& t, Vm& vm) {
        auto resp = t.handles.get(vm.pop(), H_RESP).resp;
        pushJson(t, vm, resp->body);
    });
    r.add("resp-body", "web.http", "( resp -- s ) cut to strBytes", [](Tap& t, Vm& vm) {
        auto resp = t.handles.get(vm.pop(), H_RESP).resp;
        vm.push(t.str(resp->body.substr(0, (size_t) t.limits.strBytes)));
    });
}

// ── curl ────────────────────────────────────────────────────────────────

namespace {

size_t collect(char* p, size_t s, size_t n, void* ud) {
    auto* resp = static_cast<std::pair<std::string*, size_t>*>(ud);
    if (resp->first->size() + s * n > resp->second) return 0;   // over httpBytes: abort
    resp->first->append(p, s * n);
    return s * n;
}

size_t discard(char*, size_t s, size_t n, void*) { return s * n; }

// One worker thread; requests run in order. Completions go back through `done`.
class CurlWeb : public WebService {
public:
    CurlWeb() {
        curl_global_init(CURL_GLOBAL_DEFAULT);
        worker_ = std::thread([this] { loop(); });
    }
    ~CurlWeb() override {
        {
            std::lock_guard<std::mutex> g(mu_);
            stop_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    void request(const HttpReq& req, std::function<void(HttpResp)> done) override {
        {
            std::lock_guard<std::mutex> g(mu_);
            todo_.emplace_back(req, std::move(done));
        }
        cv_.notify_one();
    }

private:
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::pair<HttpReq, std::function<void(HttpResp)>>> todo_;
    std::thread worker_;
    bool stop_ = false;

    void loop() {
        for (;;) {
            std::pair<HttpReq, std::function<void(HttpResp)>> job;
            {
                std::unique_lock<std::mutex> g(mu_);
                cv_.wait(g, [this] { return stop_ || !todo_.empty(); });
                if (stop_) return;
                job = std::move(todo_.front());
                todo_.pop_front();
            }
            const HttpReq& req = job.first;
            HttpResp resp;
            CURL* c = curl_easy_init();
            if (c) {
                struct curl_slist* hs = nullptr;
                for (auto& [k, v] : req.headers) hs = curl_slist_append(hs, (k + ": " + v).c_str());
                std::pair<std::string*, size_t> sinkTo{&resp.body, req.maxBytes};
                curl_easy_setopt(c, CURLOPT_URL, req.url.c_str());
                curl_easy_setopt(c, CURLOPT_HTTPHEADER, hs);
                curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, req.timeoutMs);
                curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);   // redirects would bypass the host allowlist
                curl_easy_setopt(c, CURLOPT_USERAGENT, "kobento-tap/0.2");
                curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, collect);
                curl_easy_setopt(c, CURLOPT_WRITEDATA, &sinkTo);
                curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
                if (req.method == "POST") curl_easy_setopt(c, CURLOPT_POSTFIELDS, req.body.c_str());
                CURLcode rc = curl_easy_perform(c);
                if (rc == CURLE_OK) curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &resp.status);
                else resp.error = rc == CURLE_WRITE_ERROR ? "response over httpBytes" : curl_easy_strerror(rc);
                curl_slist_free_all(hs);
                curl_easy_cleanup(c);
            } else {
                resp.error = "curl init failed";
            }
            job.second(std::move(resp));
        }
    }
};

}  // namespace

std::shared_ptr<WebService> curlWeb() { return std::make_shared<CurlWeb>(); }

void NetSink::apply(const std::vector<Change>& changes) {
    // Synchronous and short: a LAN device. kobento-net ignores the @commit line today
    // (lines without '=' are skipped), so sending it is forward-compatible.
    CURL* c = curl_easy_init();
    if (!c) return;
    std::string body = tapLines(changes);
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

}  // namespace taphost
