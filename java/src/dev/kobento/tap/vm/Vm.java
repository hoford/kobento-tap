package dev.kobento.tap.vm;

import java.util.ArrayList;
import java.util.List;
import java.util.function.IntUnaryOperator;

import static dev.kobento.tap.vm.Err.*;
import static dev.kobento.tap.vm.Op.*;

// TapForth: the VM that runs Taps (src/vm/tapforth.h, tapforth.cpp). A fresh design (not a
// zForth fork), built for this job:
//
//  * token-threaded bytecode in a code space the program cannot write;
//  * a byte-addressed data arena, every access bounds-checked;
//  * 32-bit cells on the data stack, binary32 floats on their own stack (RC's FLOAT, so a
//    pure `rc:` word computes the same bits in the VM and in the player);
//  * host objects (strings, JSON, requests) are opaque handles, never pointers;
//  * a fuel budget per callback, so a looping Tap cannot stall the renderer;
//  * syscalls are imported by name and linked through a host callback that enforces the
//    Tap's capabilities: a syscall that was not granted cannot be compiled or linked.
public final class Vm {
    // A linked syscall slot.
    public interface Slot { void call(Vm vm); }

    public final Limits lim;
    public final ByteBuf code = new ByteBuf();
    public final ByteBuf isEntry = new ByteBuf();   // 1 where a word starts: the only valid EXECUTE targets
    public final byte[] mem;                        // data arena, mem.length == lim.dataBytes
    public int here = 0;                            // next free data byte

    // Import slots, filled by the linker. OP_SYS k calls slots[k].
    public final List<Slot> slots = new ArrayList<>();
    public final List<String> slotNames = new ArrayList<>();
    // String literal k → a string handle (host-owned).
    public IntUnaryOperator stringLiteral;

    public long fuel = 0;       // remaining in the current callback (uint64 in C++)
    public long executed = 0;   // lifetime instruction count (stats)

    private final int[] ds;
    private final int[] rs;     // uint32 values
    private final float[] fs;
    private int dsp = 0, rsp = 0, fsp = 0;

    public Vm() { this(new Limits()); }

    public Vm(Limits l) {
        lim = l;
        mem = new byte[l.dataBytes];
        ds = new int[l.dstack];
        rs = new int[l.rstack];
        fs = new float[l.fstack];
    }

    // ── Stacks ──
    public void push(int v) { if (dsp >= lim.dstack) overflow(E_STACK); ds[dsp++] = v; }
    public int pop() { if (dsp <= 0) underflow(E_STACK); return ds[--dsp]; }
    public int top() { if (dsp <= 0) underflow(E_STACK); return ds[dsp - 1]; }
    private void setTop(int v) { if (dsp <= 0) underflow(E_STACK); ds[dsp - 1] = v; }
    public void fpush(float v) { if (fsp >= lim.fstack) overflow(E_FSTACK); fs[fsp++] = v; }
    public float fpop() { if (fsp <= 0) underflow(E_FSTACK); return fs[--fsp]; }
    public void rpush(int v) { if (rsp >= lim.rstack) overflow(E_RSTACK); rs[rsp++] = v; }
    public int rpop() { if (rsp <= 0) underflow(E_RSTACK); return rs[--rsp]; }
    public int depth() { return dsp; }
    public int fdepth() { return fsp; }
    public void resetStacks() { dsp = rsp = fsp = 0; }
    public int dataStackAt(int i) { return ds[i]; }

    private void overflow(int code) { throw new Trap(code, errName(code) + " overflow"); }
    private void underflow(int code) { throw new Trap(code, errName(code) + " underflow"); }

    // ── Data arena access, bounds-checked ──
    private void checkAddr(int addr, int n) {
        if (addr < 0 || (long) addr + (long) n > mem.length)
            throw new Trap(E_ADDR, "address " + addr + " outside the data arena");
    }
    private int rd32(int a) {
        return (mem[a] & 0xFF) | (mem[a + 1] & 0xFF) << 8 | (mem[a + 2] & 0xFF) << 16 | (mem[a + 3] & 0xFF) << 24;
    }
    private void wr32(int a, int v) {
        mem[a] = (byte) v; mem[a + 1] = (byte) (v >> 8); mem[a + 2] = (byte) (v >> 16); mem[a + 3] = (byte) (v >> 24);
    }
    public int fetch(int a) { checkAddr(a, 4); return rd32(a); }
    public void store(int a, int v) { checkAddr(a, 4); wr32(a, v); }
    public float ffetch(int a) { checkAddr(a, 4); return Float.intBitsToFloat(rd32(a)); }
    public void fstore(int a, float v) { checkAddr(a, 4); wr32(a, Float.floatToRawIntBits(v)); }
    public int cfetch(int a) { checkAddr(a, 1); return mem[a] & 0xFF; }
    public void cstore(int a, int v) { checkAddr(a, 1); mem[a] = (byte) v; }

    // u32 operand at code[at]; `at` is unsigned.
    private int u32(long at) {
        if (at + 4 > code.size()) throw new Trap(E_BADOP, "operand past end of code");
        int i = (int) at;
        return code.get(i) | code.get(i + 1) << 8 | code.get(i + 2) << 16 | code.get(i + 3) << 24;
    }

    private boolean validXt(long xt) { return xt < code.size() && isEntry.get((int) xt) != 0; }

    // Run the word at `xt` (unsigned) to completion. Throws Trap. Callers set `fuel` first.
    public void execute(int xt) {
        long x = xt & 0xFFFFFFFFL;
        if (!validXt(x)) throw new Trap(E_XT, "bad execution token " + Integer.toUnsignedString(xt));
        run(x);
    }

    // Run one primitive opcode (interpret mode).
    public void runPrimitive(int op) {
        // Interpret mode: lay [op RET] past the end of code, run it, take it back.
        int mark = code.size();
        code.add(op);
        code.add(OP_RET);
        isEntry.resize(code.size());
        try {
            run(mark);
        } finally {
            code.resize(mark);
            isEntry.resize(mark);
        }
    }

    private static int flag(boolean b) { return b ? -1 : 0; }

    // Transcendental words are computed in double and rounded once to binary32, here and in
    // the C++ VM, so both give the same bits: a float libm (sinf) and Java's double Math would
    // round differently.

    static int f2s(float f) {
        if (Float.isNaN(f)) return 0;
        if (f >= 2147483647.0f) return Integer.MAX_VALUE;
        if (f <= -2147483648.0f) return Integer.MIN_VALUE;
        return (int) f;
    }

    // C fmin/fmax: a NaN operand gives the other; -0 orders below +0 (arm64 fminnm/fmaxnm).
    static float fmin(float a, float b) {
        if (Float.isNaN(a)) return b;
        if (Float.isNaN(b)) return a;
        return Math.min(a, b);
    }
    static float fmax(float a, float b) {
        if (Float.isNaN(a)) return b;
        if (Float.isNaN(b)) return a;
        return Math.max(a, b);
    }
    // std::round(float): half away from zero.
    static float fround(float x) {
        if (Float.isNaN(x) || Float.isInfinite(x) || Math.abs(x) >= 8388608.0f) return x;
        double ax = Math.abs((double) x);
        double r = Math.floor(ax);
        if (ax - r >= 0.5) r += 1.0;
        return (float) Math.copySign(r, x);
    }
    // std::pow(double, double): C99 special cases Java's pow does not share.
    static double cpow(double a, double b) {
        if (a == 1.0) return 1.0;
        if (a == -1.0 && Double.isInfinite(b)) return 1.0;
        return StrictMath.pow(a, b);
    }

    private void run(long ipStart) {
        final int kSentinel = 0xFFFFFFFF;
        rpush(kSentinel);
        final int baseR = rsp;
        long ip = ipStart;   // uint32
        for (;;) {
            if (fuel == 0) throw new Trap(E_FUEL, "out of fuel");
            fuel--;
            executed++;
            if (ip >= code.size()) throw new Trap(E_BADOP, "ip past end of code");
            int op = code.get((int) ip++);
            switch (op) {
                case OP_NOP: break;
                case OP_LIT: push(u32(ip)); ip += 4; break;
                case OP_FLIT: { int b = u32(ip); fpush(Float.intBitsToFloat(b)); ip += 4; break; }
                case OP_SLIT: {
                    if (ip + 2 > code.size()) throw new Trap(E_BADOP, "operand past end");
                    int k = code.get((int) ip) | (code.get((int) ip + 1) << 8);
                    ip += 2;
                    push(stringLiteral != null ? stringLiteral.applyAsInt(k) : 0);
                    break;
                }
                case OP_CALL: { int t = u32(ip); rpush((int) (ip + 4)); ip = t & 0xFFFFFFFFL; break; }
                case OP_RET: {
                    if (rsp < baseR) throw new Trap(E_RSTACK, "return stack unbalanced (>r without r>?)");
                    int r = rpop();
                    ip = r & 0xFFFFFFFFL;
                    if (r == kSentinel) return;
                    break;
                }
                case OP_JMP: ip = u32(ip) & 0xFFFFFFFFL; break;
                case OP_JZ: { int t = u32(ip); ip = pop() == 0 ? (t & 0xFFFFFFFFL) : ip + 4; break; }
                case OP_SYS: {
                    if (ip + 2 > code.size()) throw new Trap(E_BADOP, "operand past end");
                    int k = code.get((int) ip) | (code.get((int) ip + 1) << 8);
                    ip += 2;
                    if (k >= slots.size() || slots.get(k) == null) throw new Trap(E_DENIED, "unlinked syscall slot");
                    slots.get(k).call(this);
                    break;
                }
                case OP_EXEC: {
                    long xt = pop() & 0xFFFFFFFFL;
                    if (!validXt(xt)) throw new Trap(E_XT, "bad execution token");
                    rpush((int) ip);
                    ip = xt;
                    break;
                }
                case OP_CATCH: {
                    int xt = pop();
                    int d = dsp, r = rsp, f = fsp;
                    try {
                        execute(xt);
                        push(0);
                    } catch (Trap t) {
                        if (t.code == E_FUEL) throw t;   // fuel is not catchable: the host decides
                        dsp = d; rsp = r; fsp = f;
                        push(t.code);
                    }
                    break;
                }
                case OP_THROW: { int n = pop(); if (n != 0) throw new Trap(n, "throw " + errName(n)); break; }

                case OP_DUP: { int a = top(); push(a); break; }
                case OP_DROP: pop(); break;
                case OP_SWAP: { int b = pop(), a = pop(); push(b); push(a); break; }
                case OP_OVER: { int b = pop(), a = pop(); push(a); push(b); push(a); break; }
                case OP_ROT: { int c = pop(), b = pop(), a = pop(); push(b); push(c); push(a); break; }
                case OP_NROT: { int c = pop(), b = pop(), a = pop(); push(c); push(a); push(b); break; }
                case OP_NIP: { int b = pop(); pop(); push(b); break; }
                case OP_TUCK: { int b = pop(), a = pop(); push(b); push(a); push(b); break; }
                case OP_PICK: {
                    int n = pop();
                    if (n < 0 || n >= dsp) throw new Trap(E_STACK, "pick out of range");
                    push(ds[dsp - 1 - n]);
                    break;
                }
                case OP_2DUP: { int b = pop(), a = pop(); push(a); push(b); push(a); push(b); break; }
                case OP_2DROP: pop(); pop(); break;
                case OP_QDUP: { int a = top(); if (a != 0) push(a); break; }
                case OP_DEPTH: push(dsp); break;
                case OP_TOR: rpush(pop()); break;
                case OP_RFROM: {
                    if (rsp <= baseR) throw new Trap(E_RSTACK, "r> without >r");
                    push(rpop());
                    break;
                }
                case OP_RFETCH: {
                    if (rsp <= baseR) throw new Trap(E_RSTACK, "r@ without >r");
                    push(rs[rsp - 1]);
                    break;
                }

                case OP_ADD: { int b = pop(); setTop(top() + b); break; }
                case OP_SUB: { int b = pop(); setTop(top() - b); break; }
                case OP_MUL: { int b = pop(); setTop(top() * b); break; }
                case OP_DIV: {
                    int b = pop(), a = pop();
                    if (b == 0) throw new Trap(E_DIV0, "division by zero");
                    push((a == Integer.MIN_VALUE && b == -1) ? Integer.MIN_VALUE : a / b);
                    break;
                }
                case OP_MOD: {
                    int b = pop(), a = pop();
                    if (b == 0) throw new Trap(E_DIV0, "division by zero");
                    push((a == Integer.MIN_VALUE && b == -1) ? 0 : a % b);
                    break;
                }
                case OP_NEG: setTop(-top()); break;
                case OP_ABS: { int a = top(); setTop(a < 0 ? -a : a); break; }
                case OP_MIN: { int b = pop(); setTop(Math.min(top(), b)); break; }
                case OP_MAX: { int b = pop(); setTop(Math.max(top(), b)); break; }
                case OP_AND: { int b = pop(); setTop(top() & b); break; }
                case OP_OR: { int b = pop(); setTop(top() | b); break; }
                case OP_XOR: { int b = pop(); setTop(top() ^ b); break; }
                case OP_INVERT: setTop(~top()); break;
                case OP_LSHIFT: { int b = pop(); setTop((b & ~31) != 0 ? 0 : top() << b); break; }
                case OP_RSHIFT: { int b = pop(); setTop((b & ~31) != 0 ? 0 : top() >>> b); break; }
                case OP_EQ: { int b = pop(); setTop(flag(top() == b)); break; }
                case OP_NE: { int b = pop(); setTop(flag(top() != b)); break; }
                case OP_LT: { int b = pop(); setTop(flag(top() < b)); break; }
                case OP_GT: { int b = pop(); setTop(flag(top() > b)); break; }
                case OP_LE: { int b = pop(); setTop(flag(top() <= b)); break; }
                case OP_GE: { int b = pop(); setTop(flag(top() >= b)); break; }
                case OP_ZEQ: setTop(flag(top() == 0)); break;
                case OP_ZLT: setTop(flag(top() < 0)); break;
                case OP_ZGT: setTop(flag(top() > 0)); break;
                case OP_INC: setTop(top() + 1); break;
                case OP_DEC: setTop(top() - 1); break;

                case OP_FETCH: setTop(fetch(top())); break;
                case OP_STORE: { int a = pop(), v = pop(); store(a, v); break; }
                case OP_CFETCH: setTop(cfetch(top())); break;
                case OP_CSTORE: { int a = pop(), v = pop(); cstore(a, v); break; }
                case OP_PSTORE: { int a = pop(), v = pop(); store(a, fetch(a) + v); break; }
                case OP_FFETCH: fpush(ffetch(pop())); break;
                // fstore(pop(), fpop()): clang evaluates the arguments left to right.
                case OP_FSTORE: { int a = pop(); fstore(a, fpop()); break; }
                case OP_CELLS: setTop(top() * 4); break;
                case OP_HERE: push(here); break;

                case OP_DO: { int start = pop(), limit = pop(); rpush(limit); rpush(start); break; }
                case OP_LOOP: case OP_PLOOP: {
                    int target = u32(ip);
                    if (rsp - 2 < baseR) throw new Trap(E_RSTACK, "loop without do");
                    int step = op == OP_LOOP ? 1 : pop();
                    int limit = rs[rsp - 2], idx = rs[rsp - 1];
                    int next = idx + step;
                    // ANS: the loop ends when the index crosses the limit-1/limit boundary.
                    long before = (long) idx - limit, after = (long) next - limit;
                    boolean done = op == OP_LOOP ? next == limit
                                                 : (step >= 0 ? (before < 0 && after >= 0) : (before >= 0 && after < 0));
                    if (done) { rsp -= 2; ip += 4; }
                    else { rs[rsp - 1] = next; ip = target & 0xFFFFFFFFL; }
                    break;
                }
                case OP_I: if (rsp - 2 < baseR) throw new Trap(E_RSTACK, "i outside a loop"); push(rs[rsp - 1]); break;
                case OP_J: if (rsp - 4 < baseR) throw new Trap(E_RSTACK, "j outside a nested loop"); push(rs[rsp - 3]); break;
                case OP_UNLOOP: if (rsp - 2 < baseR) throw new Trap(E_RSTACK, "unloop outside a loop"); rsp -= 2; break;

                case OP_FDUP: { float a = fpop(); fpush(a); fpush(a); break; }
                case OP_FDROP: fpop(); break;
                case OP_FSWAP: { float b = fpop(), a = fpop(); fpush(b); fpush(a); break; }
                case OP_FOVER: { float b = fpop(), a = fpop(); fpush(a); fpush(b); fpush(a); break; }
                case OP_FROT: { float c = fpop(), b = fpop(), a = fpop(); fpush(b); fpush(c); fpush(a); break; }
                case OP_FNIP: { float b = fpop(); fpop(); fpush(b); break; }
                case OP_FDEPTH: push(fsp); break;
                case OP_FADD: { float b = fpop(), a = fpop(); fpush(a + b); break; }
                case OP_FSUB: { float b = fpop(), a = fpop(); fpush(a - b); break; }
                case OP_FMUL: { float b = fpop(), a = fpop(); fpush(a * b); break; }
                case OP_FDIV: { float b = fpop(), a = fpop(); fpush(a / b); break; }
                case OP_FNEG: fpush(-fpop()); break;
                case OP_FABS: fpush(Math.abs(fpop())); break;
                case OP_FMIN: { float b = fpop(), a = fpop(); fpush(fmin(a, b)); break; }
                case OP_FMAX: { float b = fpop(), a = fpop(); fpush(fmax(a, b)); break; }
                case OP_FSQRT: fpush((float) StrictMath.sqrt((double) fpop())); break;
                case OP_FSIN: fpush((float) StrictMath.sin((double) fpop())); break;
                case OP_FCOS: fpush((float) StrictMath.cos((double) fpop())); break;
                case OP_FTAN: fpush((float) StrictMath.tan((double) fpop())); break;
                case OP_FATAN2: { float x = fpop(), y = fpop(); fpush((float) StrictMath.atan2((double) y, (double) x)); break; }
                case OP_FPOW: { float b = fpop(), a = fpop(); fpush((float) cpow((double) a, (double) b)); break; }
                case OP_FMOD: { float b = fpop(), a = fpop(); fpush((float) ((double) a % (double) b)); break; }
                case OP_FFLOOR: fpush((float) Math.floor(fpop())); break;
                case OP_FROUND: fpush(fround(fpop())); break;
                case OP_FCLAMP: { float hi = fpop(), lo = fpop(), x = fpop(); fpush(fmin(fmax(x, lo), hi)); break; }
                case OP_FIFELSE: { float b = fpop(), a = fpop(); fpush(pop() != 0 ? a : b); break; }
                case OP_FEQ: { float b = fpop(), a = fpop(); push(flag(a == b)); break; }
                case OP_FNE: { float b = fpop(), a = fpop(); push(flag(a != b)); break; }
                case OP_FLT: { float b = fpop(), a = fpop(); push(flag(a < b)); break; }
                case OP_FGT: { float b = fpop(), a = fpop(); push(flag(a > b)); break; }
                case OP_FLE: { float b = fpop(), a = fpop(); push(flag(a <= b)); break; }
                case OP_FGE: { float b = fpop(), a = fpop(); push(flag(a >= b)); break; }
                case OP_F0EQ: push(flag(fpop() == 0.0f)); break;
                case OP_S2F: fpush((float) pop()); break;
                case OP_F2S: push(f2s(fpop())); break;
                default: throw new Trap(E_BADOP, "bad opcode " + op);
            }
        }
    }
}
