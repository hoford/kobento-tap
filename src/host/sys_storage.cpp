// Storage service syscalls: "storage.kv" (a Tap's own persistent key-value), "storage.doc" (a
// key-value shared by the Taps bound to one document) and "storage.file" (small files of the
// Tap's own). The host's StorageService holds the data; quotas (Tap Limits kvKeys, kvBytes,
// files, fileBytes, writesPerMin) are enforced here, the same in the Java port.
//
// Failures are iors, not faults: a full store is something a Tap can handle.
#include "tap_host.h"
#include "host/text.h"

using tapforth::Cell;
using tapforth::Trap;
using tapforth::Vm;

namespace taphost {

static StorageService& store(Tap& t) {
    auto& s = t.host->services().storage;
    if (!s) throw Trap(tapforth::E_DENIED, "no storage service");
    return *s;
}

// Keys and file names: 1..64 of [A-Za-z0-9._-], not starting with '.'.
static bool validName(const std::string& k) {
    if (k.empty() || k.size() > 64 || k[0] == '.') return false;
    for (unsigned char c : k)
        if (!(std::isalnum(c) || c == '.' || c == '_' || c == '-')) return false;
    return true;
}

static bool writeAllowed(Tap& t) { return t.writeRate.allow(t.host->nowMs(), 60000, t.limits.writesPerMin); }

// The kv words, for one scope: <p>@ <p>! <p>f@ <p>f! <p>-del <p>-count <p>-key.
static void kvWords(Registry& r, const std::string& p, const std::string& group, bool doc) {
    auto scope = [doc](Tap& t) { return doc ? t.docScope : t.scope(); };
    auto get = [scope](Tap& t, const std::string& k, std::string& out) -> int32_t {
        if (!validName(k)) return tapforth::E_RANGE;
        t.charge(10);
        if (!store(t).get(scope(t), k, out)) return tapforth::E_NOTFOUND;
        t.charge((int64_t) out.size() / 64);
        return 0;
    };
    auto put = [scope](Tap& t, const std::string& k, const std::string& v) -> int32_t {
        if (!validName(k)) return tapforth::E_RANGE;
        t.charge(10 + (int64_t) v.size() / 64);
        StorageService& s = store(t);
        std::string sc = scope(t), old;
        bool had = s.get(sc, k, old);
        int64_t keys = (int64_t) s.keys(sc).size() + (had ? 0 : 1);
        int64_t bytes = (int64_t) s.bytes(sc) - (had ? (int64_t) (k.size() + old.size()) : 0) + (int64_t) (k.size() + v.size());
        if (keys > t.limits.kvKeys || bytes > t.limits.kvBytes) return tapforth::E_NOMEM;
        if (!writeAllowed(t)) return tapforth::E_BUSY;
        s.put(sc, k, v);
        return 0;
    };
    r.add(p + "@", group, "( key -- s ior )", [get](Tap& t, Vm& vm) {
        std::string v;
        int32_t ior = get(t, t.strOf(vm.pop()), v);
        vm.push(t.str(ior == 0 ? v : ""));
        vm.push(ior);
    });
    r.add(p + "!", group, "( s key -- ior )", [put](Tap& t, Vm& vm) {
        std::string k = t.strOf(vm.pop());
        std::string v = t.strOf(vm.pop());
        vm.push(put(t, k, v));
    });
    r.add(p + "f@", group, "( key -- ior ) F: ( -- r )", [get](Tap& t, Vm& vm) {
        std::string v;
        int32_t ior = get(t, t.strOf(vm.pop()), v);
        double d = 0;
        if (ior == 0 && !text::parseFloat(v, d)) ior = tapforth::E_PARSE;
        vm.fpush(ior == 0 ? (float) d : 0.0f);
        vm.push(ior);
    });
    r.add(p + "f!", group, "( key -- ior ) F: ( r -- )", [put](Tap& t, Vm& vm) {
        std::string k = t.strOf(vm.pop());
        float f = vm.fpop();
        vm.push(put(t, k, text::g((double) f, 9)));
    });
    r.add(p + "-del", group, "( key -- ior )", [scope](Tap& t, Vm& vm) {
        std::string k = t.strOf(vm.pop());
        if (!validName(k)) { vm.push(tapforth::E_RANGE); return; }
        t.charge(10);
        std::string old;
        if (!store(t).get(scope(t), k, old)) { vm.push(tapforth::E_NOTFOUND); return; }
        if (!writeAllowed(t)) { vm.push(tapforth::E_BUSY); return; }
        store(t).del(scope(t), k);
        vm.push(0);
    });
    r.add(p + "-count", group, "( -- n ) keys, sorted by name", [scope](Tap& t, Vm& vm) {
        t.charge(10);
        vm.push((Cell) store(t).keys(scope(t)).size());
    });
    r.add(p + "-key", group, "( i -- s ior ) the i-th key, sorted by name", [scope](Tap& t, Vm& vm) {
        Cell i = vm.pop();
        t.charge(10);
        auto keys = store(t).keys(scope(t));
        bool ok = i >= 0 && (size_t) i < keys.size();
        vm.push(t.str(ok ? keys[(size_t) i] : ""));
        vm.push(ok ? 0 : tapforth::E_NOTFOUND);
    });
}

void registerStorage(Registry& r) {
    kvWords(r, "kv", "storage.kv", false);
    kvWords(r, "doc", "storage.doc", true);

    // ── storage.file ──────────────────────────────────────────────────
    auto write = [](Tap& t, const std::string& name, const std::string& data, bool append) -> int32_t {
        if (!validName(name)) return tapforth::E_RANGE;
        StorageService& s = store(t);
        std::string sc = t.scope(), old;
        bool had = s.readFile(sc, name, old);
        std::string next = append ? old + data : data;
        t.charge(10 + (int64_t) next.size() / 64);
        int64_t files = (int64_t) s.files(sc).size() + (had ? 0 : 1);
        int64_t bytes = (int64_t) s.fileBytes(sc) - (had ? (int64_t) old.size() : 0) + (int64_t) next.size();
        if (files > t.limits.files || bytes > t.limits.fileBytes) return tapforth::E_NOMEM;
        if (!writeAllowed(t)) return tapforth::E_BUSY;
        s.writeFile(sc, name, next);
        return 0;
    };
    r.add("file@", "storage.file", "( name -- s ior ) E_NOMEM if over strBytes", [](Tap& t, Vm& vm) {
        std::string name = t.strOf(vm.pop()), data;
        int32_t ior = 0;
        if (!validName(name)) ior = tapforth::E_RANGE;
        else {
            t.charge(10);
            if (!store(t).readFile(t.scope(), name, data)) ior = tapforth::E_NOTFOUND;
            else if ((int64_t) data.size() > t.limits.strBytes) ior = tapforth::E_NOMEM;
            else t.charge((int64_t) data.size() / 64);
        }
        vm.push(t.str(ior == 0 ? data : ""));
        vm.push(ior);
    });
    r.add("file!", "storage.file", "( s name -- ior ) replace", [write](Tap& t, Vm& vm) {
        std::string name = t.strOf(vm.pop());
        vm.push(write(t, name, t.strOf(vm.pop()), false));
    });
    r.add("file+", "storage.file", "( s name -- ior ) append", [write](Tap& t, Vm& vm) {
        std::string name = t.strOf(vm.pop());
        vm.push(write(t, name, t.strOf(vm.pop()), true));
    });
    r.add("file-del", "storage.file", "( name -- ior )", [](Tap& t, Vm& vm) {
        std::string name = t.strOf(vm.pop()), old;
        if (!validName(name)) { vm.push(tapforth::E_RANGE); return; }
        t.charge(10);
        if (!store(t).readFile(t.scope(), name, old)) { vm.push(tapforth::E_NOTFOUND); return; }
        if (!writeAllowed(t)) { vm.push(tapforth::E_BUSY); return; }
        store(t).deleteFile(t.scope(), name);
        vm.push(0);
    });
    r.add("file-count", "storage.file", "( -- n )", [](Tap& t, Vm& vm) {
        t.charge(10);
        vm.push((Cell) store(t).files(t.scope()).size());
    });
    r.add("file-name", "storage.file", "( i -- s ior ) the i-th file, sorted by name", [](Tap& t, Vm& vm) {
        Cell i = vm.pop();
        t.charge(10);
        auto names = store(t).files(t.scope());
        bool ok = i >= 0 && (size_t) i < names.size();
        vm.push(t.str(ok ? names[(size_t) i] : ""));
        vm.push(ok ? 0 : tapforth::E_NOTFOUND);
    });
}

}  // namespace taphost
