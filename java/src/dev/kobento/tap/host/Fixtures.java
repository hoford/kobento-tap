package dev.kobento.tap.host;

import dev.kobento.tap.json.JsonValue;

// Deterministic services for conformance runs and tests (src/host/fixtures.cpp): canned HTTP
// replies, a Google account with canned answers, and fixed system readings, configured from a
// case's fixtures.json:
//   {"http":   {"<url>": {"status": 200, "body": "...", "error": ""}},
//    "google": {"account": "ada@example.com", "<op>": {"status": 0, "json": [...]}},
//    "system": {"text": {"dev.host": "bench"}, "number": {"mem.total": 8e9},
//               "cpu": [[busy, total], ...] (one sample per call, per core pairs),
//               "net": [[rx, tx], ...], "procs": [[{"name","cpuSec","mem","pid"}...], ...],
//               "wall": [0, 1, 2, ...]},
//    "services": ["web", "storage", "compute", "google", "system"],   // which are provided
//    "clock": {"epoch": 1767225600, "tz": 0}, "seed": 1}
public final class Fixtures {
    private Fixtures() {}

    // Services from a fixtures.json value (an empty value: every service, no canned data).
    // clock[0] gets the ManualClock the services use.
    public static Services fixtureServices(JsonValue fx, ManualClock[] clockOut) {
        Services s = new Services();
        ManualClock clock = new ManualClock();
        JsonValue c = fx.get("clock");
        if (c != null) {
            clock.epoch0 = (long) c.num("epoch", (double) clock.epoch0);
            clock.tz = (int) c.num("tz", 0);
        }
        clockOut[0] = clock;
        s.clock = clock;
        s.seed = (int) (long) fx.num("seed", 1);
        if (want(fx, "web")) {
            FixtureWeb w = new FixtureWeb();
            JsonValue h = fx.get("http");
            if (h != null) w.replies = h;
            s.web = w;
        }
        if (want(fx, "storage")) s.storage = new MemoryStorage();
        if (want(fx, "compute")) s.compute = new BuiltinCompute();
        if (want(fx, "google")) {
            FixtureGoogle g = new FixtureGoogle();
            JsonValue h = fx.get("google");
            if (h != null) g.answers = h;
            s.google = g;
        }
        if (want(fx, "system")) {
            FixtureSystem y = new FixtureSystem();
            JsonValue h = fx.get("system");
            if (h != null) y.spec = h;
            s.system = y;
        }
        for (String fam : new String[] {"notify", "audio", "sensor", "speech", "xr"}) {
            if (!want(fx, fam)) continue;
            FixtureKeyed k = new FixtureKeyed();
            k.family = fam;
            JsonValue h = fx.get(fam);
            if (h != null) k.spec = h;
            s.keyed.put(fam, k);
        }
        if (want(fx, "media")) {
            FixtureMedia m = new FixtureMedia();
            JsonValue h = fx.get("media");
            if (h != null) m.spec = h;
            s.media = m;
        }
        return s;
    }

    private static boolean want(JsonValue fx, String name) {
        JsonValue l = fx.get("services");
        if (l == null || !l.isArr()) return true;
        for (JsonValue x : l.a) if (x.s.equals(name)) return true;
        return false;
    }
}
