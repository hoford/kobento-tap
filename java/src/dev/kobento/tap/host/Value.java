package dev.kobento.tap.host;

import dev.kobento.tap.CLib;

// A field value (taphost::Value): a float (double), an int (int64) or a byte string.
public final class Value {
    public enum Type { Float, Int, Str }

    public Type t = Type.Int;
    public double f = 0;
    public long i = 0;
    public String s = "";

    public static Value F(double v) { Value x = new Value(); x.t = Type.Float; x.f = v; return x; }
    public static Value I(long v) { Value x = new Value(); x.t = Type.Int; x.i = v; return x; }
    public static Value S(String v) { Value x = new Value(); x.t = Type.Str; x.s = v; return x; }

    // The tap-line form: 19.4, 3, or the string.
    public String text() {
        if (t == Type.Str) return s;
        if (t == Type.Int) return Long.toString(i);
        return Text.g(f, 6);
    }
    public double num() { return t == Type.Float ? f : t == Type.Int ? (double) i : CLib.strtod(s); }
}
