// System syscall groups, macOS implementation: dev, cpu, mem, power, disk, net.if, wifi,
// proc. Each group is one capability; a Tap gets only the groups its manifest lists.
// The same names are the device-tier ABI on an MCU (battery from a fuel gauge, Wi-Fi from
// the radio...), so a Tap written against them is portable to boards that implement them.
#include "tap_host.h"

#import <CoreWLAN/CoreWLAN.h>
#import <Foundation/Foundation.h>
#include <IOKit/ps/IOPSKeys.h>
#include <IOKit/ps/IOPowerSources.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <net/route.h>
#include <netinet/in.h>
#include <sys/mount.h>
#include <sys/sysctl.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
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

static std::string sysctlString(const char* name) {
    char buf[256];
    size_t n = sizeof buf;
    if (sysctlbyname(name, buf, &n, nullptr, 0) != 0) return {};
    return std::string(buf, strnlen(buf, n));
}

// ── cpu ──────────────────────────────────────────────────────────────────

struct CpuState {
    std::vector<uint64_t> prevBusy, prevTotal;
    std::vector<float> core;
    float total = 0;
};

static int cpuSample(CpuState& s) {
    natural_t count = 0;
    processor_info_array_t info = nullptr;
    mach_msg_type_number_t n = 0;
    if (host_processor_info(mach_host_self(), PROCESSOR_CPU_LOAD_INFO, &count, &info, &n) != KERN_SUCCESS)
        return 0;
    auto* load = reinterpret_cast<processor_cpu_load_info_t>(info);
    bool first = s.prevBusy.size() != count;
    if (first) { s.prevBusy.assign(count, 0); s.prevTotal.assign(count, 0); }
    s.core.assign(count, 0);
    uint64_t sumBusy = 0, sumTotal = 0;
    for (natural_t c = 0; c < count; c++) {
        uint64_t user = load[c].cpu_ticks[CPU_STATE_USER], sys = load[c].cpu_ticks[CPU_STATE_SYSTEM];
        uint64_t nice = load[c].cpu_ticks[CPU_STATE_NICE], idle = load[c].cpu_ticks[CPU_STATE_IDLE];
        uint64_t busy = user + sys + nice, total = busy + idle;
        uint64_t db = busy - s.prevBusy[c], dt = total - s.prevTotal[c];
        s.core[c] = (!first && dt > 0) ? 100.0f * (float) db / (float) dt : 0.0f;
        sumBusy += db;
        sumTotal += dt;
        s.prevBusy[c] = busy;
        s.prevTotal[c] = total;
    }
    s.total = (!first && sumTotal > 0) ? 100.0f * (float) sumBusy / (float) sumTotal : 0.0f;
    vm_deallocate(mach_task_self(), (vm_address_t) info, n * sizeof(integer_t));
    return (int) count;
}

// ── net.if ───────────────────────────────────────────────────────────────

static void netCounters(double& rx, double& tx) {
    rx = tx = 0;
    int mib[] = {CTL_NET, PF_ROUTE, 0, 0, NET_RT_IFLIST2, 0};
    size_t len = 0;
    if (sysctl(mib, 6, nullptr, &len, nullptr, 0) != 0) return;
    std::vector<char> buf(len);
    if (sysctl(mib, 6, buf.data(), &len, nullptr, 0) != 0) return;
    for (char* p = buf.data(); p < buf.data() + len;) {
        auto* ifm = reinterpret_cast<if_msghdr*>(p);
        if (ifm->ifm_msglen == 0) break;
        if (ifm->ifm_type == RTM_IFINFO2) {
            auto* m2 = reinterpret_cast<if_msghdr2*>(p);
            if (!(m2->ifm_flags & IFF_LOOPBACK)) {   // 64-bit counters: if_data wraps at 4 GB
                rx += (double) m2->ifm_data.ifi_ibytes;
                tx += (double) m2->ifm_data.ifi_obytes;
            }
        }
        p += ifm->ifm_msglen;
    }
}

static std::string primaryIp(std::string& ifname) {
    struct ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return {};
    std::string best, bestIf;
    for (auto* a = list; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
        if ((a->ifa_flags & IFF_LOOPBACK) || !(a->ifa_flags & IFF_UP)) continue;
        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr, ip, sizeof ip);
        std::string name = a->ifa_name;
        // Prefer en* (Wi-Fi/Ethernet) over tunnels and bridges.
        bool better = best.empty() || (name.rfind("en", 0) == 0 && bestIf.rfind("en", 0) != 0);
        if (better) { best = ip; bestIf = name; }
    }
    freeifaddrs(list);
    ifname = bestIf;
    return best;
}

// ── proc ─────────────────────────────────────────────────────────────────

struct ProcRow { int pid; std::string name; float cpu; double mem; };
struct ProcState {
    std::unordered_map<int, uint64_t> prevCpuNs;
    double prevWall = 0;
    std::vector<ProcRow> top;
};

static double wallSec() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

static int procSample(ProcState& s, int n, int sortBy) {
    static mach_timebase_info_data_t tb = [] { mach_timebase_info_data_t x; mach_timebase_info(&x); return x; }();
    int cap = proc_listallpids(nullptr, 0);
    std::vector<pid_t> pids((size_t) std::max(cap, 0) + 64);
    int count = proc_listallpids(pids.data(), (int) (pids.size() * sizeof(pid_t)));
    double now = wallSec(), dt = s.prevWall > 0 ? now - s.prevWall : 0;
    std::unordered_map<int, uint64_t> cur;
    std::vector<ProcRow> rows;
    for (int k = 0; k < count; k++) {
        pid_t pid = pids[(size_t) k];
        if (pid <= 0) continue;
        proc_taskinfo ti;
        if (proc_pidinfo(pid, PROC_PIDTASKINFO, 0, &ti, sizeof ti) != (int) sizeof ti) continue;   // not ours
        // Task times are in mach absolute units (ticks on Apple silicon): convert to ns.
        uint64_t ns = (ti.pti_total_user + ti.pti_total_system) * tb.numer / tb.denom;
        cur[pid] = ns;
        float cpu = 0;
        auto it = s.prevCpuNs.find(pid);
        if (dt > 0 && it != s.prevCpuNs.end() && ns >= it->second)
            cpu = (float) (100.0 * (double) (ns - it->second) / (dt * 1e9));
        char name[2 * MAXCOMLEN + 1] = {0};
        proc_name(pid, name, sizeof name);
        rows.push_back({pid, name[0] ? name : std::to_string(pid), cpu, (double) ti.pti_resident_size});
    }
    s.prevCpuNs.swap(cur);
    s.prevWall = now;
    std::sort(rows.begin(), rows.end(), [sortBy](const ProcRow& a, const ProcRow& b) {
        return sortBy == 1 ? a.mem > b.mem : a.cpu > b.cpu;
    });
    if ((int) rows.size() > n) rows.resize((size_t) n);
    s.top = rows;
    return (int) rows.size();
}

void registerSystem(Registry& r) {
    // ── dev ───────────────────────────────────────────────────────────
    r.add("dev-host", "dev", "( -- s )", [](Tap& t, Vm& vm) {
        std::string h = sysctlString("kern.hostname");
        if (h.size() > 6 && h.compare(h.size() - 6, 6, ".local") == 0) h.resize(h.size() - 6);
        vm.push(t.str(h));
    });
    r.add("dev-os", "dev", "( -- s )", [](Tap& t, Vm& vm) {
        vm.push(t.str("macOS " + sysctlString("kern.osproductversion")));
    });
    r.add("dev-model", "dev", "( -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(sysctlString("hw.model"))); });
    r.add("dev-chip", "dev", "( -- s )", [](Tap& t, Vm& vm) { vm.push(t.str(sysctlString("machdep.cpu.brand_string"))); });
    r.add("uptime", "dev", "( -- n ) seconds", [](Tap&, Vm& vm) {
        struct timeval bt;
        size_t n = sizeof bt;
        int mib[2] = {CTL_KERN, KERN_BOOTTIME};
        Cell up = 0;
        if (sysctl(mib, 2, &bt, &n, nullptr, 0) == 0) up = (Cell) (std::time(nullptr) - bt.tv_sec);
        vm.push(up);
    });
    r.add("loadavg", "dev", "( F: -- r ) 1-minute load average", [](Tap&, Vm& vm) {
        double l[3] = {0, 0, 0};
        getloadavg(l, 3);
        vm.fpush((float) l[0]);
    });
    r.add("thermal", "dev", "( -- n ) 0 nominal, 1 fair, 2 serious, 3 critical", [](Tap&, Vm& vm) {
        vm.push((Cell) [[NSProcessInfo processInfo] thermalState]);
    });

    // ── cpu ───────────────────────────────────────────────────────────
    r.add("cpu-sample", "cpu", "( -- cores ) take a sample; loads are since the previous one", [](Tap& t, Vm& vm) {
        vm.push(cpuSample(stateOf<CpuState>(t, "cpu")));
    });
    r.add("cpu-load", "cpu", "( F: -- r ) % busy, all cores", [](Tap& t, Vm& vm) {
        vm.fpush(stateOf<CpuState>(t, "cpu").total);
    });
    r.add("cpu-core", "cpu", "( i -- ) F: ( -- r ) % busy, one core", [](Tap& t, Vm& vm) {
        auto& s = stateOf<CpuState>(t, "cpu");
        Cell i = vm.pop();
        if (i < 0 || (size_t) i >= s.core.size()) throw Trap(tapforth::E_RANGE, "no core " + std::to_string(i));
        vm.fpush(s.core[(size_t) i]);
    });

    // ── mem ───────────────────────────────────────────────────────────
    r.add("mem-total", "mem", "( F: -- bytes )", [](Tap&, Vm& vm) {
        uint64_t m = 0;
        size_t n = sizeof m;
        sysctlbyname("hw.memsize", &m, &n, nullptr, 0);
        vm.fpush((float) m);
    });
    r.add("mem-used", "mem", "( F: -- bytes ) app + wired + compressed, as Activity Monitor", [](Tap&, Vm& vm) {
        vm_statistics64_data_t v;
        mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
        double used = 0;
        if (host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t) &v, &n) == KERN_SUCCESS) {
            vm_size_t page = 0;
            host_page_size(mach_host_self(), &page);
            double app = (double) v.internal_page_count - (double) v.purgeable_count;
            used = (app + (double) v.wire_count + (double) v.compressor_page_count) * (double) page;
        }
        vm.fpush((float) used);
    });
    r.add("swap-used", "mem", "( F: -- bytes )", [](Tap&, Vm& vm) {
        struct xsw_usage sw{};
        size_t n = sizeof sw;
        sysctlbyname("vm.swapusage", &sw, &n, nullptr, 0);
        vm.fpush((float) sw.xsu_used);
    });

    // ── power ─────────────────────────────────────────────────────────
    auto battery = [](int& pct, bool& charging, bool& ac, int& mins) {
        pct = -1; charging = false; ac = true; mins = -1;
        CFTypeRef info = IOPSCopyPowerSourcesInfo();
        if (!info) return;
        CFArrayRef list = IOPSCopyPowerSourcesList(info);
        if (list) {
            for (CFIndex k = 0; k < CFArrayGetCount(list); k++) {
                CFDictionaryRef d = IOPSGetPowerSourceDescription(info, CFArrayGetValueAtIndex(list, k));
                if (!d) continue;
                NSDictionary* nd = (__bridge NSDictionary*) d;
                NSNumber* cur = nd[@kIOPSCurrentCapacityKey];
                NSNumber* max = nd[@kIOPSMaxCapacityKey];
                if (cur && max && max.intValue > 0) pct = (int) (100.0 * cur.doubleValue / max.doubleValue + 0.5);
                charging = [nd[@kIOPSIsChargingKey] boolValue];
                ac = [nd[@kIOPSPowerSourceStateKey] isEqualToString:@kIOPSACPowerValue];
                NSNumber* tte = nd[@kIOPSTimeToEmptyKey];
                if (tte && !ac) mins = tte.intValue;
                break;
            }
            CFRelease(list);
        }
        CFRelease(info);
    };
    r.add("batt-pct", "power", "( -- n ) 0..100, -1 if there is no battery", [battery](Tap&, Vm& vm) {
        int p, m; bool c, a; battery(p, c, a, m); vm.push(p);
    });
    r.add("batt-charging", "power", "( -- flag )", [battery](Tap&, Vm& vm) {
        int p, m; bool c, a; battery(p, c, a, m); vm.push(c ? -1 : 0);
    });
    r.add("on-ac", "power", "( -- flag )", [battery](Tap&, Vm& vm) {
        int p, m; bool c, a; battery(p, c, a, m); vm.push(a ? -1 : 0);
    });
    r.add("batt-mins", "power", "( -- n ) minutes to empty, -1 unknown", [battery](Tap&, Vm& vm) {
        int p, m; bool c, a; battery(p, c, a, m); vm.push(m);
    });

    // ── disk ──────────────────────────────────────────────────────────
    auto volume = [](double& total, double& avail) {
        total = avail = 0;
        // APFS: user data lives on the Data volume; "/" is the sealed system volume.
        NSURL* url = [NSURL fileURLWithPath:@"/System/Volumes/Data"];
        NSDictionary* v = [url resourceValuesForKeys:@[ NSURLVolumeTotalCapacityKey,
                                                        NSURLVolumeAvailableCapacityForImportantUsageKey ]
                                               error:nil];
        if (v) {
            total = [v[NSURLVolumeTotalCapacityKey] doubleValue];
            avail = [v[NSURLVolumeAvailableCapacityForImportantUsageKey] doubleValue];
        }
        if (total <= 0) {
            struct statfs s;
            if (statfs("/", &s) == 0) { total = (double) s.f_blocks * s.f_bsize; avail = (double) s.f_bavail * s.f_bsize; }
        }
    };
    r.add("disk-total", "disk", "( F: -- bytes )", [volume](Tap&, Vm& vm) { double t, a; volume(t, a); vm.fpush((float) t); });
    r.add("disk-free", "disk", "( F: -- bytes )", [volume](Tap&, Vm& vm) { double t, a; volume(t, a); vm.fpush((float) a); });

    // ── net.if ────────────────────────────────────────────────────────
    r.add("net-ip", "net.if", "( -- s ) primary IPv4 address", [](Tap& t, Vm& vm) {
        std::string ifn;
        vm.push(t.str(primaryIp(ifn)));
    });
    r.add("net-if", "net.if", "( -- s ) primary interface name", [](Tap& t, Vm& vm) {
        std::string ifn;
        primaryIp(ifn);
        vm.push(t.str(ifn));
    });
    // Deltas, not totals: lifetime counters are tens of GB, and a binary32 float has 24 bits
    // of mantissa, so (total_now - total_before) in floats would be noise. The host keeps
    // the 64-bit counters per Tap and hands back what moved since this Tap last asked.
    struct NetState { double rx = -1, tx = -1; };
    r.add("net-delta", "net.if", "( F: -- rx tx ) bytes since this Tap's previous call (0 0 the first time)", [](Tap& t, Vm& vm) {
        auto& s = stateOf<NetState>(t, "net");
        double rx, tx;
        netCounters(rx, tx);
        double drx = s.rx < 0 ? 0 : std::max(0.0, rx - s.rx), dtx = s.tx < 0 ? 0 : std::max(0.0, tx - s.tx);
        s.rx = rx;
        s.tx = tx;
        vm.fpush((float) drx);
        vm.fpush((float) dtx);
    });

    // ── wifi ──────────────────────────────────────────────────────────
    r.add("wifi-rssi", "wifi", "( -- dBm ) 0 if unknown", [](Tap&, Vm& vm) {
        @autoreleasepool {
            CWInterface* i = [[CWWiFiClient sharedWiFiClient] interface];
            vm.push(i ? (Cell) i.rssiValue : 0);
        }
    });
    r.add("wifi-ssid", "wifi", "( -- s ) empty without Location permission", [](Tap& t, Vm& vm) {
        @autoreleasepool {
            CWInterface* i = [[CWWiFiClient sharedWiFiClient] interface];
            NSString* s = i ? i.ssid : nil;
            vm.push(t.str(s ? std::string(s.UTF8String) : std::string()));
        }
    });
    r.add("wifi-on", "wifi", "( -- flag )", [](Tap&, Vm& vm) {
        @autoreleasepool {
            CWInterface* i = [[CWWiFiClient sharedWiFiClient] interface];
            vm.push(i && i.powerOn ? -1 : 0);
        }
    });

    // ── proc ──────────────────────────────────────────────────────────
    r.add("proc-top", "proc", "( n sortby -- count ) snapshot the top n processes (sort:cpu|sort:mem)", [](Tap& t, Vm& vm) {
        Cell sortBy = vm.pop(), n = vm.pop();
        vm.push(procSample(stateOf<ProcState>(t, "proc"), std::clamp((int) n, 0, 64), sortBy));
    });
    auto row = [](Tap& t, Vm& vm) -> ProcRow& {
        auto& s = stateOf<ProcState>(t, "proc");
        Cell i = vm.pop();
        if (i < 0 || (size_t) i >= s.top.size()) throw Trap(tapforth::E_RANGE, "no process row " + std::to_string(i));
        return s.top[(size_t) i];
    };
    r.add("proc-name", "proc", "( i -- s )", [row](Tap& t, Vm& vm) { vm.push(t.str(row(t, vm).name)); });
    r.add("proc-cpu", "proc", "( i -- ) F: ( -- r ) % of one core", [row](Tap& t, Vm& vm) { vm.fpush(row(t, vm).cpu); });
    r.add("proc-mem", "proc", "( i -- ) F: ( -- bytes ) resident", [row](Tap& t, Vm& vm) { vm.fpush((float) row(t, vm).mem); });
}

}  // namespace taphost
