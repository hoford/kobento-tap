package dev.kobento.tap;

// The few C library functions the C++ code calls on text, with their C-locale semantics, so
// the port parses exactly what C++ parses: strtod (with the end position), strtoul, isspace,
// isalnum. Strings are byte strings (see Bytes).
public final class CLib {
    private CLib() {}

    // C isspace in the "C" locale.
    public static boolean isspace(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
    // C isalnum in the "C" locale (ASCII only).
    public static boolean isalnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
    public static boolean isdigit(char c) { return c >= '0' && c <= '9'; }
    static int hexVal(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    private static boolean ci(String s, int at, String word) {
        if (at + word.length() > s.length()) return false;
        for (int k = 0; k < word.length(); k++)
            if (Character.toLowerCase(s.charAt(at + k)) != word.charAt(k)) return false;
        return true;
    }

    // strtod(s + start, &end): returns the value; end[0] is the index after the number, or
    // `start` when nothing was converted. Decimal (correctly rounded, as Double.parseDouble),
    // hexadecimal floats, inf/infinity, nan/nan(chars), leading white space and a sign.
    public static double strtod(String s, int start, int[] end) {
        int n = s.length(), i = start;
        while (i < n && isspace(s.charAt(i))) i++;
        int numStart = i;
        boolean neg = false;
        if (i < n && (s.charAt(i) == '+' || s.charAt(i) == '-')) { neg = s.charAt(i) == '-'; i++; }
        if (ci(s, i, "inf")) {
            i += 3;
            if (ci(s, i, "inity")) i += 5;
            if (end != null) end[0] = i;
            return neg ? Double.NEGATIVE_INFINITY : Double.POSITIVE_INFINITY;
        }
        if (ci(s, i, "nan")) {
            i += 3;
            if (i < n && s.charAt(i) == '(') {
                int j = i + 1;
                while (j < n && (isalnum(s.charAt(j)) || s.charAt(j) == '_')) j++;
                if (j < n && s.charAt(j) == ')') i = j + 1;
            }
            if (end != null) end[0] = i;
            return Double.NaN;
        }
        if (i + 1 < n && s.charAt(i) == '0' && (s.charAt(i + 1) == 'x' || s.charAt(i + 1) == 'X')) {
            int j = i + 2, digits = 0;
            StringBuilder mant = new StringBuilder();
            while (j < n && hexVal(s.charAt(j)) >= 0) { mant.append(s.charAt(j)); j++; digits++; }
            if (j < n && s.charAt(j) == '.') {
                int k = j + 1;
                StringBuilder frac = new StringBuilder();
                while (k < n && hexVal(s.charAt(k)) >= 0) { frac.append(s.charAt(k)); k++; digits++; }
                if (digits > 0) { mant.append('.').append(frac); j = k; }
            }
            if (digits > 0) {
                String exp = "0";
                if (j < n && (s.charAt(j) == 'p' || s.charAt(j) == 'P')) {
                    int k = j + 1;
                    int es = k;
                    if (k < n && (s.charAt(k) == '+' || s.charAt(k) == '-')) k++;
                    if (k < n && isdigit(s.charAt(k))) {
                        while (k < n && isdigit(s.charAt(k))) k++;
                        exp = s.substring(es, k);
                        j = k;
                    }
                }
                String m = mant.toString();
                if (m.startsWith(".")) m = "0" + m;
                if (m.endsWith(".")) m = m + "0";
                double v;
                try {
                    v = Double.parseDouble("0x" + m + "p" + exp);
                } catch (NumberFormatException e) {
                    // An exponent too long for Java's parser: decide by its sign.
                    v = exp.startsWith("-") ? 0.0 : (new java.math.BigInteger(m.replace(".", ""), 16).signum() == 0 ? 0.0 : Double.POSITIVE_INFINITY);
                }
                if (end != null) end[0] = j;
                return neg ? -v : v;
            }
            // "0x" with no hex digits: just the "0".
        }
        int j = i, digits = 0;
        while (j < n && isdigit(s.charAt(j))) { j++; digits++; }
        if (j < n && s.charAt(j) == '.') {
            j++;
            while (j < n && isdigit(s.charAt(j))) { j++; digits++; }
        }
        if (digits == 0) {
            if (end != null) end[0] = start;
            return 0;
        }
        if (j < n && (s.charAt(j) == 'e' || s.charAt(j) == 'E')) {
            int k = j + 1;
            if (k < n && (s.charAt(k) == '+' || s.charAt(k) == '-')) k++;
            if (k < n && isdigit(s.charAt(k))) {
                while (k < n && isdigit(s.charAt(k))) k++;
                j = k;
            }
        }
        if (end != null) end[0] = j;
        return parseDecimal(s.substring(numStart, j));
    }

    // A validated decimal float text ([sign] digits [. digits] [e [sign] digits]), correctly
    // rounded. Exponents too large for Java's parser are clamped (the result is 0 or inf either way).
    private static double parseDecimal(String t) {
        try {
            return Double.parseDouble(t);
        } catch (NumberFormatException e) {
            int ePos = Math.max(t.indexOf('e'), t.indexOf('E'));
            String mant = t.substring(0, ePos);
            boolean expNeg = t.charAt(ePos + 1) == '-';
            boolean neg = mant.startsWith("-");
            boolean zero = mant.replaceAll("[^1-9]", "").isEmpty();
            double v = zero ? 0.0 : (expNeg ? 0.0 : Double.POSITIVE_INFINITY);
            return neg ? -v : v;
        }
    }

    // strtod on a whole string: the value, ignoring what follows.
    public static double strtod(String s) { return strtod(s, 0, null); }

    // strtoul(s + start, nullptr, base) for base 10 or 16: the unsigned 64-bit result as a long.
    // Leading white space, a sign (a '-' negates modulo 2^64), "0x" for base 16, saturating at
    // ULONG_MAX. Stops at `limit` (exclusive).
    public static long strtoul(String s, int start, int limit, int base) {
        int i = start;
        while (i < limit && isspace(s.charAt(i))) i++;
        boolean neg = false;
        if (i < limit && (s.charAt(i) == '+' || s.charAt(i) == '-')) { neg = s.charAt(i) == '-'; i++; }
        if (base == 16 && i + 2 < limit && s.charAt(i) == '0' && (s.charAt(i + 1) == 'x' || s.charAt(i + 1) == 'X')
                && hexVal(s.charAt(i + 2)) >= 0)
            i += 2;
        long v = 0;
        boolean any = false, over = false;
        while (i < limit) {
            int d = base == 16 ? hexVal(s.charAt(i)) : (isdigit(s.charAt(i)) ? s.charAt(i) - '0' : -1);
            if (d < 0) break;
            any = true;
            if (!over) {
                // v * base + d, unsigned, detecting overflow past 2^64 - 1.
                if (Long.compareUnsigned(v, Long.divideUnsigned(-1L - d, base)) > 0) over = true;
                else v = v * base + d;
            }
            i++;
        }
        if (!any) return 0;
        if (over) return -1L;   // ULONG_MAX
        return neg ? -v : v;
    }
}
