// taprun: run a Bento's Taps headless. Prints tap lines (the kobento-net /named format) on
// stdout, and/or pushes them to a kobento-net display with --net.
//
//   taprun bentos/mac-dashboard/bento.json --seconds 5
//   taprun bentos/mac-dashboard/bento.json --net 192.168.1.40:8937
//   taprun bento.json --action 2:tap://top/sort      (send an action 2 s in)
#include "host/tap_host.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace taphost;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr,
                     "usage: taprun <bento.json> [--seconds N] [--net host:port] [--quiet]\n"
                     "              [--imperial] [--verbose] [--action SEC:tap://inst/action?k=v]\n");
        return 2;
    }
    std::string bentoPath = argv[1];
    double seconds = 0;   // 0: forever
    std::string net;
    bool quiet = false;
    HostOptions opt;
    std::vector<std::pair<double, std::string>> actions;
    for (int i = 2; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--seconds" && i + 1 < argc) seconds = std::atof(argv[++i]);
        else if (a == "--net" && i + 1 < argc) net = argv[++i];
        else if (a == "--quiet") quiet = true;
        else if (a == "--imperial") opt.imperial = true;
        else if (a == "--verbose") opt.verbose = true;
        else if (a == "--action" && i + 1 < argc) {
            std::string s = argv[++i];
            size_t c = s.find(':');
            actions.emplace_back(std::atof(s.substr(0, c).c_str()), s.substr(c + 1));
        } else {
            std::fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }

    Bento bento;
    std::string err;
    if (!bento.load(bentoPath, err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    LineSink lines;
    std::unique_ptr<NetSink> netSink;
    MultiSink sink;
    if (!quiet) sink.sinks.push_back(&lines);
    if (!net.empty()) {
        netSink = std::make_unique<NetSink>("http://" + net + "/named");
        sink.sinks.push_back(netSink.get());
    }
    TapHost host(sink, opt);
    if (!host.loadBento(bento))
        for (auto& e : host.errors()) std::fprintf(stderr, "error: %s\n", e.c_str());
    if (host.taps().empty()) return 1;

    auto start = std::chrono::steady_clock::now();
    for (;;) {
        double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (seconds > 0 && t >= seconds) break;
        for (auto it = actions.begin(); it != actions.end();) {
            if (t >= it->first) {
                if (!host.action(it->second)) std::fprintf(stderr, "no tap for %s\n", it->second.c_str());
                it = actions.erase(it);
            } else {
                ++it;
            }
        }
        host.tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    std::fprintf(stderr, "\n%-8s %-14s %10s %8s %7s %12s  %s\n", "instance", "tap", "callbacks", "faults", "code",
                 "instructions", "last error");
    for (auto& t : host.taps())
        std::fprintf(stderr, "%-8s %-14s %10llu %8llu %7zu %12llu  %s\n", t->instance.c_str(), t->manifest.tap.c_str(),
                     (unsigned long long) t->callbacks, (unsigned long long) t->faults, t->image.code.size(),
                     (unsigned long long) t->vm->executed, t->lastError.c_str());
    return 0;
}
