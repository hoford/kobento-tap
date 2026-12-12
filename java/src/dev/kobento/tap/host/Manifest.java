package dev.kobento.tap.host;

import dev.kobento.tap.json.Json;
import dev.kobento.tap.json.JsonValue;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

// ── Manifests (tap.json) ──
public final class Manifest {
    public String tap = "", version = "", implements_ = "", source = "", dir = "";
    public final Map<String, JsonValue> caps = new TreeMap<>();   // group → options (legacy names mapped)

    public static final class ConfigDef {
        public final String name, type;
        public final JsonValue def;
        ConfigDef(String name, String type, JsonValue def) { this.name = name; this.type = type; this.def = def; }
    }
    public final List<ConfigDef> config = new ArrayList<>();
    public final List<String> httpHosts = new ArrayList<>();
    public TapLimits limits = new TapLimits();   // as asked (before the host's ceiling)

    public boolean load(String d, String[] err) {
        dir = d;
        JsonValue v = new JsonValue();
        if (!Json.parseFile(d + "/tap.json", v, err)) return false;
        return parse(v, d + "/tap.json", err);
    }

    public boolean parse(JsonValue v, String where, String[] err) {
        tap = v.str("tap");
        version = v.str("version");
        implements_ = v.str("implements");
        source = v.str("source", "main.fs");
        JsonValue c = v.get("caps");
        if (c != null && c.isObj()) {
            for (JsonValue.Member m : c.o) {
                String name = Groups.canonicalGroup(m.key);
                caps.put(name, m.value);
                if (name.equals("web.http")) {
                    JsonValue hs = m.value.get("hosts");
                    if (hs != null && hs.isArr()) for (JsonValue h : hs.a) httpHosts.add(h.s);
                }
            }
        }
        JsonValue cf = v.get("config");
        if (cf != null && cf.isObj()) {
            for (JsonValue.Member m : cf.o) {
                JsonValue dv = m.value.get("default");
                config.add(new ConfigDef(m.key, m.value.str("type", "float"), dv != null ? dv : new JsonValue()));
            }
        }
        // "budget" is the proof of concept's spelling of a few limits.
        JsonValue b = v.get("budget");
        if (b != null && b.isObj()) {
            if (b.get("fuel") != null) limits.fuel = (long) b.num("fuel");
            if (b.get("data") != null) limits.data = (long) b.num("data");
            if (b.get("code") != null) limits.code = (long) b.num("code");
            if (b.get("inflight") != null) limits.httpInflight = (long) b.num("inflight");
        }
        JsonValue l = v.get("limits");
        if (l != null)
            if (!limits.read(l, err)) { err[0] = where + ": " + err[0]; return false; }
        if (tap.isEmpty()) { err[0] = where + ": no \"tap\" name"; return false; }
        return true;
    }

    public boolean grants(String group) {
        if (group.equals("core") || group.equals("str")) return true;   // every Tap gets these
        if (caps.containsKey(group)) return true;
        // google.account comes with any other google group.
        if (group.equals("google.account"))
            for (String g : caps.keySet()) if (Groups.serviceOf(g).equals("google")) return true;
        return false;
    }
}
