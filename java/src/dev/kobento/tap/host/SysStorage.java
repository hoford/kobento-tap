package dev.kobento.tap.host;

import dev.kobento.tap.CLib;
import dev.kobento.tap.vm.Err;
import dev.kobento.tap.vm.Trap;

import java.util.List;
import java.util.function.Function;

// Storage service syscalls (src/host/sys_storage.cpp): "storage.kv" (a Tap's own persistent
// key-value), "storage.doc" (a key-value shared by the Taps bound to one document) and
// "storage.file" (small files of the Tap's own). The host's StorageService holds the data;
// quotas (Tap Limits kvKeys, kvBytes, files, fileBytes, writesPerMin) are enforced here.
//
// Failures are iors, not faults: a full store is something a Tap can handle.
public final class SysStorage {
    private SysStorage() {}

    static StorageService store(Tap t) {
        StorageService s = t.host.services().storage;
        if (s == null) throw new Trap(Err.E_DENIED, "no storage service");
        return s;
    }

    // Keys and file names: 1..64 of [A-Za-z0-9._-], not starting with '.'.
    static boolean validName(String k) {
        if (k.isEmpty() || k.length() > 64 || k.charAt(0) == '.') return false;
        for (int i = 0; i < k.length(); i++) {
            char c = k.charAt(i);
            if (!(CLib.isalnum(c) || c == '.' || c == '_' || c == '-')) return false;
        }
        return true;
    }

    static boolean writeAllowed(Tap t) { return t.writeRate.allow(t.host.nowMs(), 60000, t.limits.writesPerMin); }

    private interface Get { int get(Tap t, String k, String[] out); }
    private interface Put { int put(Tap t, String k, String v); }

    // The kv words, for one scope: <p>@ <p>! <p>f@ <p>f! <p>-del <p>-count <p>-key.
    static void kvWords(Registry r, String p, String group, boolean doc) {
        Function<Tap, String> scope = t -> doc ? t.docScope : t.scope();
        Get get = (t, k, out) -> {
            if (!validName(k)) return Err.E_RANGE;
            t.charge(10);
            String v = store(t).get(scope.apply(t), k);
            if (v == null) return Err.E_NOTFOUND;
            out[0] = v;
            t.charge((long) v.length() / 64);
            return 0;
        };
        Put put = (t, k, v) -> {
            if (!validName(k)) return Err.E_RANGE;
            t.charge(10 + (long) v.length() / 64);
            StorageService s = store(t);
            String sc = scope.apply(t);
            String old = s.get(sc, k);
            boolean had = old != null;
            long keys = (long) s.keys(sc).size() + (had ? 0 : 1);
            long bytes = s.bytes(sc) - (had ? (long) (k.length() + old.length()) : 0) + (long) (k.length() + v.length());
            if (keys > t.limits.kvKeys || bytes > t.limits.kvBytes) return Err.E_NOMEM;
            if (!writeAllowed(t)) return Err.E_BUSY;
            s.put(sc, k, v);
            return 0;
        };
        r.add(p + "@", group, "( key -- s ior )", (t, vm) -> {
            String[] v = {""};
            int ior = get.get(t, t.strOf(vm.pop()), v);
            vm.push(t.str(ior == 0 ? v[0] : ""));
            vm.push(ior);
        });
        r.add(p + "!", group, "( s key -- ior )", (t, vm) -> {
            String k = t.strOf(vm.pop());
            String v = t.strOf(vm.pop());
            vm.push(put.put(t, k, v));
        });
        r.add(p + "f@", group, "( key -- ior ) F: ( -- r )", (t, vm) -> {
            String[] v = {""};
            int ior = get.get(t, t.strOf(vm.pop()), v);
            double[] d = {0};
            if (ior == 0 && !Text.parseFloat(v[0], d)) ior = Err.E_PARSE;
            vm.fpush(ior == 0 ? (float) d[0] : 0.0f);
            vm.push(ior);
        });
        r.add(p + "f!", group, "( key -- ior ) F: ( r -- )", (t, vm) -> {
            String k = t.strOf(vm.pop());
            float f = vm.fpop();
            vm.push(put.put(t, k, Text.g((double) f, 9)));
        });
        r.add(p + "-del", group, "( key -- ior )", (t, vm) -> {
            String k = t.strOf(vm.pop());
            if (!validName(k)) { vm.push(Err.E_RANGE); return; }
            t.charge(10);
            if (store(t).get(scope.apply(t), k) == null) { vm.push(Err.E_NOTFOUND); return; }
            if (!writeAllowed(t)) { vm.push(Err.E_BUSY); return; }
            store(t).del(scope.apply(t), k);
            vm.push(0);
        });
        r.add(p + "-count", group, "( -- n ) keys, sorted by name", (t, vm) -> {
            t.charge(10);
            vm.push(store(t).keys(scope.apply(t)).size());
        });
        r.add(p + "-key", group, "( i -- s ior ) the i-th key, sorted by name", (t, vm) -> {
            int i = vm.pop();
            t.charge(10);
            List<String> keys = store(t).keys(scope.apply(t));
            boolean ok = i >= 0 && i < keys.size();
            vm.push(t.str(ok ? keys.get(i) : ""));
            vm.push(ok ? 0 : Err.E_NOTFOUND);
        });
    }

    private interface Write { int write(Tap t, String name, String data, boolean append); }

    public static void registerStorage(Registry r) {
        kvWords(r, "kv", "storage.kv", false);
        kvWords(r, "doc", "storage.doc", true);

        // ── storage.file ──
        Write write = (t, name, data, append) -> {
            if (!validName(name)) return Err.E_RANGE;
            StorageService s = store(t);
            String sc = t.scope();
            String old = s.readFile(sc, name);
            boolean had = old != null;
            if (old == null) old = "";
            String next = append ? old + data : data;
            t.charge(10 + (long) next.length() / 64);
            long files = (long) s.files(sc).size() + (had ? 0 : 1);
            long bytes = s.fileBytes(sc) - (had ? (long) old.length() : 0) + (long) next.length();
            if (files > t.limits.files || bytes > t.limits.fileBytes) return Err.E_NOMEM;
            if (!writeAllowed(t)) return Err.E_BUSY;
            s.writeFile(sc, name, next);
            return 0;
        };
        r.add("file@", "storage.file", "( name -- s ior ) E_NOMEM if over strBytes", (t, vm) -> {
            String name = t.strOf(vm.pop()), data = "";
            int ior = 0;
            if (!validName(name)) ior = Err.E_RANGE;
            else {
                t.charge(10);
                String d = store(t).readFile(t.scope(), name);
                if (d == null) ior = Err.E_NOTFOUND;
                else {
                    data = d;
                    if ((long) data.length() > t.limits.strBytes) ior = Err.E_NOMEM;
                    else t.charge((long) data.length() / 64);
                }
            }
            vm.push(t.str(ior == 0 ? data : ""));
            vm.push(ior);
        });
        r.add("file!", "storage.file", "( s name -- ior ) replace", (t, vm) -> {
            String name = t.strOf(vm.pop());
            vm.push(write.write(t, name, t.strOf(vm.pop()), false));
        });
        r.add("file+", "storage.file", "( s name -- ior ) append", (t, vm) -> {
            String name = t.strOf(vm.pop());
            vm.push(write.write(t, name, t.strOf(vm.pop()), true));
        });
        r.add("file-del", "storage.file", "( name -- ior )", (t, vm) -> {
            String name = t.strOf(vm.pop());
            if (!validName(name)) { vm.push(Err.E_RANGE); return; }
            t.charge(10);
            if (store(t).readFile(t.scope(), name) == null) { vm.push(Err.E_NOTFOUND); return; }
            if (!writeAllowed(t)) { vm.push(Err.E_BUSY); return; }
            store(t).deleteFile(t.scope(), name);
            vm.push(0);
        });
        r.add("file-count", "storage.file", "( -- n )", (t, vm) -> {
            t.charge(10);
            vm.push(store(t).files(t.scope()).size());
        });
        r.add("file-name", "storage.file", "( i -- s ior ) the i-th file, sorted by name", (t, vm) -> {
            int i = vm.pop();
            t.charge(10);
            List<String> names = store(t).files(t.scope());
            boolean ok = i >= 0 && i < names.size();
            vm.push(t.str(ok ? names.get(i) : ""));
            vm.push(ok ? 0 : Err.E_NOTFOUND);
        });
    }
}
