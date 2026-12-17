package dev.kobento.tap.host;

import dev.kobento.tap.json.Json;
import dev.kobento.tap.json.JsonValue;
import dev.kobento.tap.vm.Err;
import dev.kobento.tap.vm.Trap;
import dev.kobento.tap.vm.Vm;

import java.util.Map;
import java.util.TreeMap;

// Google service syscalls (src/host/sys_google.cpp): "google.account" (who is signed in),
// "google.chat" (spaces, messages, sending), "google.calendar" (events) and "google.photos"
// (a shared album's photos). The host's
// GoogleService does the signing in and the API calls (on Android, Google Identity Services
// and the Chat and Calendar REST APIs); results come back as JSON, so a Tap using them also
// declares "web.json".
//
// Calls are asynchronous and limited by Tap Limits googleInflight and googlePerMin.
public final class SysGoogle {
    private SysGoogle() {}

    static GoogleService google(Tap t) {
        GoogleService g = t.host.services().google;
        if (g == null) throw new Trap(Err.E_DENIED, "no google service");
        return g;
    }

    // Start op with args; the continuation xt gets ( j ior ). Pushes this call's ior.
    static void call(Tap t, Vm vm, int xt, String op, Map<String, String> args) {
        if (xt < 0 || xt >= vm.code.size() || vm.isEntry.get(xt) == 0)
            throw new Trap(Err.E_XT, op + ": not an execution token");
        t.charge(100);
        if (t.googleInflight >= t.limits.googleInflight) { vm.push(Err.E_BUSY); return; }
        if (!t.googleRate.allow(t.host.nowMs(), 60000, t.limits.googlePerMin)) {
            t.host.log(t, 2, "google: googlePerMin reached");
            vm.push(Err.E_BUSY);
            return;
        }
        t.googleInflight++;
        final Tap tp = t;
        final TapHost host = t.host;
        final int x = xt;
        google(t).call(op, args, res -> {
            final GoogleResult rp = res;
            host.complete(tp, x, v -> {
                if (rp.status != 0) {
                    if (!rp.error.isEmpty()) tp.host.log(tp, 2, "google: " + rp.error);
                    v.push(0);
                    v.push(rp.status);
                    return;
                }
                tp.charge((long) rp.json.length() / 32);
                JsonValue root = new JsonValue();
                boolean ok = Json.parse(rp.json, root);
                v.push(ok ? SysNet.jsonHandle(tp, root, rp.json.length()) : 0);
                v.push(ok ? 0 : Err.E_PARSE);
            }, () -> tp.googleInflight--);
        });
        vm.push(0);
    }

    private static Map<String, String> args(String... kv) {
        Map<String, String> m = new TreeMap<>();
        for (int i = 0; i + 1 < kv.length; i += 2) m.put(kv[i], kv[i + 1]);
        return m;
    }

    public static void registerGoogle(Registry r) {
        r.add("g-account", "google.account", "( -- s ior ) the signed-in account; E_DENIED if none", (t, vm) -> {
            String a = google(t).account();
            vm.push(t.str(a));
            vm.push(a.isEmpty() ? Err.E_DENIED : 0);
        });
        r.add("gchat-spaces", "google.chat", "( xt -- ior ) xt: ( j ior -- ) [{id name type last unread}]", (t, vm) -> {
            int xt = vm.pop();
            call(t, vm, xt, "chat.spaces", args());
        });
        r.add("gchat-messages", "google.chat", "( space n xt -- ior ) xt: ( j ior -- ) [{id text sender mine time}]", (t, vm) -> {
            int xt = vm.pop(), n = vm.pop();
            String space = t.strOf(vm.pop());
            call(t, vm, xt, "chat.messages", args("space", space, "n", Integer.toString(n)));
        });
        r.add("gchat-send", "google.chat", "( text space xt -- ior ) xt: ( j ior -- ) {id time}", (t, vm) -> {
            int xt = vm.pop();
            String space = t.strOf(vm.pop());
            String text = t.strOf(vm.pop());
            call(t, vm, xt, "chat.send", args("space", space, "text", text));
        });
        r.add("gcal-events", "google.calendar", "( from to xt -- ior ) xt: ( j ior -- ) [{id title start end where}]", (t, vm) -> {
            int xt = vm.pop(), to = vm.pop(), from = vm.pop();
            call(t, vm, xt, "calendar.events", args("from", Integer.toString(from), "to", Integer.toString(to)));
        });
        r.add("gphotos-album", "google.photos", "( url xt -- ior ) xt: ( j ior -- ) [{id url w h}] a shared album's photos", (t, vm) -> {
            int xt = vm.pop();
            String url = t.strOf(vm.pop());
            call(t, vm, xt, "photos.album", args("url", url));
        });
    }
}
