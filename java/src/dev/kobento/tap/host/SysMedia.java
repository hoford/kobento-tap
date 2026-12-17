package dev.kobento.tap.host;

import dev.kobento.tap.vm.Err;
import dev.kobento.tap.vm.Trap;

// Media service syscalls (src/host/sys_media.cpp): media.session.
//
// What is playing on the device, in whichever app plays it, and its transport controls. The
// host's MediaService answers (on Android, the active media session; a fixture in tests).
public final class SysMedia {
    private SysMedia() {}

    static MediaService med(Tap t) {
        MediaService m = t.host.services().media;
        if (m == null) throw new Trap(Err.E_DENIED, "no media service");
        return m;
    }

    static float num(Tap t, String key) {
        double v = med(t).number(key);
        return Double.isNaN(v) ? 0.0f : (float) v;
    }

    public static void registerMedia(Registry r) {
        r.add("med-state", "media.session", "( -- n ) 0 nothing, 1 paused, 2 playing, 3 buffering", (t, vm) -> {
            double v = med(t).number("media.state");
            vm.push(Double.isNaN(v) ? 0 : (int) Tap.llround(v));
        });
        r.add("med-app", "media.session", "( -- s ) the app playing, empty if none",
                (t, vm) -> vm.push(t.str(med(t).text("media.app"))));
        r.add("med-title", "media.session", "( -- s )", (t, vm) -> vm.push(t.str(med(t).text("media.title"))));
        r.add("med-artist", "media.session", "( -- s )", (t, vm) -> vm.push(t.str(med(t).text("media.artist"))));
        r.add("med-album", "media.session", "( -- s )", (t, vm) -> vm.push(t.str(med(t).text("media.album"))));
        r.add("med-art", "media.session", "( -- s ) the cover's URL (for an image field), empty if none",
                (t, vm) -> vm.push(t.str(med(t).text("media.art"))));
        r.add("med-pos", "media.session", "( F: -- sec ) where it is now, 0 if unknown",
                (t, vm) -> vm.fpush(num(t, "media.pos")));
        r.add("med-dur", "media.session", "( F: -- sec ) the track's length, 0 if unknown",
                (t, vm) -> vm.fpush(num(t, "media.dur")));
        r.add("med-cmd", "media.session", "( s -- ior ) play pause toggle next prev", (t, vm) -> {
            String cmd = t.strOf(vm.pop());
            if (cmd.equals("seek")) { vm.push(Err.E_RANGE); return; }
            vm.push(med(t).control(cmd, 0));
        });
        r.add("med-seek", "media.session", "( F: sec -- ior )", (t, vm) -> {
            double s = vm.fpop();
            vm.push(med(t).control("seek", s < 0 ? 0 : s));
        });
    }
}
