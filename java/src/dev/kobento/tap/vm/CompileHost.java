package dev.kobento.tap.vm;

import java.util.HashMap;
import java.util.Map;
import java.util.function.Predicate;

// What the compiler asks the host.
public final class CompileHost {
    // Link a syscall by name for this Tap: fill fn[0], or return false with err[0] (unknown
    // syscall, or not granted by the manifest).
    public interface Link { boolean link(String name, Vm.Slot[] fn, String[] err); }
    // Called when a syscall is compiled right after an integer literal (e.g. `#temp
    // f>field`), so the host can type-check field use at compile time.
    public interface CheckLiteralArg { boolean check(String sys, int literal, String[] err); }

    // Words the host predefines for this Tap: shape field ids (#temp), actions
    // (act:refresh), config (cfg:lat), units (u:pct). Int, float or string constants.
    public static final class Const {
        public enum Kind { Int, Float, Str }
        public final Kind kind;
        public final int i;
        public final float f;
        public final String s;
        public Const(Kind kind, int i, float f, String s) { this.kind = kind; this.i = i; this.f = f; this.s = s; }
        public static Const ofInt(int v) { return new Const(Kind.Int, v, 0, ""); }
        public static Const ofFloat(float v) { return new Const(Kind.Float, 0, v, ""); }
        public static Const ofStr(String v) { return new Const(Kind.Str, 0, 0, v); }
    }

    public Link link;
    // Is `name` a syscall at all (granted or not)? Lets the compiler say "not granted"
    // rather than "unknown word".
    public Predicate<String> isSyscall;
    public final Map<String, Const> constants = new HashMap<>();
    public CheckLiteralArg checkLiteralArg;
}
