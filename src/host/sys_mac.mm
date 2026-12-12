// The macOS SystemService: the raw readings behind the system.* syscalls (sys_system.cpp does
// the arithmetic on them, identically to the Java port). sysctl, Mach, IOKit, CoreWLAN and
// libproc.
#include "host/services.h"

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

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>

namespace taphost {

static std::string sysctlString(const char* name) {
    char buf[256];
    size_t n = sizeof buf;
    if (sysctlbyname(name, buf, &n, nullptr, 0) != 0) return {};
    return std::string(buf, strnlen(buf, n));
}


static void netTotals(uint64_t& rx, uint64_t& tx) {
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
                rx += m2->ifm_data.ifi_ibytes;
                tx += m2->ifm_data.ifi_obytes;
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

static void battery(int& pct, bool& charging, bool& ac, int& mins) {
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
}

static void volume(double& total, double& avail) {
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
}

struct MacSystem : SystemService {
    bool provides(const std::string& g) override {
        return g == "system.dev" || g == "system.cpu" || g == "system.mem" || g == "system.power" ||
               g == "system.disk" || g == "system.net" || g == "system.wifi" || g == "system.proc";
    }

    std::string text(const std::string& k) override {
        if (k == "dev.host") {
            std::string h = sysctlString("kern.hostname");
            if (h.size() > 6 && h.compare(h.size() - 6, 6, ".local") == 0) h.resize(h.size() - 6);
            return h;
        }
        if (k == "dev.os") return "macOS " + sysctlString("kern.osproductversion");
        if (k == "dev.model") return sysctlString("hw.model");
        if (k == "dev.chip") return sysctlString("machdep.cpu.brand_string");
        if (k == "net.ip" || k == "net.if") {
            std::string ifn, ip = primaryIp(ifn);
            return k == "net.ip" ? ip : ifn;
        }
        if (k == "wifi.ssid") {
            @autoreleasepool {
                CWInterface* i = [[CWWiFiClient sharedWiFiClient] interface];
                NSString* s = i ? i.ssid : nil;
                return s ? std::string(s.UTF8String) : std::string();
            }
        }
        return {};
    }

    double number(const std::string& k) override {
        if (k == "uptime") {
            struct timeval bt;
            size_t n = sizeof bt;
            int mib[2] = {CTL_KERN, KERN_BOOTTIME};
            return sysctl(mib, 2, &bt, &n, nullptr, 0) == 0 ? (double) (std::time(nullptr) - bt.tv_sec) : NAN;
        }
        if (k == "loadavg") { double l[3] = {0, 0, 0}; getloadavg(l, 3); return l[0]; }
        if (k == "thermal") return (double) [[NSProcessInfo processInfo] thermalState];
        if (k == "mem.total") { uint64_t m = 0; size_t n = sizeof m; sysctlbyname("hw.memsize", &m, &n, nullptr, 0); return (double) m; }
        if (k == "mem.used") {
            vm_statistics64_data_t v;
            mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
            if (host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t) &v, &n) != KERN_SUCCESS) return NAN;
            vm_size_t page = 0;
            host_page_size(mach_host_self(), &page);
            double app = (double) v.internal_page_count - (double) v.purgeable_count;
            return (app + (double) v.wire_count + (double) v.compressor_page_count) * (double) page;
        }
        if (k == "swap.used") { struct xsw_usage sw{}; size_t n = sizeof sw; sysctlbyname("vm.swapusage", &sw, &n, nullptr, 0); return (double) sw.xsu_used; }
        if (k == "batt.pct" || k == "batt.charging" || k == "on.ac" || k == "batt.mins") {
            int p, m; bool c, a;
            battery(p, c, a, m);
            return k == "batt.pct" ? p : k == "batt.charging" ? (c ? 1 : 0) : k == "on.ac" ? (a ? 1 : 0) : m;
        }
        if (k == "disk.total" || k == "disk.free") { double t, a; volume(t, a); return k == "disk.total" ? t : a; }
        if (k == "wifi.rssi" || k == "wifi.on") {
            @autoreleasepool {
                CWInterface* i = [[CWWiFiClient sharedWiFiClient] interface];
                if (k == "wifi.rssi") return i ? (double) i.rssiValue : NAN;
                return i && i.powerOn ? 1 : 0;
            }
        }
        return NAN;
    }

    CpuTicks cpu() override {
        CpuTicks out;
        natural_t count = 0;
        processor_info_array_t info = nullptr;
        mach_msg_type_number_t n = 0;
        if (host_processor_info(mach_host_self(), PROCESSOR_CPU_LOAD_INFO, &count, &info, &n) != KERN_SUCCESS) return out;
        auto* load = reinterpret_cast<processor_cpu_load_info_t>(info);
        for (natural_t c = 0; c < count; c++) {
            uint64_t user = load[c].cpu_ticks[CPU_STATE_USER], sys = load[c].cpu_ticks[CPU_STATE_SYSTEM];
            uint64_t nice = load[c].cpu_ticks[CPU_STATE_NICE], idle = load[c].cpu_ticks[CPU_STATE_IDLE];
            out.busy.push_back(user + sys + nice);
            out.total.push_back(user + sys + nice + idle);
        }
        vm_deallocate(mach_task_self(), (vm_address_t) info, n * sizeof(integer_t));
        return out;
    }

    void netCounters(uint64_t& rx, uint64_t& tx) override { netTotals(rx, tx); }

    std::vector<ProcRow> procs() override {
        static mach_timebase_info_data_t tb = [] { mach_timebase_info_data_t x; mach_timebase_info(&x); return x; }();
        int cap = proc_listallpids(nullptr, 0);
        std::vector<pid_t> pids((size_t) std::max(cap, 0) + 64);
        int count = proc_listallpids(pids.data(), (int) (pids.size() * sizeof(pid_t)));
        std::vector<ProcRow> rows;
        for (int k = 0; k < count; k++) {
            pid_t pid = pids[(size_t) k];
            if (pid <= 0) continue;
            proc_taskinfo ti;
            if (proc_pidinfo(pid, PROC_PIDTASKINFO, 0, &ti, sizeof ti) != (int) sizeof ti) continue;   // not ours
            // Task times are in mach absolute units (ticks on Apple silicon): convert to ns.
            uint64_t ns = (ti.pti_total_user + ti.pti_total_system) * tb.numer / tb.denom;
            char name[2 * MAXCOMLEN + 1] = {0};
            proc_name(pid, name, sizeof name);
            rows.push_back({name[0] ? name : std::to_string(pid), (double) ns / 1e9, (double) ti.pti_resident_size, pid});
        }
        return rows;
    }

    double wallSec() override {
        using namespace std::chrono;
        return duration<double>(steady_clock::now().time_since_epoch()).count();
    }
};

std::shared_ptr<SystemService> nativeSystem() { return std::make_shared<MacSystem>(); }

}  // namespace taphost
