// Keyed service syscalls: notify.feed, audio.volume, sensor.env, speech.say, speech.listen,
// xr.head, xr.hand, xr.room. Each family is a KeyedService (services.h has its keys); these
// words name the keys, so a Tap reads the same thing on every host.
#include "tap_host.h"

#include <algorithm>
#include <cmath>

using tapforth::Cell;
using tapforth::Trap;
using tapforth::Vm;

namespace taphost {

static KeyedService& K(Tap& t, const char* family) {
    auto& m = t.host->services().keyed;
    auto it = m.find(family);
    if (it == m.end() || !it->second) throw Trap(tapforth::E_DENIED, std::string("no ") + family + " service");
    return *it->second;
}

static float fnum(Tap& t, const char* fam, const std::string& key) {
    double v = K(t, fam).number(key);
    return std::isnan(v) ? 0.0f : (float) v;
}

static Cell inum(Tap& t, const char* fam, const std::string& key, Cell unknown) {
    double v = K(t, fam).number(key);
    if (std::isnan(v)) return unknown;
    return (Cell) std::lround(std::clamp(v, -2147483648.0, 2147483647.0));
}

static std::string nth(Cell i, const char* field) { return "notif." + std::to_string(i) + "." + field; }
static std::string hand(Cell side, const char* field) { return std::string("hand.") + (side ? "r." : "l.") + field; }

void registerKeyed(Registry& r) {
    // ── notify.feed ───────────────────────────────────────────────────
    r.add("notif-count", "notify.feed", "( -- n ) the notifications showing now (a snapshot the others index)",
          [](Tap& t, Vm& vm) { vm.push(std::max<Cell>(0, inum(t, "notify", "notif.count", 0))); });
    r.add("notif-app", "notify.feed", "( i -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(K(t, "notify").text(nth(vm.pop(), "app")))); });
    r.add("notif-title", "notify.feed", "( i -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(K(t, "notify").text(nth(vm.pop(), "title")))); });
    r.add("notif-text", "notify.feed", "( i -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(K(t, "notify").text(nth(vm.pop(), "text")))); });
    r.add("notif-time", "notify.feed", "( i -- n ) epoch seconds, 0 if unknown",
          [](Tap& t, Vm& vm) { vm.push(inum(t, "notify", nth(vm.pop(), "time"), 0)); });
    r.add("notif-dismiss", "notify.feed", "( i -- ior )", [](Tap& t, Vm& vm) {
        Cell i = vm.pop(); vm.push(K(t, "notify").control("dismiss", "", i));
    });
    r.add("notif-open", "notify.feed", "( i -- ior ) what tapping it on the phone would do", [](Tap& t, Vm& vm) {
        Cell i = vm.pop(); vm.push(K(t, "notify").control("open", "", i));
    });

    // ── audio.volume ──────────────────────────────────────────────────
    r.add("vol", "audio.volume", "( -- n ) media volume 0..100, -1 if unknown",
          [](Tap& t, Vm& vm) { vm.push(inum(t, "audio", "vol.pct", -1)); });
    r.add("vol-muted", "audio.volume", "( -- flag )", [](Tap& t, Vm& vm) {
        double v = K(t, "audio").number("vol.muted"); vm.push(!std::isnan(v) && v != 0 ? -1 : 0);
    });
    r.add("vol-set", "audio.volume", "( n -- ior ) 0..100", [](Tap& t, Vm& vm) {
        Cell n = std::clamp<Cell>(vm.pop(), 0, 100); vm.push(K(t, "audio").control("set", "", n));
    });
    r.add("vol-mute", "audio.volume", "( flag -- ior )", [](Tap& t, Vm& vm) {
        Cell f = vm.pop(); vm.push(K(t, "audio").control("mute", "", f ? 1 : 0));
    });

    // ── sensor.env ────────────────────────────────────────────────────
    r.add("light", "sensor.env", "( F: -- lux ) ambient light, 0 if unknown", [](Tap& t, Vm& vm) { vm.fpush(fnum(t, "sensor", "light")); });
    r.add("worn", "sensor.env", "( -- n ) 1 on the head, 0 off, -1 unknown", [](Tap& t, Vm& vm) { vm.push(inum(t, "sensor", "worn", -1)); });

    // ── speech.say, speech.listen ─────────────────────────────────────
    r.add("say", "speech.say", "( s -- ior ) speak it aloud (after anything still being said)", [](Tap& t, Vm& vm) {
        std::string s = t.strOf(vm.pop()); vm.push(K(t, "speech").control("say", s, 0));
    });
    r.add("hush", "speech.say", "( -- ior ) stop speaking", [](Tap& t, Vm& vm) { vm.push(K(t, "speech").control("stop", "", 0)); });
    r.add("listen", "speech.listen", "( -- ior ) listen for one utterance; see heard-state, heard",
          [](Tap& t, Vm& vm) { vm.push(K(t, "speech").control("listen", "", 0)); });
    r.add("heard-state", "speech.listen", "( -- n ) 0 idle, 1 listening, 2 heard, 3 failed",
          [](Tap& t, Vm& vm) { vm.push(inum(t, "speech", "listen.state", 0)); });
    r.add("heard", "speech.listen", "( -- s ) what was heard last", [](Tap& t, Vm& vm) { vm.push(t.str(K(t, "speech").text("listen.text"))); });

    // ── xr.head, xr.hand, xr.room ─────────────────────────────────────
    r.add("head-yaw", "xr.head", "( F: -- deg ) turned left +", [](Tap& t, Vm& vm) { vm.fpush(fnum(t, "xr", "head.yaw")); });
    r.add("head-pitch", "xr.head", "( F: -- deg ) looking up +", [](Tap& t, Vm& vm) { vm.fpush(fnum(t, "xr", "head.pitch")); });
    r.add("head-roll", "xr.head", "( F: -- deg ) tilted left +", [](Tap& t, Vm& vm) { vm.fpush(fnum(t, "xr", "head.roll")); });
    r.add("hand-seen", "xr.hand", "( side -- flag ) side 0 left, 1 right", [](Tap& t, Vm& vm) {
        Cell s = vm.pop(); double v = K(t, "xr").number(hand(s, "seen")); vm.push(!std::isnan(v) && v != 0 ? -1 : 0);
    });
    r.add("hand-pinch", "xr.hand", "( side -- ) ( F: -- 0..1 ) 1 thumb and index touching",
          [](Tap& t, Vm& vm) { Cell s = vm.pop(); vm.fpush(fnum(t, "xr", hand(s, "pinch"))); });
    r.add("hand-pos", "xr.hand", "( side -- ) ( F: -- x y z ) meters from the head: right, up, ahead", [](Tap& t, Vm& vm) {
        Cell s = vm.pop();
        vm.fpush(fnum(t, "xr", hand(s, "x"))); vm.fpush(fnum(t, "xr", hand(s, "y"))); vm.fpush(fnum(t, "xr", hand(s, "z")));
    });
    r.add("room-floor", "xr.room", "( F: -- m ) the head's height above the floor, 0 if unknown",
          [](Tap& t, Vm& vm) { vm.fpush(fnum(t, "xr", "room.floor")); });
    r.add("room-planes", "xr.room", "( -- n ) surfaces known", [](Tap& t, Vm& vm) { vm.push(inum(t, "xr", "room.planes", 0)); });
}

}  // namespace taphost
