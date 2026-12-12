// The service providers every build has: the real clock, in-memory and on-disk storage, and
// the built-in compute (FFT). Web (curl) is in sys_net.cpp; the macOS system readings are in
// sys_mac.mm.
#include "host/services.h"
#include "vm/fdlibm.h"

#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace stdfs = std::filesystem;

namespace taphost {

// ── Clock ───────────────────────────────────────────────────────────────

double RealClock::nowMs() {
    using namespace std::chrono;
    static const auto t0 = steady_clock::now();
    return duration<double, std::milli>(steady_clock::now() - t0).count();
}

int64_t RealClock::epoch() { return (int64_t) std::time(nullptr); }

int32_t RealClock::tzOffset() {
    time_t now = std::time(nullptr);
    struct tm lt;
    localtime_r(&now, &lt);
    return (int32_t) lt.tm_gmtoff;
}

// ── Storage ─────────────────────────────────────────────────────────────

bool MemoryStorage::get(const std::string& sc, const std::string& k, std::string& out) {
    auto s = kv.find(sc);
    if (s == kv.end()) return false;
    auto it = s->second.find(k);
    if (it == s->second.end()) return false;
    out = it->second;
    return true;
}
void MemoryStorage::put(const std::string& sc, const std::string& k, const std::string& v) { kv[sc][k] = v; }
bool MemoryStorage::del(const std::string& sc, const std::string& k) {
    auto s = kv.find(sc);
    return s != kv.end() && s->second.erase(k) > 0;
}
std::vector<std::string> MemoryStorage::keys(const std::string& sc) {
    std::vector<std::string> out;
    auto s = kv.find(sc);
    if (s != kv.end()) for (auto& [k, _] : s->second) out.push_back(k);
    return out;
}
size_t MemoryStorage::bytes(const std::string& sc) {
    size_t n = 0;
    auto s = kv.find(sc);
    if (s != kv.end()) for (auto& [k, v] : s->second) n += k.size() + v.size();
    return n;
}
bool MemoryStorage::readFile(const std::string& sc, const std::string& n, std::string& out) {
    auto s = fs.find(sc);
    if (s == fs.end()) return false;
    auto it = s->second.find(n);
    if (it == s->second.end()) return false;
    out = it->second;
    return true;
}
void MemoryStorage::writeFile(const std::string& sc, const std::string& n, const std::string& d) { fs[sc][n] = d; }
bool MemoryStorage::deleteFile(const std::string& sc, const std::string& n) {
    auto s = fs.find(sc);
    return s != fs.end() && s->second.erase(n) > 0;
}
std::vector<std::string> MemoryStorage::files(const std::string& sc) {
    std::vector<std::string> out;
    auto s = fs.find(sc);
    if (s != fs.end()) for (auto& [k, _] : s->second) out.push_back(k);
    return out;
}
size_t MemoryStorage::fileBytes(const std::string& sc) {
    size_t n = 0;
    auto s = fs.find(sc);
    if (s != fs.end()) for (auto& [_, v] : s->second) n += v.size();
    return n;
}

// Scope "tap:cpu" → directory "tap%3Acpu"; keys and file names are already restricted to
// [A-Za-z0-9._-] by the syscall layer.
static std::string dirName(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '.' || c == '_' || c == '-') out += (char) c;
        else { char b[4]; snprintf(b, sizeof b, "%%%02X", c); out += b; }
    }
    return out;
}
static std::string undirName(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size()) { out += (char) std::stoi(s.substr(i + 1, 2), nullptr, 16); i += 2; }
        else out += s[i];
    }
    return out;
}
static std::string slurp(const stdfs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
static void spill(const stdfs::path& p, const std::string& data) {
    stdfs::create_directories(p.parent_path());
    stdfs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(data.data(), (std::streamsize) data.size());
    }
    stdfs::rename(tmp, p);   // whole value or the old one, never half
}

DirStorage::DirStorage(std::string r) : root(std::move(r)) { load(); }

void DirStorage::load() {
    std::error_code ec;
    if (!stdfs::is_directory(root, ec)) return;
    for (auto& scope : stdfs::directory_iterator(root, ec)) {
        if (!scope.is_directory()) continue;
        std::string sc = undirName(scope.path().filename().string());
        for (const char* kind : {"kv", "files"}) {
            stdfs::path d = scope.path() / kind;
            if (!stdfs::is_directory(d, ec)) continue;
            for (auto& f : stdfs::directory_iterator(d, ec)) {
                if (!f.is_regular_file() || f.path().extension() == ".tmp") continue;
                (std::string(kind) == "kv" ? kv : fs)[sc][f.path().filename().string()] = slurp(f.path());
            }
        }
    }
}

void DirStorage::put(const std::string& sc, const std::string& k, const std::string& v) {
    MemoryStorage::put(sc, k, v);
    spill(stdfs::path(root) / dirName(sc) / "kv" / k, v);
}
bool DirStorage::del(const std::string& sc, const std::string& k) {
    std::error_code ec;
    stdfs::remove(stdfs::path(root) / dirName(sc) / "kv" / k, ec);
    return MemoryStorage::del(sc, k);
}
void DirStorage::writeFile(const std::string& sc, const std::string& n, const std::string& d) {
    MemoryStorage::writeFile(sc, n, d);
    spill(stdfs::path(root) / dirName(sc) / "files" / n, d);
}
bool DirStorage::deleteFile(const std::string& sc, const std::string& n) {
    std::error_code ec;
    stdfs::remove(stdfs::path(root) / dirName(sc) / "files" / n, ec);
    return MemoryStorage::deleteFile(sc, n);
}

// ── Compute ─────────────────────────────────────────────────────────────

void BuiltinCompute::fft(std::vector<float>& re, std::vector<float>& im, bool inverse) {
    size_t n = re.size();
    std::vector<double> r(re.begin(), re.end()), i(im.begin(), im.end());
    for (size_t a = 1, j = 0; a < n; a++) {   // bit-reversal permutation
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (a < j) { std::swap(r[a], r[j]); std::swap(i[a], i[j]); }
    }
    const double pi = 3.14159265358979323846;
    for (size_t len = 2; len <= n; len <<= 1) {
        double ang = 2.0 * pi / (double) len * (inverse ? 1.0 : -1.0);
        for (size_t s = 0; s < n; s += len) {
            for (size_t k = 0; k < len / 2; k++) {
                double wr = tapforth::fdlibm::cos(ang * (double) k), wi = tapforth::fdlibm::sin(ang * (double) k);
                size_t a = s + k, b = s + k + len / 2;
                double xr = r[b] * wr - i[b] * wi, xi = r[b] * wi + i[b] * wr;
                r[b] = r[a] - xr; i[b] = i[a] - xi;
                r[a] = r[a] + xr; i[a] = i[a] + xi;
            }
        }
    }
    for (size_t k = 0; k < n; k++) {
        re[k] = (float) (inverse ? r[k] / (double) n : r[k]);
        im[k] = (float) (inverse ? i[k] / (double) n : i[k]);
    }
}

}  // namespace taphost
