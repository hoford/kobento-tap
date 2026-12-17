package dev.kobento.tap.host;

import java.util.Collections;
import java.util.Map;
import java.util.TreeMap;

public final class Registry {
    private final TreeMap<String, SysDef> defs = new TreeMap<>();

    public void add(String name, String cap, String effect, SysDef.Fn fn) { defs.put(name, new SysDef(name, cap, effect, fn)); }
    public SysDef find(String name) { return defs.get(name); }
    public Map<String, SysDef> all() { return Collections.unmodifiableMap(defs); }

    private static Registry defaultRegistry;

    // Syscall groups (Sys*.java): the same names, effects and semantics as the C++ sys_*.cpp.
    public static synchronized Registry defaultRegistry() {
        if (defaultRegistry == null) {
            Registry x = new Registry();
            SysCore.registerCore(x);       // core, str
            SysNet.registerJson(x);        // web.json
            SysNet.registerHttp(x);        // web.http
            SysStorage.registerStorage(x); // storage.kv, storage.doc, storage.file
            SysCompute.registerCompute(x); // compute.vec, compute.fft
            SysGoogle.registerGoogle(x);   // google.account, google.chat, google.calendar
            SysSystem.registerSystem(x);
            SysMedia.registerMedia(x);     // media.session
            SysKeyed.registerKeyed(x);     // notify, audio, sensor, speech, xr   // system.dev, .cpu, .mem, .power, .disk, .net, .wifi, .proc
            defaultRegistry = x;
        }
        return defaultRegistry;
    }
}
