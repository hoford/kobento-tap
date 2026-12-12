package dev.kobento.tap.vm;

import dev.kobento.tap.CLib;
import dev.kobento.tap.host.Text;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;

import static dev.kobento.tap.vm.Op.*;

// The TapForth compiler (tapforth::Compiler): outer interpreter, colon definitions, control
// flow, rc: words, and lowering of rc: words to RC expressions. Source text is a byte string.
public final class Compiler {
    private static final class Word {
        enum Kind { Prim, Colon, Const, FConst, Var, Sys, SConst }
        final Kind kind;
        final int v;        // opcode, xt, value, address, or import slot (uint32)
        final float f;
        final boolean pure; // usable inside rc:
        Word(Kind kind, int v, float f, boolean pure) { this.kind = kind; this.v = v; this.f = f; this.pure = pure; }
    }

    private static final class PrimDef {
        final String name; final int op; final boolean pure;
        PrimDef(String n, int o, boolean p) { name = n; op = o; pure = p; }
    }
    private static PrimDef P(String n, int o, boolean p) { return new PrimDef(n, o, p); }

    // `pure` marks the float words an rc: word may use: each maps onto an RC expression op.
    private static final PrimDef[] kPrims = {
        P("dup", OP_DUP, false), P("drop", OP_DROP, false), P("swap", OP_SWAP, false),
        P("over", OP_OVER, false), P("rot", OP_ROT, false), P("-rot", OP_NROT, false),
        P("nip", OP_NIP, false), P("tuck", OP_TUCK, false), P("pick", OP_PICK, false),
        P("2dup", OP_2DUP, false), P("2drop", OP_2DROP, false), P("?dup", OP_QDUP, false),
        P("depth", OP_DEPTH, false), P(">r", OP_TOR, false), P("r>", OP_RFROM, false), P("r@", OP_RFETCH, false),
        P("+", OP_ADD, false), P("-", OP_SUB, false), P("*", OP_MUL, false), P("/", OP_DIV, false),
        P("mod", OP_MOD, false), P("negate", OP_NEG, false), P("abs", OP_ABS, false),
        P("min", OP_MIN, false), P("max", OP_MAX, false), P("and", OP_AND, false), P("or", OP_OR, false),
        P("xor", OP_XOR, false), P("invert", OP_INVERT, false), P("lshift", OP_LSHIFT, false),
        P("rshift", OP_RSHIFT, false), P("=", OP_EQ, false), P("<>", OP_NE, false), P("<", OP_LT, false),
        P(">", OP_GT, false), P("<=", OP_LE, false), P(">=", OP_GE, false), P("0=", OP_ZEQ, false),
        P("0<", OP_ZLT, false), P("0>", OP_ZGT, false), P("1+", OP_INC, false), P("1-", OP_DEC, false),
        P("@", OP_FETCH, false), P("!", OP_STORE, false), P("c@", OP_CFETCH, false), P("c!", OP_CSTORE, false),
        P("+!", OP_PSTORE, false), P("f@", OP_FFETCH, false), P("f!", OP_FSTORE, false),
        P("cells", OP_CELLS, false), P("floats", OP_CELLS, false), P("here", OP_HERE, false),
        P("i", OP_I, false), P("j", OP_J, false), P("unloop", OP_UNLOOP, false),
        P("execute", OP_EXEC, false), P("catch", OP_CATCH, false), P("throw", OP_THROW, false),
        P("fdup", OP_FDUP, true), P("fdrop", OP_FDROP, true), P("fswap", OP_FSWAP, true),
        P("fover", OP_FOVER, true), P("frot", OP_FROT, true), P("fnip", OP_FNIP, true),
        P("fdepth", OP_FDEPTH, false),
        P("f+", OP_FADD, true), P("f-", OP_FSUB, true), P("f*", OP_FMUL, true), P("f/", OP_FDIV, true),
        P("fnegate", OP_FNEG, true), P("fabs", OP_FABS, true), P("fmin", OP_FMIN, true),
        P("fmax", OP_FMAX, true), P("fsqrt", OP_FSQRT, true), P("fsin", OP_FSIN, true),
        P("fcos", OP_FCOS, true), P("ftan", OP_FTAN, true), P("fatan2", OP_FATAN2, true),
        P("f**", OP_FPOW, true), P("fmod", OP_FMOD, false), P("ffloor", OP_FFLOOR, true),
        P("fround", OP_FROUND, true), P("fclamp", OP_FCLAMP, true), P("fifelse", OP_FIFELSE, false),
        P("f=", OP_FEQ, false), P("f<>", OP_FNE, false), P("f<", OP_FLT, false), P("f>", OP_FGT, false),
        P("f<=", OP_FLE, false), P("f>=", OP_FGE, false), P("f0=", OP_F0EQ, false),
        P("s>f", OP_S2F, false), P("f>s", OP_F2S, false),
    };

    private static final Set<String> kCompileOnly = new HashSet<>(Arrays.asList(
        "if", "else", "then", "begin", "until", "again", "while", "repeat", "do", "loop", "+loop",
        "exit", "recurse", "[']", ";"));

    private final Vm vm;
    private final Image img;
    private final CompileHost host;
    private final Map<String, Word> dict = new HashMap<>();
    private final Map<String, Integer> importSlots = new HashMap<>();

    // Parse state
    private String src = "";
    private int pos = 0;
    private int line = 1;
    private boolean compiling = false;
    private String current = "";     // word being defined
    private int currentXt = 0;
    private boolean currentPure = false;
    private RcWord currentRc = new RcWord();
    private static final class Ctl {
        final char kind; final int at;   // 'i' if, 'e' else, 'b' begin, 'w' while, 'd' do
        Ctl(char k, int a) { kind = k; at = a; }
    }
    private final List<Ctl> ctl = new ArrayList<>();
    private boolean lastWasLit = false;
    private int lastLit = 0;

    public Compiler(Vm vm, Image img, CompileHost host) {
        this.vm = vm;
        this.img = img;
        this.host = host;
        for (PrimDef p : kPrims) dict.put(p.name, new Word(Word.Kind.Prim, p.op, 0, p.pure));
        defineHostConstants();
    }

    private void defineHostConstants() {
        // In name order: a string constant takes the next string index, so the order is part of
        // the bytecode (and must match the C++ compiler). Byte strings: String order is byte order.
        TreeMap<String, CompileHost.Const> sorted = new TreeMap<>(host.constants);
        for (Map.Entry<String, CompileHost.Const> e : sorted.entrySet()) {
            CompileHost.Const c = e.getValue();
            switch (c.kind) {
                case Int: dict.put(e.getKey(), new Word(Word.Kind.Const, c.i, 0, false)); break;
                case Float: dict.put(e.getKey(), new Word(Word.Kind.FConst, 0, c.f, true)); break;
                case Str: dict.put(e.getKey(), new Word(Word.Kind.SConst, stringIndex(c.s), 0, false)); break;
            }
        }
    }

    private CompileError fail(String msg) { throw new CompileError(msg, line); }

    private static boolean isspace(char c) { return CLib.isspace(c); }

    private static List<String> words(String x) {
        List<String> out = new ArrayList<>();
        int p = 0;
        while (p < x.length()) {
            while (p < x.length() && isspace(x.charAt(p))) p++;
            int b = p;
            while (p < x.length() && !isspace(x.charAt(p))) p++;
            if (p > b) out.add(x.substring(b, p));
        }
        return out;
    }

    private String token() {
        for (;;) {
            while (pos < src.length() && isspace(src.charAt(pos))) {
                if (src.charAt(pos) == '\n') line++;
                pos++;
            }
            if (pos >= src.length()) return "";
            int start = pos;
            while (pos < src.length() && !isspace(src.charAt(pos))) pos++;
            String t = src.substring(start, pos);
            if (t.equals("\\")) {   // comment to end of line
                while (pos < src.length() && src.charAt(pos) != '\n') pos++;
                continue;
            }
            if (t.equals("(")) {    // comment to ')' — kept for rc: stack comments
                String c = untilChar(')');
                if (compiling && currentPure && currentRc.body.isEmpty() && currentRc.inputs.isEmpty() &&
                        currentRc.outputs.isEmpty()) {
                    // ( F: a b -- r )
                    int fpos = c.indexOf("F:");
                    String s = fpos < 0 ? c : c.substring(fpos + 2);
                    int dash = s.indexOf("--");
                    if (dash >= 0) {
                        currentRc.inputs = words(s.substring(0, dash));
                        currentRc.outputs = words(s.substring(dash + 2));
                    }
                }
                continue;
            }
            return t;
        }
    }

    private String untilChar(char c) {
        if (pos < src.length()) pos++;   // the single space after the opening word
        int start = pos;
        while (pos < src.length() && src.charAt(pos) != c) {
            if (src.charAt(pos) == '\n') line++;
            pos++;
        }
        if (pos >= src.length()) fail("missing '" + c + "'");
        String s = src.substring(start, pos);
        pos++;
        return s;
    }

    private void emit8(int b) {
        if (vm.code.size() >= vm.lim.codeBytes) fail("code space full");
        vm.code.add(b);
        vm.isEntry.add(0);
    }
    private void emit16(int v) { emit8(v & 0xFF); emit8((v >> 8) & 0xFF); }
    private void emit32(int v) { for (int k = 0; k < 4; k++) emit8((v >>> (8 * k)) & 0xFF); }
    private void patch32(int at, int v) { for (int k = 0; k < 4; k++) vm.code.set(at + k, v >>> (8 * k)); }
    private int codeHere() { return vm.code.size(); }

    private int stringIndex(String s) {
        for (int k = 0; k < img.strings.size(); k++)
            if (img.strings.get(k).equals(s)) return k;
        if (img.strings.size() >= 65535) fail("too many strings");
        img.strings.add(s);
        return img.strings.size() - 1;
    }

    private int importSlot(String name) {
        Integer it = importSlots.get(name);
        if (it != null) return it;
        Vm.Slot[] fn = {null};
        String[] err = {""};
        if (host.link == null || !host.link.link(name, fn, err)) fail(err[0].isEmpty() ? "cannot link " + name : err[0]);
        int k = img.imports.size() & 0xFFFF;
        img.imports.add(name);
        vm.slots.add(fn[0]);
        vm.slotNames.add(name);
        importSlots.put(name, k);
        return k;
    }

    // Numbers, specified exactly (src/vm/tapforth.cpp Compiler::number):
    //   decimal  [+|-]digit+            the value modulo 2^32 (so 4294967295 is -1)
    //   hex      0x<hex>+ or $<hex>+    likewise
    //   float    [+|-](digit+[.digit*] | .digit+)[(e|E)[+|-]digit*]   "1e", "2.5e-3", "100e",
    //            "1.5": correctly rounded to double, then to binary32.
    // Returns null if `t` is not a number; else {isFloat ? 1 : 0, int bits} with float bits for floats.
    static final class Num { boolean isFloat; int i; float f; }

    static Num number(String t) {
        if (t.isEmpty()) return null;
        int h = t.charAt(0) == '$' ? 1 : (t.length() > 2 && t.charAt(0) == '0' && (t.charAt(1) == 'x' || t.charAt(1) == 'X')) ? 2 : 0;
        if (h != 0 && t.length() > h) {
            int v = 0;
            for (int k = h; k < t.length(); k++) {
                int d = hexVal(t.charAt(k));
                if (d < 0) return null;
                v = (v << 4) | d;
            }
            Num n = new Num();
            n.i = v;
            return n;
        }
        int p = 0;
        boolean neg = false;
        if (t.charAt(p) == '+' || t.charAt(p) == '-') neg = t.charAt(p++) == '-';
        int intStart = p;
        while (p < t.length() && CLib.isdigit(t.charAt(p))) p++;
        if (p == t.length() && p > intStart) {
            int v = 0;
            for (int k = intStart; k < t.length(); k++) v = v * 10 + (t.charAt(k) - '0');
            Num n = new Num();
            n.i = neg ? -v : v;
            return n;
        }
        int digits = p - intStart;
        boolean dotOrE = false;
        if (p < t.length() && t.charAt(p) == '.') {
            dotOrE = true;
            p++;
            while (p < t.length() && CLib.isdigit(t.charAt(p))) { p++; digits++; }
        }
        if (digits == 0) return null;
        int mantEnd = p;
        if (p < t.length() && (t.charAt(p) == 'e' || t.charAt(p) == 'E')) {
            dotOrE = true;
            p++;
            if (p < t.length() && (t.charAt(p) == '+' || t.charAt(p) == '-')) p++;
            while (p < t.length() && CLib.isdigit(t.charAt(p))) p++;
        }
        if (p != t.length() || !dotOrE) return null;
        String x = t;
        // "1e" and "1e+" have no exponent digits: the mantissa alone.
        boolean expDigits = mantEnd < t.length() && CLib.isdigit(t.charAt(t.length() - 1));
        if (!expDigits) x = t.substring(0, mantEnd);
        Num n = new Num();
        n.isFloat = true;
        n.f = (float) CLib.strtod(x);
        return n;
    }

    private static int hexVal(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    // Look up a colon word's xt; null if absent.
    public Integer find(String name) {
        Word w = dict.get(name);
        if (w == null || w.kind != Word.Kind.Colon) return null;
        return w.v;
    }

    // Compile (and run top-level code of) a source text (a byte string). Throws CompileError.
    public void compile(String source) {
        src = source;
        pos = 0;
        line = 1;
        for (;;) {
            String t = token();
            if (t.isEmpty()) break;
            if (compiling) compileWord(t);
            else interpretWord(t);
        }
        if (compiling) fail("unterminated definition '" + current + "'");
        img.code = vm.code.toArray();
        img.isEntry = vm.isEntry.toArray();
        img.data = Arrays.copyOf(vm.mem, vm.here);
    }

    private void interpretWord(String t) {
        lastWasLit = false;
        if (t.equals(":") || t.equals("rc:")) {
            current = token();
            if (current.isEmpty()) fail("name expected after " + t);
            compiling = true;
            currentPure = t.equals("rc:");
            currentRc = new RcWord(current);
            currentXt = codeHere();
            if (vm.code.size() >= vm.lim.codeBytes) fail("code space full");
            ctl.clear();
            // Visible while compiling so the word can be referenced as data (and by recurse).
            return;
        }
        if (t.equals("variable") || t.equals("fvariable")) {
            String n = token();
            if ((long) vm.here + 4 > vm.mem.length) fail("data space full");
            dict.put(n, new Word(Word.Kind.Var, vm.here, 0, false));
            vm.here += 4;
            return;
        }
        if (t.equals("create")) {
            String n = token();
            dict.put(n, new Word(Word.Kind.Var, vm.here, 0, false));
            return;
        }
        if (t.equals("allot")) {
            int n = vm.pop();
            if (n < 0 || (long) vm.here + n > vm.mem.length) fail("data space full");
            vm.here += n;
            return;
        }
        if (t.equals(",")) {
            if ((long) vm.here + 4 > vm.mem.length) fail("data space full");
            vm.store(vm.here, vm.pop());
            vm.here += 4;
            return;
        }
        if (t.equals("f,")) {
            if ((long) vm.here + 4 > vm.mem.length) fail("data space full");
            vm.fstore(vm.here, vm.fpop());
            vm.here += 4;
            return;
        }
        if (t.equals("constant")) { String n = token(); dict.put(n, new Word(Word.Kind.Const, vm.pop(), 0, false)); return; }
        if (t.equals("fconstant")) { String n = token(); dict.put(n, new Word(Word.Kind.FConst, 0, vm.fpop(), true)); return; }
        if (t.equals("'")) {
            String n = token();
            Integer xt = find(n);
            if (xt == null) fail("' needs a colon word: " + n);
            vm.push(xt);
            return;
        }
        if (t.equals("s\"") || t.equals("jp\"")) {
            int k = stringIndex(untilChar('"'));
            vm.push(vm.stringLiteral != null ? vm.stringLiteral.applyAsInt(k) : 0);
            return;
        }
        if (kCompileOnly.contains(t)) fail("'" + t + "' is compile-only");

        Word w = dict.get(t);
        if (w == null) {
            Num num = number(t);
            if (num != null) { if (num.isFloat) vm.fpush(num.f); else vm.push(num.i); return; }
            if (host.isSyscall != null && host.isSyscall.test(t)) {
                int k = importSlot(t);   // fails here if not granted
                vm.fuel = vm.lim.fuel;
                vm.slots.get(k).call(vm);
                return;
            }
            fail("unknown word '" + t + "'");
        }
        vm.fuel = vm.lim.fuel;
        switch (w.kind) {
            case Prim: vm.runPrimitive(w.v); break;
            case Colon: vm.execute(w.v); break;
            case Const: vm.push(w.v); break;
            case FConst: vm.fpush(w.f); break;
            case Var: vm.push(w.v); break;
            case SConst: vm.push(vm.stringLiteral != null ? vm.stringLiteral.applyAsInt(w.v & 0xFFFF) : 0); break;
            case Sys: vm.slots.get(w.v).call(vm); break;
        }
    }

    private void needPure(String t, boolean ok, String why) {
        if (currentPure && !ok) fail("rc: word '" + current + "' uses '" + t + "' (" + why + ")");
    }

    private Ctl back() { return ctl.get(ctl.size() - 1); }
    private Ctl popCtl() { return ctl.remove(ctl.size() - 1); }

    private void compileWord(String t) {
        if (currentPure && !t.equals(";")) {
            // A float constant goes into the lowerable body as its value ("%.9g"), so lowering
            // needs no dictionary.
            Word c = dict.get(t);
            if (c != null && c.kind == Word.Kind.FConst) currentRc.body.add(Text.g((double) c.f, 9) + "e");
            else currentRc.body.add(t);
        }
        boolean wasLit = lastWasLit;
        int lit = lastLit;
        lastWasLit = false;

        if (t.equals(";")) {
            if (!ctl.isEmpty()) fail("unbalanced control flow in '" + current + "'");
            emit8(OP_RET);
            vm.isEntry.set(currentXt, 1);
            dict.put(current, new Word(Word.Kind.Colon, currentXt, 0, currentPure));
            img.words.add(new Image.WordXt(current, currentXt));
            if (currentPure) {
                if (currentRc.inputs.isEmpty() && currentRc.outputs.isEmpty())
                    fail("rc: word '" + current + "' needs a stack comment ( F: in... -- out )");
                img.rcWords.add(currentRc.copy());
            }
            compiling = false;
            return;
        }
        if (t.equals("if")) { needPure(t, false, "branches are not lowerable yet"); emit8(OP_JZ); ctl.add(new Ctl('i', codeHere())); emit32(0); return; }
        if (t.equals("else")) {
            if (ctl.isEmpty() || back().kind != 'i') fail("else without if");
            emit8(OP_JMP);
            int at = codeHere();
            emit32(0);
            patch32(back().at, codeHere());
            ctl.set(ctl.size() - 1, new Ctl('e', at));
            return;
        }
        if (t.equals("then")) {
            if (ctl.isEmpty() || (back().kind != 'i' && back().kind != 'e')) fail("then without if");
            patch32(back().at, codeHere());
            popCtl();
            return;
        }
        if (t.equals("begin")) { needPure(t, false, "loops are not lowerable"); ctl.add(new Ctl('b', codeHere())); return; }
        if (t.equals("until") || t.equals("again")) {
            if (ctl.isEmpty() || back().kind != 'b') fail(t + " without begin");
            emit8(t.equals("until") ? OP_JZ : OP_JMP);
            emit32(back().at);
            popCtl();
            return;
        }
        if (t.equals("while")) {
            if (ctl.isEmpty() || back().kind != 'b') fail("while without begin");
            emit8(OP_JZ);
            ctl.add(new Ctl('w', codeHere()));
            emit32(0);
            return;
        }
        if (t.equals("repeat")) {
            if (ctl.size() < 2 || back().kind != 'w') fail("repeat without while");
            Ctl w = popCtl();
            Ctl b = popCtl();
            if (b.kind != 'b') fail("repeat without begin");
            emit8(OP_JMP);
            emit32(b.at);
            patch32(w.at, codeHere());
            return;
        }
        if (t.equals("do")) { needPure(t, false, "loops are not lowerable"); emit8(OP_DO); ctl.add(new Ctl('d', codeHere())); return; }
        if (t.equals("loop") || t.equals("+loop")) {
            if (ctl.isEmpty() || back().kind != 'd') fail(t + " without do");
            emit8(t.equals("loop") ? OP_LOOP : OP_PLOOP);
            emit32(back().at);
            popCtl();
            return;
        }
        if (t.equals("exit")) { needPure(t, false, "early exit"); emit8(OP_RET); return; }
        if (t.equals("recurse")) { needPure(t, false, "recursion"); emit8(OP_CALL); emit32(currentXt); return; }
        if (t.equals("[']")) {
            needPure(t, false, "execution tokens");
            String n = token();
            Integer xt = find(n);
            if (xt == null) fail("['] needs a colon word: " + n);
            emit8(OP_LIT); emit32(xt);
            return;
        }
        if (t.equals("s\"") || t.equals("jp\"")) {
            needPure(t, false, "strings");
            int k = stringIndex(untilChar('"'));
            emit8(OP_SLIT); emit16(k);
            return;
        }

        Word w = dict.get(t);
        if (w == null) {
            Num num = number(t);
            if (num != null) {
                if (num.isFloat) {
                    emit8(OP_FLIT); emit32(Float.floatToRawIntBits(num.f));
                } else {
                    needPure(t, false, "integer literal; use 2e for a float");
                    emit8(OP_LIT); emit32(num.i);
                    lastWasLit = true;
                    lastLit = num.i;
                }
                return;
            }
            if (host.isSyscall != null && host.isSyscall.test(t)) {
                needPure(t, false, "syscalls are effects");
                if (wasLit && host.checkLiteralArg != null) {
                    String[] err = {""};
                    if (!host.checkLiteralArg.check(t, lit, err)) fail(err[0]);
                }
                int k = importSlot(t);
                emit8(OP_SYS); emit16(k);
                return;
            }
            if (t.equals(current)) fail("'" + current + "' is not defined yet: use recurse");
            fail("unknown word '" + t + "'");
        }
        switch (w.kind) {
            case Prim: needPure(t, w.pure, "not an RC expression op"); emit8(w.v); break;
            case Colon: needPure(t, w.pure, "not an rc: word"); emit8(OP_CALL); emit32(w.v); break;
            case Const:
                needPure(t, false, "integer constant");
                emit8(OP_LIT); emit32(w.v);
                lastWasLit = true;
                lastLit = w.v;
                break;
            case FConst: emit8(OP_FLIT); emit32(Float.floatToRawIntBits(w.f)); break;
            case Var: needPure(t, false, "variables"); emit8(OP_LIT); emit32(w.v); break;
            case SConst: needPure(t, false, "strings"); emit8(OP_SLIT); emit16(w.v & 0xFFFF); break;
            case Sys: needPure(t, false, "syscalls"); emit8(OP_SYS); emit16(w.v & 0xFFFF); break;
        }
    }

    // ── Lowering rc: words to RC expressions ──
    //
    // Lower a pure rc: word to an RC infix expression (the json2rc expression syntax).
    // `bindings` maps the word's input names to expressions (e.g. "@mem.used").
    public static String lower(Image img, String word, Map<String, String> bindings) {
        RcWord w = null;
        for (RcWord r : img.rcWords)
            if (r.name.equals(word)) w = r;
        if (w == null) throw new CompileError("no rc: word '" + word + "'", 0);

        List<String> st = new ArrayList<>();
        for (String in : w.inputs) {
            String b = bindings.get(in);
            st.add(b != null ? b : "@" + in);
        }
        new Lowering(img, word, st).run(w, 0);
        if (st.size() != 1) throw new CompileError("rc: word '" + word + "' must leave exactly one float", 0);
        return st.get(0);
    }

    private static final class Lowering {
        final Image img;
        final String word;
        final List<String> st;
        Lowering(Image img, String word, List<String> st) { this.img = img; this.word = word; this.st = st; }

        String pop() {
            if (st.isEmpty()) throw new CompileError("float stack underflow lowering '" + word + "'", 0);
            return st.remove(st.size() - 1);
        }
        void bin(String op) { String b = pop(), a = pop(); st.add("(" + a + " " + op + " " + b + ")"); }
        void fn1(String f) { String a = pop(); st.add(f + "(" + a + ")"); }
        void fn2(String f) { String b = pop(), a = pop(); st.add(f + "(" + a + ", " + b + ")"); }

        void run(RcWord rw, int depth) {
            if (depth > 16) throw new CompileError("rc: words nest too deep", 0);
            for (String t : rw.body) {
                switch (t) {
                    case "f+": bin("+"); continue;
                    case "f-": bin("-"); continue;
                    case "f*": bin("*"); continue;
                    case "f/": bin("/"); continue;
                    case "fnegate": { String a = pop(); st.add("(0 - " + a + ")"); continue; }
                    case "fabs": fn1("abs"); continue;
                    case "fsqrt": fn1("sqrt"); continue;
                    case "fsin": fn1("sin"); continue;
                    case "fcos": fn1("cos"); continue;
                    case "ftan": fn1("tan"); continue;
                    case "ffloor": fn1("floor"); continue;
                    case "fround": fn1("round"); continue;
                    case "fmin": fn2("min"); continue;
                    case "fmax": fn2("max"); continue;
                    case "f**": fn2("pow"); continue;
                    case "fatan2": fn2("atan2"); continue;
                    case "fclamp": {
                        String hi = pop(), lo = pop(), x = pop();
                        st.add("min(max(" + x + ", " + lo + "), " + hi + ")");
                        continue;
                    }
                    case "fdup": { String a = pop(); st.add(a); st.add(a); continue; }
                    case "fdrop": pop(); continue;
                    case "fswap": { String b = pop(), a = pop(); st.add(b); st.add(a); continue; }
                    case "fover": { String b = pop(), a = pop(); st.add(a); st.add(b); st.add(a); continue; }
                    case "frot": { String c = pop(), b = pop(), a = pop(); st.add(b); st.add(c); st.add(a); continue; }
                    case "fnip": { String b = pop(); pop(); st.add(b); continue; }
                    default: break;
                }
                RcWord inner = null;
                for (RcWord r : img.rcWords)
                    if (r.name.equals(t)) inner = r;
                if (inner != null) { run(inner, depth + 1); continue; }
                // A float literal ("100e", "0.5"); constants are inlined as their value text.
                String x = t;
                if (!x.isEmpty() && (x.charAt(x.length() - 1) == 'e' || x.charAt(x.length() - 1) == 'E'))
                    x = x.substring(0, x.length() - 1);
                int[] end = {0};
                double d = CLib.strtod(x, 0, end);
                // *end != 0: strtod stopped before the end (a NUL byte ends a C string early).
                int nul = x.indexOf('\0');
                int cEnd = nul < 0 ? x.length() : nul;
                if (x.isEmpty() || end[0] < cEnd) throw new CompileError("cannot lower '" + t + "' in '" + word + "'", 0);
                String s = Text.g(d, 9);
                st.add(s.indexOf('.') < 0 && s.indexOf('e') < 0 ? s + ".0" : s);
            }
        }
    }
}
