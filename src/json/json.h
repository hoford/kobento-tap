// Minimal JSON for kobento-tap: Shape and manifest files, and HTTP response bodies handed
// to Taps through the `json` syscall group. Small on purpose; not a general library.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace tj {

struct Value {
    enum Type { Null, Bool, Num, Str, Arr, Obj };
    Type t = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Value> a;
    std::vector<std::pair<std::string, Value>> o;   // object members, in file order

    const Value* get(const std::string& key) const;
    const Value* at(size_t i) const { return (t == Arr && i < a.size()) ? &a[i] : nullptr; }
    bool isNum() const { return t == Num; }
    bool isStr() const { return t == Str; }
    bool isObj() const { return t == Obj; }
    bool isArr() const { return t == Arr; }
    std::string str(const std::string& key, const std::string& def = "") const;
    double num(const std::string& key, double def = 0) const;
    // A path like "current.temperature_2m" or "hourly.time[3]".
    const Value* path(const std::string& p) const;
};

bool parse(const std::string& text, Value& out, std::string* err = nullptr);
bool parseFile(const std::string& path, Value& out, std::string* err = nullptr);
std::string quote(const std::string& s);
// Compact JSON text; numbers as %.17g (exact round trip).
std::string dump(const Value& v);

}  // namespace tj
