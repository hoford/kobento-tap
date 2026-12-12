// The conformance runner: runs one case directory with deterministic services and returns its
// trace. The Java port (java/.../Conform.java) implements the same runner; a case passes when
// both print exactly its expected.txt. docs/PARITY.md describes the format.
//
// A case directory holds:
//   tap.json, main.fs     the Tap (bound as instance "t")
//   shape.json            optional; else conformance/shape.json
//   fixtures.json         optional; services, clock, seed, canned replies (host/fixtures.h),
//                         "ceiling": {limits}, "also": [{"instance", "dir"}] more Taps
//   script.txt            optional; else "tick". One command a line:
//                           tick                    run what is due
//                           advance <ms>            move the clock, then tick
//                           run <ms>                advance in 10 ms steps, ticking each
//                           action <url>            queue a document action (tap://t/...)
//                           visible 0|1
//                           lower <word> [in=expr]  lower an rc: word of Tap t
//                           image                   save and reload t's image; print its hash
//                           limits                  t's effective Tap Limits
//                           # comment
//   expected.txt          the trace both runners must print
#pragma once

#include <string>

namespace taphost {

// Where a run spent its time, for the benchmark (bench/README.md). Loading covers reading,
// compiling and linking every Tap of the case and running its main word; the script covers its
// commands, so callbacks and frames. executed counts the VM instructions the script ran.
struct ConformTiming {
    double loadNs = 0, scriptNs = 0;
    uint64_t executed = 0;
};

std::string runConformCase(const std::string& caseDir, const std::string& defaultShape,
                           ConformTiming* timing = nullptr);

// FNV-1a 32, for code and image hashes in traces.
uint32_t fnv1a(const void* data, size_t n);

}  // namespace taphost
