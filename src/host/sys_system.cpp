// System service syscalls: system.dev, .cpu, .mem, .power, .disk, .net, .wifi, .proc, .loc.
//
// The readings come from the host's SystemService (sys_mac.mm on macOS, a fixture in tests,
// the Android or JVM provider in the Java port). The arithmetic on them is here, shared: CPU %
// from tick deltas, network deltas from 64-bit counters, process CPU % and ranking. So a Tap
// gets the same numbers from the same readings on every host.
#include "tap_host.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

using tapforth::Cell;
using tapforth::Trap;
using tapforth::Vm;

namespace taphost {

template <class T>
static T& stateOf(Tap& t, const char* key) {
    auto& p = t.state[key];
    if (!p) p = std::make_shared<T>();
    return *static_cast<T*>(p.get());
}

static SystemService& sys(Tap& t) {
    auto& s = t.host->services().system;
    if (!s) throw Trap(tapforth::E_DENIED, "no system service");
    return *s;
}

static float num(Tap& t, const char* key) {
    double v = sys(t).number(key);
    return std::isnan(v) ? 0.0f : (float) v;
}

static Cell inum(Tap& t, const char* key, Cell unknown) {
    double v = sys(t).number(key);
    if (std::isnan(v)) return unknown;
    if (v >= 2147483647.0) return INT32_MAX;
    if (v <= -2147483648.0) return INT32_MIN;
    return (Cell) std::llround(v);
}

static Cell flag(Tap& t, const char* key) {
    double v = sys(t).number(key);
    return !std::isnan(v) && v != 0 ? -1 : 0;
}

struct CpuState {
    std::vector<uint64_t> prevBusy, prevTotal;
    std::vector<float> core;
    float total = 0;
};

static int cpuSample(Tap& t) {
    CpuState& s = stateOf<CpuState>(t, "cpu");
    CpuTicks ticks = sys(t).cpu();
    size_t count = std::min(ticks.busy.size(), ticks.total.size());
    bool first = s.prevBusy.size() != count;
    if (first) { s.prevBusy.assign(count, 0); s.prevTotal.assign(count, 0); }
    s.core.assign(count, 0);
    uint64_t sumBusy = 0, sumTotal = 0;
    for (size_t c = 0; c < count; c++) {
        uint64_t db = ticks.busy[c] - s.prevBusy[c], dt = ticks.total[c] - s.prevTotal[c];
        s.core[c] = (!first && dt > 0) ? (float) (100.0 * (double) db / (double) dt) : 0.0f;
        sumBusy += db;
        sumTotal += dt;
        s.prevBusy[c] = ticks.busy[c];
        s.prevTotal[c] = ticks.total[c];
    }
    s.total = (!first && sumTotal > 0) ? (float) (100.0 * (double) sumBusy / (double) sumTotal) : 0.0f;
    return (int) count;
}

struct NetState { bool primed = false; uint64_t rx = 0, tx = 0; };

struct ProcState {
    std::unordered_map<int, double> prevCpuSec;
    double prevWall = 0;
    struct Row { std::string name; float cpu; double mem; int pid; };
    std::vector<Row> top;
};

static int procSample(Tap& t, int n, int sortBy) {
    ProcState& s = stateOf<ProcState>(t, "proc");
    std::vector<ProcRow> rows = sys(t).procs();
    t.charge((int64_t) rows.size());
    double now = sys(t).wallSec(), dt = s.prevWall > 0 ? now - s.prevWall : 0;
    std::unordered_map<int, double> cur;
    std::vector<ProcState::Row> out;
    for (auto& r : rows) {
        cur[r.pid] = r.cpuSec;
        float cpu = 0;
        auto it = s.prevCpuSec.find(r.pid);
        if (dt > 0 && it != s.prevCpuSec.end() && r.cpuSec >= it->second)
            cpu = (float) (100.0 * (r.cpuSec - it->second) / dt);
        out.push_back({r.name, cpu, r.mem, r.pid});
    }
    s.prevCpuSec.swap(cur);
    s.prevWall = now;
    // Ties go to the lower pid, so every host ranks the same readings the same way.
    std::sort(out.begin(), out.end(), [sortBy](const ProcState::Row& a, const ProcState::Row& b) {
        if (sortBy == 1 ? a.mem != b.mem : a.cpu != b.cpu) return sortBy == 1 ? a.mem > b.mem : a.cpu > b.cpu;
        return a.pid < b.pid;
    });
    if ((int) out.size() > n) out.resize((size_t) n);
    s.top = out;
    return (int) out.size();
}

void registerSystem(Registry& r) {
    // ── system.dev ────────────────────────────────────────────────────
    r.add("dev-host", "system.dev", "( -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(sys(t).text("dev.host"))); });
    r.add("dev-os", "system.dev", "( -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(sys(t).text("dev.os"))); });
    r.add("dev-model", "system.dev", "( -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(sys(t).text("dev.model"))); });
    r.add("dev-chip", "system.dev", "( -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(sys(t).text("dev.chip"))); });
    r.add("uptime", "system.dev", "( -- n ) seconds", [](Tap& t, Vm& vm) { vm.push(inum(t, "uptime", 0)); });
    r.add("loadavg", "system.dev", "( F: -- r ) 1-minute load average", [](Tap& t, Vm& vm) { vm.fpush(num(t, "loadavg")); });
    r.add("thermal", "system.dev", "( -- n ) 0 nominal, 1 fair, 2 serious, 3 critical", [](Tap& t, Vm& vm) {
        vm.push(inum(t, "thermal", 0));
    });

    // ── system.cpu ────────────────────────────────────────────────────
    r.add("cpu-sample", "system.cpu", "( -- cores ) take a sample; loads are since the previous one", [](Tap& t, Vm& vm) {
        vm.push(cpuSample(t));
    });
    r.add("cpu-load", "system.cpu", "( F: -- r ) % busy, all cores", [](Tap& t, Vm& vm) {
        vm.fpush(stateOf<CpuState>(t, "cpu").total);
    });
    r.add("cpu-core", "system.cpu", "( i -- ) F: ( -- r ) % busy, one core", [](Tap& t, Vm& vm) {
        auto& s = stateOf<CpuState>(t, "cpu");
        Cell i = vm.pop();
        if (i < 0 || (size_t) i >= s.core.size()) throw Trap(tapforth::E_RANGE, "no core " + std::to_string(i));
        vm.fpush(s.core[(size_t) i]);
    });

    // ── system.mem ────────────────────────────────────────────────────
    r.add("mem-total", "system.mem", "( F: -- bytes )", [](Tap& t, Vm& vm) { vm.fpush(num(t, "mem.total")); });
    r.add("mem-used", "system.mem", "( F: -- bytes ) app + wired + compressed, as Activity Monitor", [](Tap& t, Vm& vm) {
        vm.fpush(num(t, "mem.used"));
    });
    r.add("swap-used", "system.mem", "( F: -- bytes )", [](Tap& t, Vm& vm) { vm.fpush(num(t, "swap.used")); });

    // ── system.power ──────────────────────────────────────────────────
    r.add("batt-pct", "system.power", "( -- n ) 0..100, -1 if there is no battery", [](Tap& t, Vm& vm) {
        vm.push(inum(t, "batt.pct", -1));
    });
    r.add("batt-charging", "system.power", "( -- flag )", [](Tap& t, Vm& vm) { vm.push(flag(t, "batt.charging")); });
    r.add("on-ac", "system.power", "( -- flag )", [](Tap& t, Vm& vm) { vm.push(flag(t, "on.ac")); });
    r.add("batt-mins", "system.power", "( -- n ) minutes to empty, -1 unknown", [](Tap& t, Vm& vm) {
        vm.push(inum(t, "batt.mins", -1));
    });

    // ── system.disk ───────────────────────────────────────────────────
    r.add("disk-total", "system.disk", "( F: -- bytes )", [](Tap& t, Vm& vm) { vm.fpush(num(t, "disk.total")); });
    r.add("disk-free", "system.disk", "( F: -- bytes )", [](Tap& t, Vm& vm) { vm.fpush(num(t, "disk.free")); });

    // ── system.net ────────────────────────────────────────────────────
    r.add("net-ip", "system.net", "( -- s ) primary IPv4 address", [](Tap& t, Vm& vm) { vm.push(t.str(sys(t).text("net.ip"))); });
    r.add("net-if", "system.net", "( -- s ) primary interface name", [](Tap& t, Vm& vm) { vm.push(t.str(sys(t).text("net.if"))); });
    // Deltas, not totals: lifetime counters are tens of GB, and a binary32 float has 24 bits
    // of mantissa, so (total_now - total_before) in floats would be noise. The host keeps
    // the 64-bit counters per Tap and hands back what moved since this Tap last asked.
    r.add("net-delta", "system.net", "( F: -- rx tx ) bytes since this Tap's previous call (0 0 the first time)",
          [](Tap& t, Vm& vm) {
        auto& s = stateOf<NetState>(t, "net");
        uint64_t rx = 0, tx = 0;
        sys(t).netCounters(rx, tx);
        double drx = (s.primed && rx >= s.rx) ? (double) (rx - s.rx) : 0;
        double dtx = (s.primed && tx >= s.tx) ? (double) (tx - s.tx) : 0;
        s.primed = true;
        s.rx = rx;
        s.tx = tx;
        vm.fpush((float) drx);
        vm.fpush((float) dtx);
    });

    // ── system.wifi ───────────────────────────────────────────────────
    r.add("wifi-rssi", "system.wifi", "( -- dBm ) 0 if unknown", [](Tap& t, Vm& vm) { vm.push(inum(t, "wifi.rssi", 0)); });
    r.add("wifi-ssid", "system.wifi", "( -- s ) empty if unknown", [](Tap& t, Vm& vm) { vm.push(t.str(sys(t).text("wifi.ssid"))); });
    r.add("wifi-on", "system.wifi", "( -- flag )", [](Tap& t, Vm& vm) { vm.push(flag(t, "wifi.on")); });

    // ── system.loc ────────────────────────────────────────────────────
    // Where the device is, as its platform last knew it (no fix is requested by these words).
    r.add("loc-ok", "system.loc", "( -- flag ) a position is known", [](Tap& t, Vm& vm) {
        vm.push(!std::isnan(sys(t).number("loc.lat")) && !std::isnan(sys(t).number("loc.lon")) ? -1 : 0);
    });
    r.add("loc-lat", "system.loc", "( F: -- deg ) latitude, 0 if unknown", [](Tap& t, Vm& vm) { vm.fpush(num(t, "loc.lat")); });
    r.add("loc-lon", "system.loc", "( F: -- deg ) longitude, 0 if unknown", [](Tap& t, Vm& vm) { vm.fpush(num(t, "loc.lon")); });
    r.add("loc-acc", "system.loc", "( F: -- m ) accuracy radius, 0 if unknown", [](Tap& t, Vm& vm) { vm.fpush(num(t, "loc.acc")); });
    r.add("loc-age", "system.loc", "( -- s ) seconds since the fix, -1 if unknown", [](Tap& t, Vm& vm) { vm.push(inum(t, "loc.age", -1)); });
    r.add("loc-place", "system.loc", "( -- s ) the place's name (\"San Jose\"), empty if unknown",
          [](Tap& t, Vm& vm) { vm.push(t.str(sys(t).text("loc.place"))); });

    // ── system.proc ───────────────────────────────────────────────────
    r.add("proc-top", "system.proc", "( n sortby -- count ) snapshot the top n processes (sort:cpu|sort:mem)",
          [](Tap& t, Vm& vm) {
        Cell sortBy = vm.pop(), n = vm.pop();
        vm.push(procSample(t, std::clamp((int) n, 0, 64), sortBy));
    });
    auto row = [](Tap& t, Vm& vm) -> ProcState::Row& {
        auto& s = stateOf<ProcState>(t, "proc");
        Cell i = vm.pop();
        if (i < 0 || (size_t) i >= s.top.size()) throw Trap(tapforth::E_RANGE, "no process row " + std::to_string(i));
        return s.top[(size_t) i];
    };
    r.add("proc-name", "system.proc", "( i -- s )", [row](Tap& t, Vm& vm) { vm.push(t.str(row(t, vm).name)); });
    r.add("proc-cpu", "system.proc", "( i -- ) F: ( -- r ) % of one core", [row](Tap& t, Vm& vm) { vm.fpush(row(t, vm).cpu); });
    r.add("proc-mem", "system.proc", "( i -- ) F: ( -- bytes ) resident", [row](Tap& t, Vm& vm) {
        vm.fpush((float) row(t, vm).mem);
    });
}

}  // namespace taphost
