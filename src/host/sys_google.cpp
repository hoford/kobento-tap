// Google service syscalls: "google.account" (who is signed in), "google.chat" (spaces,
// messages, sending) and "google.calendar" (events). The host's GoogleService does the
// signing in and the API calls (on Android, Google Identity Services and the Chat and Calendar
// REST APIs); results come back as JSON, so a Tap using them also declares "web.json".
//
// Calls are asynchronous and limited by Tap Limits googleInflight and googlePerMin.
#include "tap_host.h"

using tapforth::Cell;
using tapforth::Trap;
using tapforth::Vm;

namespace taphost {

Cell jsonHandle(Tap& t, std::shared_ptr<tj::Value> root, const tj::Value* node, size_t bytes);

static GoogleService& google(Tap& t) {
    auto& g = t.host->services().google;
    if (!g) throw Trap(tapforth::E_DENIED, "no google service");
    return *g;
}

// Start op with args; the continuation xt gets ( j ior ). Pushes this call's ior.
static void call(Tap& t, Vm& vm, Cell xt, const std::string& op, std::map<std::string, std::string> args) {
    if (xt < 0 || (size_t) xt >= vm.code.size() || !vm.isEntry[(size_t) xt])
        throw Trap(tapforth::E_XT, op + ": not an execution token");
    t.charge(100);
    if (t.googleInflight >= t.limits.googleInflight) { vm.push(tapforth::E_BUSY); return; }
    if (!t.googleRate.allow(t.host->nowMs(), 60000, t.limits.googlePerMin)) {
        t.host->log(t, 2, "google: googlePerMin reached");
        vm.push(tapforth::E_BUSY);
        return;
    }
    t.googleInflight++;
    Tap* tp = &t;
    TapHost* host = t.host;
    uint32_t x = (uint32_t) xt;
    google(t).call(op, args, [host, tp, x](GoogleResult res) {
        auto rp = std::make_shared<GoogleResult>(std::move(res));
        host->complete(*tp, x, [tp, rp](Vm& v) {
            if (rp->status != 0) {
                if (!rp->error.empty()) tp->host->log(*tp, 2, "google: " + rp->error);
                v.push(0);
                v.push(rp->status);
                return;
            }
            tp->charge((int64_t) rp->json.size() / 32);
            auto root = std::make_shared<tj::Value>();
            bool ok = tj::parse(rp->json, *root);
            v.push(ok ? jsonHandle(*tp, root, root.get(), rp->json.size()) : 0);
            v.push(ok ? 0 : tapforth::E_PARSE);
        }, [tp] { tp->googleInflight--; });
    });
    vm.push(0);
}

void registerGoogle(Registry& r) {
    r.add("g-account", "google.account", "( -- s ior ) the signed-in account; E_DENIED if none", [](Tap& t, Vm& vm) {
        std::string a = google(t).account();
        vm.push(t.str(a));
        vm.push(a.empty() ? tapforth::E_DENIED : 0);
    });
    r.add("gchat-spaces", "google.chat", "( xt -- ior ) xt: ( j ior -- ) [{id name type last unread}]", [](Tap& t, Vm& vm) {
        Cell xt = vm.pop();
        call(t, vm, xt, "chat.spaces", {});
    });
    r.add("gchat-messages", "google.chat", "( space n xt -- ior ) xt: ( j ior -- ) [{id text sender mine time}]",
          [](Tap& t, Vm& vm) {
        Cell xt = vm.pop(), n = vm.pop();
        std::string space = t.strOf(vm.pop());
        call(t, vm, xt, "chat.messages", {{"space", space}, {"n", std::to_string(n)}});
    });
    r.add("gchat-send", "google.chat", "( text space xt -- ior ) xt: ( j ior -- ) {id time}", [](Tap& t, Vm& vm) {
        Cell xt = vm.pop();
        std::string space = t.strOf(vm.pop());
        std::string text = t.strOf(vm.pop());
        call(t, vm, xt, "chat.send", {{"space", space}, {"text", text}});
    });
    r.add("gcal-events", "google.calendar", "( from to xt -- ior ) xt: ( j ior -- ) [{id title start end where}]",
          [](Tap& t, Vm& vm) {
        Cell xt = vm.pop(), to = vm.pop(), from = vm.pop();
        call(t, vm, xt, "calendar.events", {{"from", std::to_string(from)}, {"to", std::to_string(to)}});
    });
    r.add("gphotos-album", "google.photos", "( url xt -- ior ) xt: ( j ior -- ) [{id url w h}] a shared album's photos",
          [](Tap& t, Vm& vm) {
        Cell xt = vm.pop();
        std::string url = t.strOf(vm.pop());
        call(t, vm, xt, "photos.album", {{"url", url}});
    });
}

}  // namespace taphost
