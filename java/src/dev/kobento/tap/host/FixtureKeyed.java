package dev.kobento.tap.host;

import dev.kobento.tap.json.JsonValue;
import dev.kobento.tap.vm.Err;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

// A keyed family: {"text": {...}, "number": {...}, "fail": ["cmd", ...], "provides": [...]}.
// As src/host/fixtures.cpp: control() is logged and leaves "last" ("cmd|s") and "last.n";
// "set" sets vol.pct, "mute" vol.muted; a failing command returns E_NOTFOUND.
public final class FixtureKeyed implements KeyedService {
    public String family = "";
    public JsonValue spec = new JsonValue();
    final Map<String, Double> numbers = new HashMap<>();
    final Map<String, String> texts = new HashMap<>();
    public final List<String> log = new ArrayList<>();

    @Override
    public boolean provides(String g) {
        JsonValue p = spec.get("provides");
        if (p == null || !p.isArr()) return g.startsWith(family + ".");
        for (JsonValue x : p.a) if (x.s.equals(g)) return true;
        return false;
    }

    @Override
    public String text(String k) {
        String v = texts.get(k);
        if (v != null) return v;
        JsonValue t = spec.get("text");
        return t != null ? t.str(k) : "";
    }

    @Override
    public double number(String k) {
        Double v = numbers.get(k);
        if (v != null) return v;
        JsonValue n = spec.get("number");
        JsonValue x = n != null ? n.get(k) : null;
        return x != null && x.isNum() ? x.n : Double.NaN;
    }

    @Override
    public int control(String cmd, String s, double n) {
        JsonValue f = spec.get("fail");
        if (f != null && f.isArr()) for (JsonValue x : f.a) if (x.s.equals(cmd)) return Err.E_NOTFOUND;
        log.add(cmd);
        texts.put("last", cmd + "|" + s);
        numbers.put("last.n", n);
        if (cmd.equals("set")) numbers.put("vol.pct", n);
        if (cmd.equals("mute")) numbers.put("vol.muted", n);
        return 0;
    }
}
