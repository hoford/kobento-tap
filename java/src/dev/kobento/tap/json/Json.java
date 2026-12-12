package dev.kobento.tap.json;

import dev.kobento.tap.Bytes;
import dev.kobento.tap.CLib;
import dev.kobento.tap.host.Text;

// Minimal JSON for kobento-tap (src/json/json.cpp): Shape and manifest files, and HTTP response
// bodies handed to Taps through the `json` syscall group. Small on purpose; not a general
// library. Text in and out is byte strings (dev.kobento.tap.Bytes).
public final class Json {
    private Json() {}

    private static final class Parser {
        final String src;
        int p;
        final int end;
        String err = "";

        Parser(String s) { src = s; p = 0; end = s.length(); }

        char at(int i) { return i < end ? src.charAt(i) : '\0'; }   // C++ reads the NUL terminator

        void ws() {
            while (p < end) {
                char c = src.charAt(p);
                if (c == ' ' || c == '\n' || c == '\r' || c == '\t') p++;
                else break;
            }
        }
        boolean fail(String m) {
            if (err.isEmpty()) err = m;
            return false;
        }
        static void utf8(StringBuilder out, int cp) {
            if (Integer.compareUnsigned(cp, 0x80) < 0) out.append((char) cp);
            else if (Integer.compareUnsigned(cp, 0x800) < 0) {
                out.append((char) ((0xC0 | (cp >>> 6)) & 0xFF));
                out.append((char) (0x80 | (cp & 0x3F)));
            } else if (Integer.compareUnsigned(cp, 0x10000) < 0) {
                out.append((char) ((0xE0 | (cp >>> 12)) & 0xFF));
                out.append((char) (0x80 | ((cp >>> 6) & 0x3F)));
                out.append((char) (0x80 | (cp & 0x3F)));
            } else {
                out.append((char) ((0xF0 | (cp >>> 18)) & 0xFF));
                out.append((char) (0x80 | ((cp >>> 12) & 0x3F)));
                out.append((char) (0x80 | ((cp >>> 6) & 0x3F)));
                out.append((char) (0x80 | (cp & 0x3F)));
            }
        }
        // std::strtoul(std::string(p, 4).c_str(), nullptr, 16)
        int hex4(int from) { return (int) CLib.strtoul(src, from, from + 4, 16); }

        boolean string(StringBuilder out) {
            if (at(p) != '"') return fail("expected string");
            p++;
            while (p < end && src.charAt(p) != '"') {
                if (src.charAt(p) == '\\') {
                    p++;
                    if (p >= end) return fail("bad escape");
                    switch (src.charAt(p)) {
                        case 'n': out.append('\n'); break;
                        case 't': out.append('\t'); break;
                        case 'r': out.append('\r'); break;
                        case 'b': out.append('\b'); break;
                        case 'f': out.append('\f'); break;
                        case 'u': {
                            if (end - p < 5) return fail("bad \\u");
                            int cp = hex4(p + 1);
                            p += 4;
                            if (Integer.compareUnsigned(cp, 0xD800) >= 0 && Integer.compareUnsigned(cp, 0xDC00) < 0
                                    && end - p > 6 && src.charAt(p + 1) == '\\' && src.charAt(p + 2) == 'u') {
                                int lo = hex4(p + 3);
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                                p += 6;
                            }
                            utf8(out, cp);
                            break;
                        }
                        default: out.append(src.charAt(p));
                    }
                    p++;
                } else {
                    out.append(src.charAt(p++));
                }
            }
            if (p >= end) return fail("unterminated string");
            p++;
            return true;
        }

        boolean startsWith(String w) { return end - p >= w.length() && src.startsWith(w, p); }

        boolean value(JsonValue v, int depth) {
            if (depth > 64) return fail("too deep");
            ws();
            if (p >= end) return fail("unexpected end");
            char c = src.charAt(p);
            if (c == '{') {
                v.t = JsonValue.Type.Obj;
                p++;
                ws();
                if (p < end && src.charAt(p) == '}') { p++; return true; }
                for (;;) {
                    ws();
                    StringBuilder k = new StringBuilder();
                    if (!string(k)) return false;
                    ws();
                    if (p >= end || src.charAt(p) != ':') return fail("expected ':'");
                    p++;
                    JsonValue child = new JsonValue();
                    if (!value(child, depth + 1)) return false;
                    v.o.add(new JsonValue.Member(k.toString(), child));
                    ws();
                    if (p < end && src.charAt(p) == ',') { p++; continue; }
                    if (p < end && src.charAt(p) == '}') { p++; return true; }
                    return fail("expected ',' or '}'");
                }
            }
            if (c == '[') {
                v.t = JsonValue.Type.Arr;
                p++;
                ws();
                if (p < end && src.charAt(p) == ']') { p++; return true; }
                for (;;) {
                    JsonValue child = new JsonValue();
                    if (!value(child, depth + 1)) return false;
                    v.a.add(child);
                    ws();
                    if (p < end && src.charAt(p) == ',') { p++; continue; }
                    if (p < end && src.charAt(p) == ']') { p++; return true; }
                    return fail("expected ',' or ']'");
                }
            }
            if (c == '"') {
                v.t = JsonValue.Type.Str;
                StringBuilder sb = new StringBuilder();
                boolean ok = string(sb);
                v.s = sb.toString();
                return ok;
            }
            if (startsWith("true")) { v.t = JsonValue.Type.Bool; v.b = true; p += 4; return true; }
            if (startsWith("false")) { v.t = JsonValue.Type.Bool; p += 5; return true; }
            if (startsWith("null")) { v.t = JsonValue.Type.Null; p += 4; return true; }
            int[] e = {p};
            double d = CLib.strtod(src, p, e);
            if (e[0] == p) return fail("unexpected character");
            v.t = JsonValue.Type.Num;
            v.n = d;
            p = e[0];
            return true;
        }
    }

    private static void reset(JsonValue v) {
        v.t = JsonValue.Type.Null;
        v.b = false;
        v.n = 0;
        v.s = "";
        v.a.clear();
        v.o.clear();
    }

    // Parse `text` into `out` (reset first; on failure it holds what was parsed). err[0], if
    // given, gets "<what> at offset N".
    public static boolean parse(String text, JsonValue out, String[] err) {
        Parser ps = new Parser(text);
        reset(out);
        boolean ok = ps.value(out, 0);
        if (ok) {
            ps.ws();
            if (ps.p != ps.end) ok = ps.fail("trailing characters");
        }
        if (!ok && err != null) err[0] = ps.err + " at offset " + ps.p;
        return ok;
    }

    public static boolean parse(String text, JsonValue out) { return parse(text, out, null); }

    public static boolean parseFile(String path, JsonValue out, String[] err) {
        String text = Bytes.readFile(path);
        if (text == null) {
            if (err != null) err[0] = "cannot open " + path;
            return false;
        }
        String[] e = {""};
        if (!parse(text, out, e)) {
            if (err != null) err[0] = path + ": " + e[0];
            return false;
        }
        return true;
    }

    public static String quote(String s) {
        StringBuilder o = new StringBuilder("\"");
        for (int k = 0; k < s.length(); k++) {
            char c = s.charAt(k);
            if (c == '"' || c == '\\') { o.append('\\'); o.append(c); }
            else if (c == '\n') o.append("\\n");
            else if (c < 0x20) o.append(String.format("\\u%04x", (int) c));
            else o.append(c);
        }
        return o.append('"').toString();
    }

    // Compact JSON text; numbers as %.17g (exact round trip).
    public static String dump(JsonValue v) {
        switch (v.t) {
            case Null: return "null";
            case Bool: return v.b ? "true" : "false";
            case Num: return Text.g(v.n, 17);
            case Str: return quote(v.s);
            case Arr: {
                StringBuilder o = new StringBuilder("[");
                for (int k = 0; k < v.a.size(); k++) o.append(k > 0 ? "," : "").append(dump(v.a.get(k)));
                return o.append("]").toString();
            }
            case Obj: {
                StringBuilder o = new StringBuilder("{");
                for (int k = 0; k < v.o.size(); k++)
                    o.append(k > 0 ? "," : "").append(quote(v.o.get(k).key)).append(":").append(dump(v.o.get(k).value));
                return o.append("}").toString();
            }
        }
        return "null";
    }
}
