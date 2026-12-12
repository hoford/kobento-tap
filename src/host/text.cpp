#include "host/text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace taphost::text {

// NaN prints as "nan" whatever its sign bit: the sign of a NaN depends on the CPU, and the
// Java port cannot match it.
std::string fixed(double v, int prec) {
    if (std::isnan(v)) return "nan";
    char b[512];
    snprintf(b, sizeof b, "%.*f", prec, v);
    return b;
}

std::string g(double v, int prec) {
    if (std::isnan(v)) return "nan";
    char b[64];
    snprintf(b, sizeof b, "%.*g", prec, v);
    return b;
}

static bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r'; }
static bool digit(char c) { return c >= '0' && c <= '9'; }

bool parseInt(const std::string& s, int32_t& out) {
    size_t p = 0;
    while (p < s.size() && space(s[p])) p++;
    bool neg = false;
    if (p < s.size() && (s[p] == '+' || s[p] == '-')) neg = s[p++] == '-';
    if (p >= s.size() || !digit(s[p])) { out = 0; return false; }
    int64_t v = 0;
    for (; p < s.size() && digit(s[p]); p++) {
        v = v * 10 + (s[p] - '0');
        if (v > 2147483648LL) v = 2147483648LL;   // saturate (keeps INT32_MIN reachable)
    }
    v = neg ? -v : v;
    out = v > INT32_MAX ? INT32_MAX : (int32_t) v;
    return true;
}

bool parseFloat(const std::string& s, double& out) {
    size_t p = 0;
    while (p < s.size() && space(s[p])) p++;
    size_t start = p;
    if (p < s.size() && (s[p] == '+' || s[p] == '-')) p++;
    size_t digits = 0;
    while (p < s.size() && digit(s[p])) { p++; digits++; }
    if (p < s.size() && s[p] == '.') {
        p++;
        while (p < s.size() && digit(s[p])) { p++; digits++; }
    }
    if (digits == 0) { out = 0; return false; }
    if (p < s.size() && (s[p] == 'e' || s[p] == 'E')) {
        size_t q = p + 1;
        if (q < s.size() && (s[q] == '+' || s[q] == '-')) q++;
        if (q < s.size() && digit(s[q])) {
            while (q < s.size() && digit(s[q])) q++;
            p = q;
        }
    }
    out = std::strtod(s.substr(start, p - start).c_str(), nullptr);
    return true;
}

Civil civil(int64_t t) {
    int64_t days = t >= 0 ? t / 86400 : -((-t + 86399) / 86400);
    int64_t secs = t - days * 86400;
    Civil c;
    c.hour = (int) (secs / 3600);
    c.minute = (int) (secs % 3600 / 60);
    c.second = (int) (secs % 60);
    c.weekday = (int) (((days % 7) + 11) % 7);   // 1970-01-01 was a Thursday (4)
    // Howard Hinnant's civil_from_days.
    int64_t z = days + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    c.day = (int) (doy - (153 * mp + 2) / 5 + 1);
    c.month = (int) (mp < 10 ? mp + 3 : mp - 9);
    c.year = (int) (y + (c.month <= 2 ? 1 : 0));
    return c;
}

}  // namespace taphost::text
