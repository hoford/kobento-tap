package dev.kobento.tap.host;

import dev.kobento.tap.json.JsonValue;
import dev.kobento.tap.vm.Err;

import java.util.ArrayList;
import java.util.List;

// What is playing: {"text": {"media.title": ...}, "number": {"media.state": 2, ...},
// "provides": [...]}. control() is logged, and changes state as a player would: play 2, pause 1,
// toggle flips them, seek sets media.pos; next and prev count. As src/host/fixtures.cpp.
public final class FixtureMedia implements MediaService {
    public JsonValue spec = new JsonValue();
    public final List<String> log = new ArrayList<>();
    double state = Double.NaN, pos = Double.NaN;
    int track = 0;

    @Override
    public boolean provides(String g) {
        JsonValue p = spec.get("provides");
        if (p == null || !p.isArr()) return g.startsWith("media.");
        for (JsonValue x : p.a) if (x.s.equals(g)) return true;
        return false;
    }

    @Override
    public String text(String k) {
        JsonValue t = spec.get("text");
        String v = t != null ? t.str(k) : "";
        if (k.equals("media.title") && track != 0 && !v.isEmpty()) v += " #" + track;
        return v;
    }

    @Override
    public double number(String k) {
        if (k.equals("media.state") && !Double.isNaN(state)) return state;
        if (k.equals("media.pos") && !Double.isNaN(pos)) return pos;
        JsonValue n = spec.get("number");
        JsonValue v = n != null ? n.get(k) : null;
        return v != null && v.isNum() ? v.n : Double.NaN;
    }

    @Override
    public int control(String cmd, double arg) {
        double st = number("media.state");
        if (Double.isNaN(st) || st == 0) return Err.E_NOTFOUND;
        log.add(cmd);
        switch (cmd) {
            case "play": state = 2; break;
            case "pause": state = 1; break;
            case "toggle": state = st == 2 ? 1 : 2; break;
            case "seek": pos = arg; break;
            case "next": track++; pos = 0; break;
            case "prev": track--; pos = 0; break;
            default: return Err.E_RANGE;
        }
        return 0;
    }
}
