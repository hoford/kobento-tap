package dev.kobento.tap.host;

import dev.kobento.tap.json.Json;
import dev.kobento.tap.json.JsonValue;
import dev.kobento.tap.vm.Err;
import dev.kobento.tap.vm.Trap;
import dev.kobento.tap.vm.Vm;

// Web service syscalls (src/host/sys_net.cpp): "web.json" (a host-native parser; Taps navigate
// it by path) and "web.http" (asynchronous requests, through the host's WebService, to hosts
// the manifest allows).
public final class SysNet {
    private SysNet() {}

    static int jsonHandle(Tap t, JsonValue node, long bytes) {
        HandleEntry e = new HandleEntry();
        e.type = HandleEntry.H_JSON;
        e.j = node;
        e.bytes = bytes;
        return t.handles.make(e);
    }

    static JsonValue jnode(Tap t, int h) { return t.handles.get(h, HandleEntry.H_JSON).j; }

    // Parse `text` into a JSON handle: ( -- j ior ). Charged one fuel per 32 bytes.
    static void pushJson(Tap t, Vm vm, String text) {
        t.charge((long) text.length() / 32);
        JsonValue root = new JsonValue();
        boolean ok = Json.parse(text, root);
        vm.push(ok ? jsonHandle(t, root, text.length()) : 0);
        vm.push(ok ? 0 : Err.E_PARSE);
    }

    public static void registerJson(Registry r) {
        r.add("json-parse", "web.json", "( s -- j ior )", (t, vm) -> pushJson(t, vm, t.strOf(vm.pop())));
        r.add("j@", "web.json", "( j path -- j' ior )", (t, vm) -> {
            String path = t.strOf(vm.pop());
            JsonValue n = jnode(t, vm.pop());
            JsonValue found = n != null ? n.path(path) : null;
            vm.push(found != null ? jsonHandle(t, found, 0) : 0);
            vm.push(found != null ? 0 : Err.E_NOTFOUND);
        });
        r.add("j>f", "web.json", "( j -- ior ) F: ( -- r )", (t, vm) -> {
            JsonValue n = jnode(t, vm.pop());
            boolean ok = n != null && n.isNum();
            vm.fpush(ok ? (float) n.n : 0.0f);
            vm.push(ok ? 0 : Err.E_TYPE);
        });
        r.add("j>n", "web.json", "( j -- n ior )", (t, vm) -> {
            JsonValue n = jnode(t, vm.pop());
            boolean ok = n != null && n.isNum();
            int v = 0;
            if (ok) {
                double d = cround(n.n);
                v = d >= 2147483647.0 ? Integer.MAX_VALUE : d <= -2147483648.0 ? Integer.MIN_VALUE : (int) d;
            }
            vm.push(v);
            vm.push(ok ? 0 : Err.E_TYPE);
        });
        r.add("j>s", "web.json", "( j -- s ior )", (t, vm) -> {
            JsonValue n = jnode(t, vm.pop());
            boolean ok = n != null && n.isStr();
            vm.push(t.str(ok ? n.s : ""));
            vm.push(ok ? 0 : Err.E_TYPE);
        });
        r.add("j-len", "web.json", "( j -- n )", (t, vm) -> {
            JsonValue n = jnode(t, vm.pop());
            vm.push(n != null ? (n.isArr() ? n.a.size() : n.isObj() ? n.o.size() : 0) : 0);
        });
        r.add("j-at", "web.json", "( j i -- j' ior )", (t, vm) -> {
            int i = vm.pop();
            JsonValue n = jnode(t, vm.pop());
            JsonValue found = (n != null && i >= 0) ? n.at(i) : null;
            vm.push(found != null ? jsonHandle(t, found, 0) : 0);
            vm.push(found != null ? 0 : Err.E_NOTFOUND);
        });
        // The most common line in a Tap, in one call: j@ j>f f>field.
        r.add("jf>field", "web.json", "( j path fid -- ior )", (t, vm) -> {
            int fid = vm.pop();
            String path = t.strOf(vm.pop());
            JsonValue n = jnode(t, vm.pop());
            JsonValue f = n != null ? n.path(path) : null;
            if (f == null) { vm.push(Err.E_NOTFOUND); return; }
            if (!f.isNum()) { vm.push(Err.E_TYPE); return; }
            t.emit(fid, -1, Value.F(f.n));
            vm.push(0);
        });
    }

    // std::round(double): half away from zero.
    static double cround(double x) {
        if (Double.isNaN(x) || Double.isInfinite(x) || Math.abs(x) >= 4503599627370496.0) return x;
        double ax = Math.abs(x);
        double r = Math.floor(ax);
        if (ax - r >= 0.5) r += 1.0;
        return Math.copySign(r, x);
    }

    // "https://api.example.com:443/path" → "api.example.com"; scheme[0] gets "https".
    static String hostOf(String url, String[] scheme) {
        int p = url.indexOf("://");
        if (p < 0) return "";
        scheme[0] = url.substring(0, p);
        int start = p + 3, end = start;
        while (end < url.length() && ":/?#".indexOf(url.charAt(end)) < 0) end++;
        return url.substring(start, end);
    }

    static boolean hostAllowed(Manifest m, String host) {
        for (String h : m.httpHosts) {
            if (h.equals(host)) return true;
            if (h.length() > 2 && h.charAt(0) == '*' && h.charAt(1) == '.') {
                String suffix = h.substring(1);   // ".example.com"
                if (host.length() > suffix.length() && host.endsWith(suffix)) return true;
            }
        }
        return false;
    }

    public static void registerHttp(Registry r) {
        r.add("http", "web.http", "( method url -- req ior )", (t, vm) -> {
            String url = t.strOf(vm.pop());
            int method = vm.pop();
            String[] scheme = {""};
            String host = hostOf(url, scheme);
            if ((!scheme[0].equals("https") && !scheme[0].equals("http")) || !hostAllowed(t.manifest, host)) {
                t.host.log(t, 2, "http: host '" + host + "' is not in the manifest's allowlist");
                vm.push(0);
                vm.push(Err.E_DENIED);
                return;
            }
            HandleEntry e = new HandleEntry();
            e.type = HandleEntry.H_REQ;
            e.req = new HttpReq();
            e.req.method = method == 1 ? "POST" : "GET";
            e.req.url = url;
            e.req.timeoutMs = t.limits.httpTimeoutMs;
            e.req.maxBytes = t.limits.httpBytes;
            vm.push(t.handles.make(e));
            vm.push(0);
        });
        r.add("req-header", "web.http", "( v k req -- )", (t, vm) -> {
            HandleEntry e = t.handles.get(vm.pop(), HandleEntry.H_REQ);
            String k = t.strOf(vm.pop()), v = t.strOf(vm.pop());
            if (e.req.headers.size() >= 32) throw new Trap(Err.E_NOMEM, "too many headers");
            e.req.headers.add(new String[] {k, v});
        });
        r.add("req-body", "web.http", "( s req -- )", (t, vm) -> {
            HandleEntry e = t.handles.get(vm.pop(), HandleEntry.H_REQ);
            e.req.body = t.strOf(vm.pop());
        });
        // ior: 0 sent; E_BUSY over httpInflight or httpPerMin (nothing is sent).
        r.add("send", "web.http", "( xt req -- ior ) xt: ( resp status -- )", (t, vm) -> {
            HttpReq req = t.handles.get(vm.pop(), HandleEntry.H_REQ).req;
            int xt = vm.pop();
            if (xt < 0 || xt >= vm.code.size() || vm.isEntry.get(xt) == 0)
                throw new Trap(Err.E_XT, "send: not an execution token");
            t.charge(100);
            if (t.httpInflight >= t.limits.httpInflight) { vm.push(Err.E_BUSY); return; }
            if (!t.httpRate.allow(t.host.nowMs(), 60000, t.limits.httpPerMin)) {
                t.host.log(t, 2, "http: httpPerMin reached");
                vm.push(Err.E_BUSY);
                return;
            }
            t.httpInflight++;
            final Tap tp = t;
            final TapHost host = t.host;
            final int x = xt;
            host.services().web.request(req, resp -> {
                final HttpResp rp = resp;
                host.complete(tp, x, v -> {
                    HandleEntry e = new HandleEntry();
                    e.type = HandleEntry.H_RESP;
                    e.resp = rp;
                    e.bytes = rp.body.length();
                    v.push(tp.handles.make(e));
                    v.push(rp.error.isEmpty() ? (int) rp.status : Err.E_NET);
                }, () -> tp.httpInflight--);
            });
            vm.push(0);
        });
        r.add("resp-json", "web.http", "( resp -- j ior )", (t, vm) -> {
            HttpResp resp = t.handles.get(vm.pop(), HandleEntry.H_RESP).resp;
            pushJson(t, vm, resp.body);
        });
        r.add("resp-body", "web.http", "( resp -- s ) cut to strBytes", (t, vm) -> {
            HttpResp resp = t.handles.get(vm.pop(), HandleEntry.H_RESP).resp;
            vm.push(t.str(resp.body.substring(0, (int) Math.min(resp.body.length(), t.limits.strBytes))));
        });
    }
}
