package dev.kobento.tap.host;

import dev.kobento.tap.CLib;

import java.math.BigDecimal;
import java.math.MathContext;
import java.math.RoundingMode;

// Text that must come out the same in C++ and Java (src/host/text.h): number formatting with C
// printf semantics, strict number parsing, and civil dates from an epoch.
public final class Text {
    private Text() {}

    private static boolean signBit(double v) { return Double.doubleToRawLongBits(v) < 0; }

    // printf("%.*f", prec, v): exact binary value, rounded half to even; "-0" keeps its sign.
    // NaN prints as "nan" whatever its sign bit: the sign of a NaN depends on the CPU.
    public static String fixed(double v, int prec) {
        if (Double.isNaN(v)) return "nan";
        if (Double.isInfinite(v)) return v < 0 ? "-inf" : "inf";
        if (prec < 0) prec = 6;
        String s = new BigDecimal(v).setScale(prec, RoundingMode.HALF_EVEN).toPlainString();
        if (signBit(v) && !s.startsWith("-")) s = "-" + s;
        return s;
    }

    private static String stripZeros(String s) {
        if (s.indexOf('.') < 0) return s;
        int e = s.length();
        while (e > 0 && s.charAt(e - 1) == '0') e--;
        if (e > 0 && s.charAt(e - 1) == '.') e--;
        return s.substring(0, e);
    }

    // printf("%.*g", prec, v). Precision 0 means 1. Round to P significant digits (exact
    // value, half to even); X is the decimal exponent of the rounded value; P > X >= -4: fixed
    // with P-1-X decimals, else d.ddde±XX; then trailing zeros (and a trailing '.') go.
    public static String g(double v, int prec) {
        if (Double.isNaN(v)) return "nan";
        if (Double.isInfinite(v)) return v < 0 ? "-inf" : "inf";
        int p = prec < 0 ? 6 : prec == 0 ? 1 : prec;
        String sign = signBit(v) ? "-" : "";
        if (v == 0) return sign + "0";
        BigDecimal r = new BigDecimal(Math.abs(v)).round(new MathContext(p, RoundingMode.HALF_EVEN));
        int x = r.precision() - r.scale() - 1;
        if (p > x && x >= -4) {
            return sign + stripZeros(r.setScale(p - 1 - x, RoundingMode.HALF_EVEN).toPlainString());
        }
        String m = stripZeros(r.movePointLeft(x).setScale(p - 1, RoundingMode.HALF_EVEN).toPlainString());
        int ax = Math.abs(x);
        return sign + m + "e" + (x < 0 ? "-" : "+") + (ax < 10 ? "0" : "") + ax;
    }

    private static boolean space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == 0x0B || c == '\f' || c == '\r'; }
    private static boolean digit(char c) { return c >= '0' && c <= '9'; }

    // [space*][+|-]digit+ ; the value saturates to int32. Trailing text is ignored. False if
    // there are no digits (out[0] = 0).
    public static boolean parseInt(String s, int[] out) {
        int p = 0, n = s.length();
        while (p < n && space(s.charAt(p))) p++;
        boolean neg = false;
        if (p < n && (s.charAt(p) == '+' || s.charAt(p) == '-')) neg = s.charAt(p++) == '-';
        if (p >= n || !digit(s.charAt(p))) { out[0] = 0; return false; }
        long v = 0;
        for (; p < n && digit(s.charAt(p)); p++) {
            v = v * 10 + (s.charAt(p) - '0');
            if (v > 2147483648L) v = 2147483648L;   // saturate (keeps INT32_MIN reachable)
        }
        v = neg ? -v : v;
        out[0] = v > Integer.MAX_VALUE ? Integer.MAX_VALUE : (int) v;
        return true;
    }

    // [space*][+|-](digit+[.digit*] | .digit+)([e|E][+|-]digit+)? ; the longest such prefix,
    // converted exactly (correctly rounded to double). False if there are no mantissa digits.
    public static boolean parseFloat(String s, double[] out) {
        int p = 0, n = s.length();
        while (p < n && space(s.charAt(p))) p++;
        int start = p;
        if (p < n && (s.charAt(p) == '+' || s.charAt(p) == '-')) p++;
        int digits = 0;
        while (p < n && digit(s.charAt(p))) { p++; digits++; }
        if (p < n && s.charAt(p) == '.') {
            p++;
            while (p < n && digit(s.charAt(p))) { p++; digits++; }
        }
        if (digits == 0) { out[0] = 0; return false; }
        if (p < n && (s.charAt(p) == 'e' || s.charAt(p) == 'E')) {
            int q = p + 1;
            if (q < n && (s.charAt(q) == '+' || s.charAt(q) == '-')) q++;
            if (q < n && digit(s.charAt(q))) {
                while (q < n && digit(s.charAt(q))) q++;
                p = q;
            }
        }
        out[0] = CLib.strtod(s.substring(start, p));
        return true;
    }

    public static final class Civil {
        public int year, month, day, hour, minute, second, weekday;   // weekday 0 = Sunday
    }

    // seconds since 1970-01-01T00:00 in the wanted zone
    public static Civil civil(long t) {
        long days = t >= 0 ? t / 86400 : -((-t + 86399) / 86400);
        long secs = t - days * 86400;
        Civil c = new Civil();
        c.hour = (int) (secs / 3600);
        c.minute = (int) (secs % 3600 / 60);
        c.second = (int) (secs % 60);
        c.weekday = (int) (((days % 7) + 11) % 7);   // 1970-01-01 was a Thursday (4)
        // Howard Hinnant's civil_from_days.
        long z = days + 719468;
        long era = (z >= 0 ? z : z - 146096) / 146097;
        long doe = z - era * 146097;
        long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        long y = yoe + era * 400;
        long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        long mp = (5 * doy + 2) / 153;
        c.day = (int) (doy - (153 * mp + 2) / 5 + 1);
        c.month = (int) (mp < 10 ? mp + 3 : mp - 9);
        c.year = (int) (y + (c.month <= 2 ? 1 : 0));
        return c;
    }
}
