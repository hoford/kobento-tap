package dev.kobento.tap.host;

import java.util.HashMap;
import java.util.Map;

// ── Capability groups and services ──
public final class Groups {
    private Groups() {}

    // The service family of a capability group: "web.http" → "web". "core" and "str" → "core".
    public static String serviceOf(String g) {
        if (g.equals("core") || g.equals("str")) return "core";
        int dot = g.indexOf('.');
        return dot < 0 ? g : g.substring(0, dot);
    }

    private static final Map<String, String> LEGACY = new HashMap<>();
    static {
        LEGACY.put("net.http", "web.http"); LEGACY.put("json", "web.json"); LEGACY.put("dev", "system.dev");
        LEGACY.put("cpu", "system.cpu"); LEGACY.put("mem", "system.mem"); LEGACY.put("power", "system.power");
        LEGACY.put("disk", "system.disk"); LEGACY.put("net.if", "system.net"); LEGACY.put("wifi", "system.wifi");
        LEGACY.put("proc", "system.proc");
    }

    // Old group names from the proof of concept: "net.http" → "web.http", "cpu" → "system.cpu"...
    public static String canonicalGroup(String g) {
        String c = LEGACY.get(g);
        return c == null ? g : c;
    }

    private static final String[] GROUPS = {
        "core", "str", "web.http", "web.json", "storage.kv", "storage.doc", "storage.file",
        "compute.vec", "compute.fft", "google.account", "google.chat", "google.calendar", "google.photos",
        "system.dev", "system.cpu", "system.mem", "system.power", "system.disk", "system.net",
        "system.wifi", "system.proc", "system.loc", "media.session", "notify.feed", "audio.volume", "sensor.env",
        "speech.say", "speech.listen", "xr.head", "xr.hand", "xr.room"};

    public static boolean knownGroup(String g) {
        for (String x : GROUPS) if (g.equals(x)) return true;
        return false;
    }
}
