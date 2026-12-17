// Media service syscalls: media.session.
//
// What is playing on the device, in whichever app plays it, and its transport controls. The
// host's MediaService answers (on Android, the active media session; a fixture in tests). A
// Tap reads the readings on a timer and commits them; a document's buttons reach it as actions.
#include "tap_host.h"

#include <cmath>

using tapforth::Cell;
using tapforth::Trap;
using tapforth::Vm;

namespace taphost {

static MediaService& med(Tap& t) {
    auto& m = t.host->services().media;
    if (!m) throw Trap(tapforth::E_DENIED, "no media service");
    return *m;
}

static float num(Tap& t, const char* key) {
    double v = med(t).number(key);
    return std::isnan(v) ? 0.0f : (float) v;
}

void registerMedia(Registry& r) {
    r.add("med-state", "media.session", "( -- n ) 0 nothing, 1 paused, 2 playing, 3 buffering", [](Tap& t, Vm& vm) {
        double v = med(t).number("media.state");
        vm.push(std::isnan(v) ? 0 : (Cell) std::lround(v));
    });
    r.add("med-app", "media.session", "( -- s ) the app playing, empty if none",
          [](Tap& t, Vm& vm) { vm.push(t.str(med(t).text("media.app"))); });
    r.add("med-title", "media.session", "( -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(med(t).text("media.title"))); });
    r.add("med-artist", "media.session", "( -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(med(t).text("media.artist"))); });
    r.add("med-album", "media.session", "( -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(med(t).text("media.album"))); });
    r.add("med-art", "media.session", "( -- s ) the cover's URL (for an image field), empty if none",
          [](Tap& t, Vm& vm) { vm.push(t.str(med(t).text("media.art"))); });
    r.add("med-pos", "media.session", "( F: -- sec ) where it is now, 0 if unknown",
          [](Tap& t, Vm& vm) { vm.fpush(num(t, "media.pos")); });
    r.add("med-dur", "media.session", "( F: -- sec ) the track's length, 0 if unknown",
          [](Tap& t, Vm& vm) { vm.fpush(num(t, "media.dur")); });
    r.add("med-cmd", "media.session", "( s -- ior ) play pause toggle next prev", [](Tap& t, Vm& vm) {
        std::string cmd = t.strOf(vm.pop());
        if (cmd == "seek") { vm.push(tapforth::E_RANGE); return; }
        vm.push(med(t).control(cmd, 0));
    });
    r.add("med-seek", "media.session", "( F: sec -- ior )", [](Tap& t, Vm& vm) {
        double s = vm.fpop();
        vm.push(med(t).control("seek", s < 0 ? 0 : s));
    });
}

}  // namespace taphost
