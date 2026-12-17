// tapc: the TapForth toolchain.
//
//   tapc check  <tapdir> <shape.json>               compile + link against the manifest's caps
//   tapc build  <tapdir> <shape.json> -o out.tapf   write a portable image
//   tapc disasm <image.tapf>                        list the bytecode
//   tapc lower  <file.fs> <word> [in=expr ...]      a pure rc: word → RC expression (json2rc syntax)
//   tapc syscalls                                   the syscall table (name, capability, effect)
//   tapc limits                                     the Tap Limits: default and host ceiling
//   tapc conform [--bless|--print] <case-dir>...    run conformance cases (docs/PARITY.md)
//   tapc bench [--warmup N] [--reps N] <case-dir>... time benchmark cases (bench/README.md)
#include "host/conform.h"
#include "host/fixtures.h"
#include "host/tap_host.h"
#include "vm/tapforth.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace taphost;
using namespace tapforth;

struct NullSink : Sink {
    void apply(const std::vector<Change>&) override {}
};

static int usage() {
    std::fprintf(stderr,
                 "usage: tapc check  <tapdir> <shape.json>\n"
                 "       tapc build  <tapdir> <shape.json> -o out.tapf\n"
                 "       tapc disasm <image.tapf>\n"
                 "       tapc lower  <file.fs> <word> [input=expr ...]\n"
                 "       tapc syscalls\n"
                 "       tapc limits\n"
                 "       tapc conform [--bless|--print] <case-dir>...\n"
                 "       tapc bench [--warmup N] [--reps N] <case-dir>...\n");
    return 2;
}

static double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    size_t n = v.size();
    return n == 0 ? 0 : n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

// The benchmark (bench/README.md). Each case runs once cold, with its trace checked against
// expected.txt so only correct work is timed, then `warmup` untimed and `reps` timed runs, each
// checked to execute the same number of VM instructions. The Java port prints the same line.
static int bench(int argc, char** argv) {
    int warmup = 5, reps = 15, failed = 0;
    for (int i = 2; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--warmup" && i + 1 < argc) { warmup = std::atoi(argv[++i]); continue; }
        if (a == "--reps" && i + 1 < argc) { reps = std::max(1, std::atoi(argv[++i])); continue; }
        std::string dir = a;
        while (dir.size() > 1 && dir.back() == '/') dir.pop_back();
        std::string name = dir.substr(dir.find_last_of('/') + 1);
        std::string shared = dir.substr(0, dir.find_last_of('/')) + "/../shape.json";
        ConformTiming cold;
        std::string trace = runConformCase(dir, shared, &cold);
        std::ifstream in(dir + "/expected.txt", std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        if (!in || ss.str() != trace) {
            failed++;
            std::printf("FAIL %s: the trace differs from expected.txt (tapc conform %s)\n", name.c_str(), dir.c_str());
            continue;
        }
        for (int k = 0; k < warmup; k++) runConformCase(dir, shared);
        std::vector<double> load, run;
        bool same = true;
        for (int k = 0; k < reps; k++) {
            ConformTiming t;
            runConformCase(dir, shared, &t);
            same = same && t.executed == cold.executed;
            load.push_back(t.loadNs);
            run.push_back(t.scriptNs);
        }
        if (!same) {
            failed++;
            std::printf("FAIL %s: a timed run executed a different number of instructions\n", name.c_str());
            continue;
        }
        double runMed = median(run);
        std::printf("bench %s executed=%llu load_cold_us=%.1f run_cold_us=%.1f load_us=%.1f run_us=%.1f "
                    "run_min_us=%.1f ns_per_op=%.2f\n",
                    name.c_str(), (unsigned long long) cold.executed, cold.loadNs / 1e3, cold.scriptNs / 1e3,
                    median(load) / 1e3, runMed / 1e3, *std::min_element(run.begin(), run.end()) / 1e3,
                    cold.executed ? runMed / (double) cold.executed : 0.0);
        std::fflush(stdout);
    }
    return failed ? 1 : 0;
}

static Tap* loadOne(TapHost& host, const std::string& dir, const std::string& shapePath) {
    Shape shape;
    std::string err;
    if (!shape.load(shapePath, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return nullptr; }
    if (!host.loadTap("t", dir, shape, {})) {
        for (auto& e : host.errors()) std::fprintf(stderr, "error: %s\n", e.c_str());
        return nullptr;
    }
    return host.taps().back().get();
}

static void disasm(const Image& img) {
    std::unordered_map<uint32_t, std::string> names;
    for (auto& [n, xt] : img.words) names[xt] = n;
    for (size_t ip = 0; ip < img.code.size();) {
        if (names.count((uint32_t) ip)) std::printf("\n%s:\n", names[(uint32_t) ip].c_str());
        uint8_t op = img.code[ip];
        std::printf("  %5zu  %-9s", ip, opName(op));
        auto u32 = [&](size_t at) { uint32_t v; std::memcpy(&v, &img.code[at], 4); return v; };
        auto u16 = [&](size_t at) { return (uint16_t) (img.code[at] | (img.code[at + 1] << 8)); };
        switch (op) {
            case OP_LIT: std::printf(" %d", (int32_t) u32(ip + 1)); ip += 5; break;
            case OP_FLIT: { uint32_t b = u32(ip + 1); float f; std::memcpy(&f, &b, 4); std::printf(" %g", f); ip += 5; break; }
            case OP_CALL: std::printf(" %u  (%s)", u32(ip + 1), names.count(u32(ip + 1)) ? names[u32(ip + 1)].c_str() : "?"); ip += 5; break;
            case OP_JMP: case OP_JZ: case OP_LOOP: case OP_PLOOP: std::printf(" -> %u", u32(ip + 1)); ip += 5; break;
            case OP_SLIT: { uint16_t k = u16(ip + 1); std::printf(" \"%s\"", k < img.strings.size() ? img.strings[k].c_str() : "?"); ip += 3; break; }
            case OP_SYS: { uint16_t k = u16(ip + 1); std::printf(" %s", k < img.imports.size() ? img.imports[k].c_str() : "?"); ip += 3; break; }
            default: ip += 1;
        }
        std::printf("\n");
    }
}

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    std::string cmd = argv[1];

    if (cmd == "syscalls") {
        std::printf("| syscall | capability | stack effect |\n|---|---|---|\n");
        for (auto& [name, d] : defaultRegistry().all())
            std::printf("| `%s` | %s | `%s` |\n", name.c_str(), d.cap.c_str(), d.effect.c_str());
        return 0;
    }

    if (cmd == "limits") {
        TapLimits d, c = TapLimits::hostCeiling();
        std::printf("| limit | default | host ceiling |\n|---|---:|---:|\n");
        for (auto& n : TapLimits::names())
            std::printf("| `%s` | %lld | %lld |\n", n.c_str(), (long long) *d.field(n), (long long) *c.field(n));
        return 0;
    }

    if (cmd == "bench" && argc >= 3) return bench(argc, argv);

    if (cmd == "conform" && argc >= 3) {
        bool bless = false, print = false;
        int failed = 0, passed = 0;
        for (int i = 2; i < argc; i++) {
            std::string a = argv[i];
            if (a == "--bless") { bless = true; continue; }
            if (a == "--print") { print = true; continue; }
            std::string dir = a;
            while (dir.size() > 1 && dir.back() == '/') dir.pop_back();
            std::string shared = dir.substr(0, dir.find_last_of('/')) + "/../shape.json";
            std::string trace = runConformCase(dir, shared);
            if (print) { std::fputs(trace.c_str(), stdout); continue; }
            if (bless) {
                std::ofstream(dir + "/expected.txt", std::ios::binary) << trace;
                std::printf("blessed %s\n", dir.c_str());
                continue;
            }
            std::ifstream in(dir + "/expected.txt", std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            if (in && ss.str() == trace) { passed++; continue; }
            failed++;
            std::printf("FAIL %s\n--- expected\n%s--- got\n%s", dir.c_str(), ss.str().c_str(), trace.c_str());
        }
        if (!bless && !print) std::printf("conformance: %d passed, %d failed\n", passed, failed);
        return failed ? 1 : 0;
    }

    if ((cmd == "check" || cmd == "build") && argc >= 4) {
        NullSink sink;
        TapHost host(sink);
        // check compiles and links against the manifest's caps, whatever this machine provides:
        // stand-in Google, System and Storage services (answering nothing) let a Tap needing a group
        // the desktop lacks (google.calendar, system.loc) be checked here too.
        host.services().google = std::make_shared<FixtureGoogle>();
        host.services().system = std::make_shared<FixtureSystem>();
        host.services().media = std::make_shared<FixtureMedia>();
        for (const char* fam : {"notify", "audio", "sensor", "speech", "xr"}) {
            auto k = std::make_shared<FixtureKeyed>();
            k->family = fam;
            host.services().keyed[fam] = k;
        }
        if (!host.services().storage) host.services().storage = std::make_shared<MemoryStorage>();
        Tap* t = loadOne(host, argv[2], argv[3]);
        if (!t) return 1;
        std::printf("%s %s implements %s: %zu bytes code, %u bytes data, %zu strings\n",
                    t->manifest.tap.c_str(), t->manifest.version.c_str(), t->manifest.implements.c_str(),
                    t->image.code.size(), t->vm->here, t->image.strings.size());
        std::printf("imports (%zu):", t->image.imports.size());
        for (auto& i : t->image.imports) std::printf(" %s", i.c_str());
        std::printf("\n");
        if (!t->image.rcWords.empty()) {
            std::printf("rc: words:");
            for (auto& r : t->image.rcWords) std::printf(" %s", r.name.c_str());
            std::printf("\n");
        }
        if (cmd == "build") {
            std::string out;
            for (int i = 4; i + 1 < argc; i++) if (!std::strcmp(argv[i], "-o")) out = argv[i + 1];
            if (out.empty()) return usage();
            std::string err;
            if (!t->image.save(out, &err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
            std::printf("wrote %s\n", out.c_str());
        }
        return 0;
    }

    if (cmd == "disasm" && argc >= 3) {
        Image img;
        std::string err;
        if (!img.load(argv[2], &err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        std::printf("imports:");
        for (auto& i : img.imports) std::printf(" %s", i.c_str());
        std::printf("\n");
        disasm(img);
        return 0;
    }

    if (cmd == "lower" && argc >= 4) {
        std::ifstream in(argv[2]);
        if (!in) { std::fprintf(stderr, "cannot read %s\n", argv[2]); return 1; }
        std::stringstream ss;
        ss << in.rdbuf();
        // A library of pure words compiles with no syscalls at all.
        Vm vm;
        Image img;
        CompileHost ch;
        ch.isSyscall = [](const std::string&) { return false; };
        try {
            Compiler c(vm, img, ch);
            c.compile(ss.str());
            std::unordered_map<std::string, std::string> b;
            for (int i = 4; i < argc; i++) {
                std::string kv = argv[i];
                size_t eq = kv.find('=');
                if (eq != std::string::npos) b[kv.substr(0, eq)] = kv.substr(eq + 1);
            }
            std::printf("%s\n", Compiler::lower(img, argv[3], b).c_str());
        } catch (const CompileError& e) {
            std::fprintf(stderr, "%s:%d: %s\n", argv[2], e.line, e.msg.c_str());
            return 1;
        } catch (const Trap& e) {
            std::fprintf(stderr, "%s: %s\n", argv[2], e.msg.c_str());
            return 1;
        }
        return 0;
    }
    return usage();
}
