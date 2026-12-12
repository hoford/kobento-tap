#include "json.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace tj {

const Value* Value::get(const std::string& key) const {
    if (t != Obj) return nullptr;
    for (auto& kv : o)
        if (kv.first == key) return &kv.second;
    return nullptr;
}

std::string Value::str(const std::string& key, const std::string& def) const {
    auto* v = get(key);
    return (v && v->t == Str) ? v->s : def;
}

double Value::num(const std::string& key, double def) const {
    auto* v = get(key);
    return (v && v->t == Num) ? v->n : def;
}

const Value* Value::path(const std::string& p) const {
    const Value* cur = this;
    size_t i = 0;
    while (cur && i < p.size()) {
        if (p[i] == '.') { i++; continue; }
        if (p[i] == '[') {
            size_t close = p.find(']', i);
            if (close == std::string::npos) return nullptr;
            cur = cur->at((size_t) std::strtoul(p.c_str() + i + 1, nullptr, 10));
            i = close + 1;
            continue;
        }
        size_t end = p.find_first_of(".[", i);
        if (end == std::string::npos) end = p.size();
        cur = cur->get(p.substr(i, end - i));
        i = end;
    }
    return cur;
}

namespace {

struct Parser {
    const char* p;
    const char* end;
    std::string err;

    void ws() {
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
    }
    bool fail(const char* m) {
        if (err.empty()) err = m;
        return false;
    }
    static void utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) out += (char) cp;
        else if (cp < 0x800) { out += (char) (0xC0 | (cp >> 6)); out += (char) (0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) {
            out += (char) (0xE0 | (cp >> 12)); out += (char) (0x80 | ((cp >> 6) & 0x3F));
            out += (char) (0x80 | (cp & 0x3F));
        } else {
            out += (char) (0xF0 | (cp >> 18)); out += (char) (0x80 | ((cp >> 12) & 0x3F));
            out += (char) (0x80 | ((cp >> 6) & 0x3F)); out += (char) (0x80 | (cp & 0x3F));
        }
    }
    bool string(std::string& out) {
        if (*p != '"') return fail("expected string");
        p++;
        while (p < end && *p != '"') {
            if (*p == '\\') {
                p++;
                if (p >= end) return fail("bad escape");
                switch (*p) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'u': {
                        if (end - p < 5) return fail("bad \\u");
                        unsigned cp = (unsigned) std::strtoul(std::string(p + 1, 4).c_str(), nullptr, 16);
                        p += 4;
                        if (cp >= 0xD800 && cp < 0xDC00 && end - p > 6 && p[1] == '\\' && p[2] == 'u') {
                            unsigned lo = (unsigned) std::strtoul(std::string(p + 3, 4).c_str(), nullptr, 16);
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            p += 6;
                        }
                        utf8(out, cp);
                        break;
                    }
                    default: out += *p;
                }
                p++;
            } else {
                out += *p++;
            }
        }
        if (p >= end) return fail("unterminated string");
        p++;
        return true;
    }
    bool value(Value& v, int depth) {
        if (depth > 64) return fail("too deep");
        ws();
        if (p >= end) return fail("unexpected end");
        char c = *p;
        if (c == '{') {
            v.t = Value::Obj;
            p++;
            ws();
            if (p < end && *p == '}') { p++; return true; }
            for (;;) {
                ws();
                std::string k;
                if (!string(k)) return false;
                ws();
                if (p >= end || *p != ':') return fail("expected ':'");
                p++;
                Value child;
                if (!value(child, depth + 1)) return false;
                v.o.emplace_back(std::move(k), std::move(child));
                ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == '}') { p++; return true; }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            v.t = Value::Arr;
            p++;
            ws();
            if (p < end && *p == ']') { p++; return true; }
            for (;;) {
                Value child;
                if (!value(child, depth + 1)) return false;
                v.a.push_back(std::move(child));
                ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == ']') { p++; return true; }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') { v.t = Value::Str; return string(v.s); }
        if (end - p >= 4 && !std::strncmp(p, "true", 4)) { v.t = Value::Bool; v.b = true; p += 4; return true; }
        if (end - p >= 5 && !std::strncmp(p, "false", 5)) { v.t = Value::Bool; p += 5; return true; }
        if (end - p >= 4 && !std::strncmp(p, "null", 4)) { v.t = Value::Null; p += 4; return true; }
        char* e = nullptr;
        double d = std::strtod(p, &e);
        if (e == p) return fail("unexpected character");
        v.t = Value::Num;
        v.n = d;
        p = e;
        return true;
    }
};

}  // namespace

bool parse(const std::string& text, Value& out, std::string* err) {
    Parser ps{text.data(), text.data() + text.size(), {}};
    out = Value();
    bool ok = ps.value(out, 0);
    if (ok) {
        ps.ws();
        if (ps.p != ps.end) ok = ps.fail("trailing characters");
    }
    if (!ok && err) *err = ps.err + " at offset " + std::to_string(ps.p - text.data());
    return ok;
}

bool parseFile(const std::string& path, Value& out, std::string* err) {
    std::ifstream f(path);
    if (!f) {
        if (err) *err = "cannot open " + path;
        return false;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    std::string e;
    if (!parse(ss.str(), out, &e)) {
        if (err) *err = path + ": " + e;
        return false;
    }
    return true;
}

std::string quote(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else if ((unsigned char) c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o + "\"";
}

std::string dump(const Value& v) {
    switch (v.t) {
        case Value::Null: return "null";
        case Value::Bool: return v.b ? "true" : "false";
        case Value::Num: {
            char b[32];
            snprintf(b, sizeof b, "%.17g", v.n);
            return b;
        }
        case Value::Str: return quote(v.s);
        case Value::Arr: {
            std::string o = "[";
            for (size_t k = 0; k < v.a.size(); k++) o += (k ? "," : "") + dump(v.a[k]);
            return o + "]";
        }
        case Value::Obj: {
            std::string o = "{";
            for (size_t k = 0; k < v.o.size(); k++) o += (k ? "," : "") + quote(v.o[k].first) + ":" + dump(v.o[k].second);
            return o + "}";
        }
    }
    return "null";
}

}  // namespace tj
