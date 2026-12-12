package dev.kobento.tap.json;

import dev.kobento.tap.CLib;

import java.util.ArrayList;
import java.util.List;

// tj::Value (src/json/json.h): one JSON value. Strings are byte strings (dev.kobento.tap.Bytes).
public final class JsonValue {
    public enum Type { Null, Bool, Num, Str, Arr, Obj }

    public static final class Member {
        public final String key;
        public final JsonValue value;
        public Member(String key, JsonValue value) { this.key = key; this.value = value; }
    }

    public Type t = Type.Null;
    public boolean b = false;
    public double n = 0;
    public String s = "";
    public final List<JsonValue> a = new ArrayList<>();
    public final List<Member> o = new ArrayList<>();   // object members, in file order

    public JsonValue get(String key) {
        if (t != Type.Obj) return null;
        for (Member kv : o)
            if (kv.key.equals(key)) return kv.value;
        return null;
    }
    // i is an unsigned (size_t) index.
    public JsonValue at(long i) { return (t == Type.Arr && i >= 0 && i < a.size()) ? a.get((int) i) : null; }
    public boolean isNum() { return t == Type.Num; }
    public boolean isStr() { return t == Type.Str; }
    public boolean isObj() { return t == Type.Obj; }
    public boolean isArr() { return t == Type.Arr; }

    public String str(String key) { return str(key, ""); }
    public String str(String key, String def) {
        JsonValue v = get(key);
        return (v != null && v.t == Type.Str) ? v.s : def;
    }
    public double num(String key, double def) {
        JsonValue v = get(key);
        return (v != null && v.t == Type.Num) ? v.n : def;
    }
    public double num(String key) { return num(key, 0); }

    // A path like "current.temperature_2m" or "hourly.time[3]".
    public JsonValue path(String p) {
        JsonValue cur = this;
        int i = 0, n = p.length();
        while (cur != null && i < n) {
            if (p.charAt(i) == '.') { i++; continue; }
            if (p.charAt(i) == '[') {
                int close = p.indexOf(']', i);
                if (close < 0) return null;
                // std::strtoul reads past ']' only if digits continue, which they cannot.
                cur = cur.at(CLib.strtoul(p, i + 1, close, 10));
                i = close + 1;
                continue;
            }
            int end = i;
            while (end < n && p.charAt(end) != '.' && p.charAt(end) != '[') end++;
            cur = cur.get(p.substring(i, end));
            i = end;
        }
        return cur;
    }

    public static JsonValue ofStr(String s) {
        JsonValue v = new JsonValue();
        v.t = Type.Str;
        v.s = s;
        return v;
    }
}
