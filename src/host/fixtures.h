// Deterministic services for conformance runs and tests: canned HTTP replies, a Google account
// with canned answers, and fixed system readings. The Java port has the same fixtures
// (java/.../Fixtures.java), configured from the same files, so a conformance case runs the
// same way on both.
//
// A case's fixtures come from "fixtures.json" next to its tap.json:
//   {"http":   {"<url>": {"status": 200, "body": "...", "error": ""}},
//    "google": {"account": "ada@example.com", "<op>": {"status": 0, "json": [...]}},
//    "system": {"text": {"dev.host": "bench"}, "number": {"mem.total": 8e9},
//               "cpu": [[busy, total], ...] (one sample per call, per core pairs),
//               "net": [[rx, tx], ...], "procs": [[{"name","cpuSec","mem","pid"}...], ...],
//               "wall": [0, 1, 2, ...]},
//    "services": ["web", "storage", "compute", "google", "system"],   // which are provided
//    "clock": {"epoch": 1767225600, "tz": 0}, "seed": 1}
#pragma once

#include "host/services.h"
#include "json/json.h"

namespace taphost {

struct FixtureWeb : WebService {
    tj::Value replies;   // url → {status, body, error}
    void request(const HttpReq& req, std::function<void(HttpResp)> done) override;
};

struct FixtureGoogle : GoogleService {
    tj::Value answers;   // "account", op → {status, json}
    bool provides(const std::string& group) override;
    std::string account() override;
    void call(const std::string& op, const std::map<std::string, std::string>& args,
              std::function<void(GoogleResult)> done) override;
};

struct FixtureSystem : SystemService {
    tj::Value spec;
    size_t cpuAt = 0, netAt = 0, procAt = 0, wallAt = 0;
    bool provides(const std::string& group) override;
    std::string text(const std::string& key) override;
    double number(const std::string& key) override;
    CpuTicks cpu() override;
    void netCounters(uint64_t& rx, uint64_t& tx) override;
    std::vector<ProcRow> procs() override;
    double wallSec() override;
};

// Services from a fixtures.json value (an empty value: every service, no canned data).
Services fixtureServices(const tj::Value& fixtures, std::shared_ptr<ManualClock>& clock);

}  // namespace taphost
