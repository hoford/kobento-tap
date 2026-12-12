#include "tapforth.h"
#include "vm/fdlibm.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <unordered_set>

namespace tapforth {

const char* errName(int32_t c) {
    switch (c) {
        case OK: return "ok";
        case E_DENIED: return "denied";
        case E_NOMEM: return "nomem";
        case E_TIMEOUT: return "timeout";
        case E_NOTFOUND: return "notfound";
        case E_TYPE: return "type";
        case E_NET: return "net";
        case E_PARSE: return "parse";
        case E_BUSY: return "busy";
        case E_STALE: return "stale";
        case E_FUEL: return "fuel";
        case E_RANGE: return "range";
        case E_HTTP: return "http";
        case E_STACK: return "stack";
        case E_RSTACK: return "rstack";
        case E_FSTACK: return "fstack";
        case E_ADDR: return "addr";
        case E_DIV0: return "div0";
        case E_BADOP: return "badop";
        case E_XT: return "xt";
        default: return "throw";
    }
}

static const char* kOpNames[OP_COUNT] = {
    "nop", "lit", "flit", "slit", "call", "ret", "jmp", "jz", "sys", "execute",
    "catch", "throw",
    "dup", "drop", "swap", "over", "rot", "-rot", "nip", "tuck", "pick",
    "2dup", "2drop", "?dup", "depth",
    ">r", "r>", "r@",
    "+", "-", "*", "/", "mod", "negate", "abs", "min", "max",
    "and", "or", "xor", "invert", "lshift", "rshift",
    "=", "<>", "<", ">", "<=", ">=", "0=", "0<", "0>", "1+", "1-",
    "@", "!", "c@", "c!", "+!", "f@", "f!",
    "cells", "here",
    "(do)", "(loop)", "(+loop)", "i", "j", "unloop",
    "fdup", "fdrop", "fswap", "fover", "frot", "fnip", "fdepth",
    "f+", "f-", "f*", "f/", "fnegate", "fabs", "fmin", "fmax", "fsqrt",
    "fsin", "fcos", "ftan", "fatan2", "f**", "fmod", "ffloor", "fround",
    "fclamp", "fifelse",
    "f=", "f<>", "f<", "f>", "f<=", "f>=", "f0=",
    "s>f", "f>s",
};
const char* opName(uint8_t op) { return op < OP_COUNT ? kOpNames[op] : "?"; }

// Operand bytes after each opcode.
static int operandBytes(uint8_t op) {
    switch (op) {
        case OP_LIT: case OP_FLIT: case OP_CALL: case OP_JMP: case OP_JZ:
        case OP_LOOP: case OP_PLOOP: return 4;
        case OP_SLIT: case OP_SYS: return 2;
        default: return 0;
    }
}

// ── VM ──────────────────────────────────────────────────────────────────

Vm::Vm(const Limits& l) : lim(l), mem(l.dataBytes, 0), ds(l.dstack), rs(l.rstack), fs(l.fstack) {}

void Vm::overflow(int32_t code) const { throw Trap(code, std::string(errName(code)) + " overflow"); }
void Vm::underflow(int32_t code) const { throw Trap(code, std::string(errName(code)) + " underflow"); }

void Vm::checkAddr(Cell addr, int n) const {
    if (addr < 0 || (uint64_t) addr + (uint64_t) n > mem.size())
        throw Trap(E_ADDR, "address " + std::to_string(addr) + " outside the data arena");
}
Cell Vm::fetch(Cell a) const { checkAddr(a, 4); Cell v; std::memcpy(&v, &mem[a], 4); return v; }
void Vm::store(Cell a, Cell v) { checkAddr(a, 4); std::memcpy(&mem[a], &v, 4); }
float Vm::ffetch(Cell a) const { checkAddr(a, 4); float v; std::memcpy(&v, &mem[a], 4); return v; }
void Vm::fstore(Cell a, float v) { checkAddr(a, 4); std::memcpy(&mem[a], &v, 4); }
uint8_t Vm::cfetch(Cell a) const { checkAddr(a, 1); return mem[a]; }
void Vm::cstore(Cell a, uint8_t v) { checkAddr(a, 1); mem[a] = v; }

uint32_t Vm::u32(uint32_t at) const {
    if ((uint64_t) at + 4 > code.size()) throw Trap(E_BADOP, "operand past end of code");
    uint32_t v;
    std::memcpy(&v, &code[at], 4);
    return v;
}

void Vm::execute(uint32_t xt) {
    if (xt >= code.size() || !isEntry[xt]) throw Trap(E_XT, "bad execution token " + std::to_string(xt));
    run(xt);
}

void Vm::runPrimitive(uint8_t op) {
    // Interpret mode: lay [op RET] past the end of code, run it, take it back.
    size_t mark = code.size();
    code.push_back(op);
    code.push_back(OP_RET);
    isEntry.resize(code.size(), 0);
    try {
        run((uint32_t) mark);
    } catch (...) {
        code.resize(mark);
        isEntry.resize(mark);
        throw;
    }
    code.resize(mark);
    isEntry.resize(mark);
}

static inline Cell flag(bool b) { return b ? -1 : 0; }

// Transcendental words are computed in double and rounded once to binary32, here and in the
// Java port (java/.../Vm.java), so both give the same bits: a float libm (sinf) and Java's
// double Math would round differently. sin and cos are fdlibm's (vm/fdlibm.cpp), the same
// algorithm as Java's StrictMath, bit for bit; tan, atan2 and pow still use the platform libm.

static Cell f2s(float f) {
    if (std::isnan(f)) return 0;
    if (f >= 2147483647.0f) return INT32_MAX;
    if (f <= -2147483648.0f) return INT32_MIN;
    return (Cell) f;
}

void Vm::run(uint32_t ip) {
    constexpr uint32_t kSentinel = 0xFFFFFFFFu;
    rpush(kSentinel);
    const int baseR = rsp;
    for (;;) {
        if (fuel == 0) throw Trap(E_FUEL, "out of fuel");
        fuel--;
        executed++;
        if (ip >= code.size()) throw Trap(E_BADOP, "ip past end of code");
        uint8_t op = code[ip++];
        switch (op) {
            case OP_NOP: break;
            case OP_LIT: push((Cell) u32(ip)); ip += 4; break;
            case OP_FLIT: { uint32_t b = u32(ip); float f; std::memcpy(&f, &b, 4); fpush(f); ip += 4; break; }
            case OP_SLIT: {
                if (ip + 2 > code.size()) throw Trap(E_BADOP, "operand past end");
                uint16_t k = (uint16_t) (code[ip] | (code[ip + 1] << 8));
                ip += 2;
                push(stringLiteral ? stringLiteral(k) : 0);
                break;
            }
            case OP_CALL: { uint32_t t = u32(ip); rpush(ip + 4); ip = t; break; }
            case OP_RET: {
                if (rsp < baseR) throw Trap(E_RSTACK, "return stack unbalanced (>r without r>?)");
                ip = rpop();
                if (ip == kSentinel) return;
                break;
            }
            case OP_JMP: ip = u32(ip); break;
            case OP_JZ: { uint32_t t = u32(ip); ip = pop() == 0 ? t : ip + 4; break; }
            case OP_SYS: {
                if (ip + 2 > code.size()) throw Trap(E_BADOP, "operand past end");
                uint16_t k = (uint16_t) (code[ip] | (code[ip + 1] << 8));
                ip += 2;
                if (k >= slots.size() || !slots[k]) throw Trap(E_DENIED, "unlinked syscall slot");
                slots[k](*this);
                break;
            }
            case OP_EXEC: {
                uint32_t xt = (uint32_t) pop();
                if (xt >= code.size() || !isEntry[xt]) throw Trap(E_XT, "bad execution token");
                rpush(ip);
                ip = xt;
                break;
            }
            case OP_CATCH: {
                uint32_t xt = (uint32_t) pop();
                int d = dsp, r = rsp, f = fsp;
                try {
                    execute(xt);
                    push(0);
                } catch (Trap& t) {
                    if (t.code == E_FUEL) throw;   // fuel is not catchable: the host decides
                    dsp = d; rsp = r; fsp = f;
                    push(t.code);
                }
                break;
            }
            case OP_THROW: { Cell n = pop(); if (n) throw Trap(n, std::string("throw ") + errName(n)); break; }

            case OP_DUP: { Cell a = top(); push(a); break; }
            case OP_DROP: pop(); break;
            case OP_SWAP: { Cell b = pop(), a = pop(); push(b); push(a); break; }
            case OP_OVER: { Cell b = pop(), a = pop(); push(a); push(b); push(a); break; }
            case OP_ROT: { Cell c = pop(), b = pop(), a = pop(); push(b); push(c); push(a); break; }
            case OP_NROT: { Cell c = pop(), b = pop(), a = pop(); push(c); push(a); push(b); break; }
            case OP_NIP: { Cell b = pop(); pop(); push(b); break; }
            case OP_TUCK: { Cell b = pop(), a = pop(); push(b); push(a); push(b); break; }
            case OP_PICK: {
                Cell n = pop();
                if (n < 0 || n >= dsp) throw Trap(E_STACK, "pick out of range");
                push(ds[dsp - 1 - n]);
                break;
            }
            case OP_2DUP: { Cell b = pop(), a = pop(); push(a); push(b); push(a); push(b); break; }
            case OP_2DROP: pop(); pop(); break;
            case OP_QDUP: { Cell a = top(); if (a) push(a); break; }
            case OP_DEPTH: push(dsp); break;
            case OP_TOR: rpush((uint32_t) pop()); break;
            case OP_RFROM: {
                if (rsp <= baseR) throw Trap(E_RSTACK, "r> without >r");
                push((Cell) rpop());
                break;
            }
            case OP_RFETCH: {
                if (rsp <= baseR) throw Trap(E_RSTACK, "r@ without >r");
                push((Cell) rs[rsp - 1]);
                break;
            }

            case OP_ADD: { Cell b = pop(); top() = (Cell) ((uint32_t) top() + (uint32_t) b); break; }
            case OP_SUB: { Cell b = pop(); top() = (Cell) ((uint32_t) top() - (uint32_t) b); break; }
            case OP_MUL: { Cell b = pop(); top() = (Cell) ((uint32_t) top() * (uint32_t) b); break; }
            case OP_DIV: {
                Cell b = pop(), a = pop();
                if (b == 0) throw Trap(E_DIV0, "division by zero");
                push((a == INT32_MIN && b == -1) ? INT32_MIN : a / b);
                break;
            }
            case OP_MOD: {
                Cell b = pop(), a = pop();
                if (b == 0) throw Trap(E_DIV0, "division by zero");
                push((a == INT32_MIN && b == -1) ? 0 : a % b);
                break;
            }
            case OP_NEG: top() = (Cell) (0u - (uint32_t) top()); break;
            case OP_ABS: { Cell a = top(); top() = a < 0 ? (Cell) (0u - (uint32_t) a) : a; break; }
            case OP_MIN: { Cell b = pop(); top() = std::min(top(), b); break; }
            case OP_MAX: { Cell b = pop(); top() = std::max(top(), b); break; }
            case OP_AND: { Cell b = pop(); top() &= b; break; }
            case OP_OR: { Cell b = pop(); top() |= b; break; }
            case OP_XOR: { Cell b = pop(); top() ^= b; break; }
            case OP_INVERT: top() = ~top(); break;
            case OP_LSHIFT: { Cell b = pop(); top() = (b & ~31) ? 0 : (Cell) ((uint32_t) top() << b); break; }
            case OP_RSHIFT: { Cell b = pop(); top() = (b & ~31) ? 0 : (Cell) ((uint32_t) top() >> b); break; }
            case OP_EQ: { Cell b = pop(); top() = flag(top() == b); break; }
            case OP_NE: { Cell b = pop(); top() = flag(top() != b); break; }
            case OP_LT: { Cell b = pop(); top() = flag(top() < b); break; }
            case OP_GT: { Cell b = pop(); top() = flag(top() > b); break; }
            case OP_LE: { Cell b = pop(); top() = flag(top() <= b); break; }
            case OP_GE: { Cell b = pop(); top() = flag(top() >= b); break; }
            case OP_ZEQ: top() = flag(top() == 0); break;
            case OP_ZLT: top() = flag(top() < 0); break;
            case OP_ZGT: top() = flag(top() > 0); break;
            case OP_INC: top() = (Cell) ((uint32_t) top() + 1); break;
            case OP_DEC: top() = (Cell) ((uint32_t) top() - 1); break;

            case OP_FETCH: top() = fetch(top()); break;
            case OP_STORE: { Cell a = pop(), v = pop(); store(a, v); break; }
            case OP_CFETCH: top() = cfetch(top()); break;
            case OP_CSTORE: { Cell a = pop(), v = pop(); cstore(a, (uint8_t) v); break; }
            case OP_PSTORE: { Cell a = pop(), v = pop(); store(a, (Cell) ((uint32_t) fetch(a) + (uint32_t) v)); break; }
            case OP_FFETCH: fpush(ffetch(pop())); break;
            case OP_FSTORE: { Cell a = pop(); fstore(a, fpop()); break; }   // address first: a defined order
            case OP_CELLS: top() = (Cell) ((uint32_t) top() * 4); break;
            case OP_HERE: push((Cell) here); break;

            case OP_DO: { Cell start = pop(), limit = pop(); rpush((uint32_t) limit); rpush((uint32_t) start); break; }
            case OP_LOOP: case OP_PLOOP: {
                uint32_t target = u32(ip);
                if (rsp - 2 < baseR) throw Trap(E_RSTACK, "loop without do");
                Cell step = op == OP_LOOP ? 1 : pop();
                Cell limit = (Cell) rs[rsp - 2], idx = (Cell) rs[rsp - 1];
                Cell next = (Cell) ((uint32_t) idx + (uint32_t) step);
                // ANS: the loop ends when the index crosses the limit-1/limit boundary.
                int64_t before = (int64_t) idx - limit, after = (int64_t) next - limit;
                bool done = op == OP_LOOP ? next == limit
                                          : (step >= 0 ? (before < 0 && after >= 0) : (before >= 0 && after < 0));
                if (done) { rsp -= 2; ip += 4; }
                else { rs[rsp - 1] = (uint32_t) next; ip = target; }
                break;
            }
            case OP_I: if (rsp - 2 < baseR) throw Trap(E_RSTACK, "i outside a loop"); push((Cell) rs[rsp - 1]); break;
            case OP_J: if (rsp - 4 < baseR) throw Trap(E_RSTACK, "j outside a nested loop"); push((Cell) rs[rsp - 3]); break;
            case OP_UNLOOP: if (rsp - 2 < baseR) throw Trap(E_RSTACK, "unloop outside a loop"); rsp -= 2; break;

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
            case OP_FABS: fpush(std::fabs(fpop())); break;
            case OP_FMIN: { float b = fpop(), a = fpop(); fpush(std::fmin(a, b)); break; }
            case OP_FMAX: { float b = fpop(), a = fpop(); fpush(std::fmax(a, b)); break; }
            case OP_FSQRT: fpush((float) std::sqrt((double) fpop())); break;
            case OP_FSIN: fpush((float) fdlibm::sin((double) fpop())); break;
            case OP_FCOS: fpush((float) fdlibm::cos((double) fpop())); break;
            case OP_FTAN: fpush((float) std::tan((double) fpop())); break;
            case OP_FATAN2: { float x = fpop(), y = fpop(); fpush((float) std::atan2((double) y, (double) x)); break; }
            case OP_FPOW: { float b = fpop(), a = fpop(); fpush((float) std::pow((double) a, (double) b)); break; }
            case OP_FMOD: { float b = fpop(), a = fpop(); fpush((float) std::fmod((double) a, (double) b)); break; }
            case OP_FFLOOR: fpush(std::floor(fpop())); break;
            case OP_FROUND: fpush(std::round(fpop())); break;
            case OP_FCLAMP: { float hi = fpop(), lo = fpop(), x = fpop(); fpush(std::fmin(std::fmax(x, lo), hi)); break; }
            case OP_FIFELSE: { float b = fpop(), a = fpop(); fpush(pop() ? a : b); break; }
            case OP_FEQ: { float b = fpop(), a = fpop(); push(flag(a == b)); break; }
            case OP_FNE: { float b = fpop(), a = fpop(); push(flag(a != b)); break; }
            case OP_FLT: { float b = fpop(), a = fpop(); push(flag(a < b)); break; }
            case OP_FGT: { float b = fpop(), a = fpop(); push(flag(a > b)); break; }
            case OP_FLE: { float b = fpop(), a = fpop(); push(flag(a <= b)); break; }
            case OP_FGE: { float b = fpop(), a = fpop(); push(flag(a >= b)); break; }
            case OP_F0EQ: push(flag(fpop() == 0.0f)); break;
            case OP_S2F: fpush((float) pop()); break;
            case OP_F2S: push(f2s(fpop())); break;
            default: throw Trap(E_BADOP, "bad opcode " + std::to_string(op));
        }
    }
}

// ── Compiler ────────────────────────────────────────────────────────────

namespace {
struct PrimDef { const char* name; uint8_t op; bool pure; };
// `pure` marks the float words an rc: word may use: each maps onto an RC expression op.
const PrimDef kPrims[] = {
    {"dup", OP_DUP, false}, {"drop", OP_DROP, false}, {"swap", OP_SWAP, false},
    {"over", OP_OVER, false}, {"rot", OP_ROT, false}, {"-rot", OP_NROT, false},
    {"nip", OP_NIP, false}, {"tuck", OP_TUCK, false}, {"pick", OP_PICK, false},
    {"2dup", OP_2DUP, false}, {"2drop", OP_2DROP, false}, {"?dup", OP_QDUP, false},
    {"depth", OP_DEPTH, false}, {">r", OP_TOR, false}, {"r>", OP_RFROM, false}, {"r@", OP_RFETCH, false},
    {"+", OP_ADD, false}, {"-", OP_SUB, false}, {"*", OP_MUL, false}, {"/", OP_DIV, false},
    {"mod", OP_MOD, false}, {"negate", OP_NEG, false}, {"abs", OP_ABS, false},
    {"min", OP_MIN, false}, {"max", OP_MAX, false}, {"and", OP_AND, false}, {"or", OP_OR, false},
    {"xor", OP_XOR, false}, {"invert", OP_INVERT, false}, {"lshift", OP_LSHIFT, false},
    {"rshift", OP_RSHIFT, false}, {"=", OP_EQ, false}, {"<>", OP_NE, false}, {"<", OP_LT, false},
    {">", OP_GT, false}, {"<=", OP_LE, false}, {">=", OP_GE, false}, {"0=", OP_ZEQ, false},
    {"0<", OP_ZLT, false}, {"0>", OP_ZGT, false}, {"1+", OP_INC, false}, {"1-", OP_DEC, false},
    {"@", OP_FETCH, false}, {"!", OP_STORE, false}, {"c@", OP_CFETCH, false}, {"c!", OP_CSTORE, false},
    {"+!", OP_PSTORE, false}, {"f@", OP_FFETCH, false}, {"f!", OP_FSTORE, false},
    {"cells", OP_CELLS, false}, {"floats", OP_CELLS, false}, {"here", OP_HERE, false},
    {"i", OP_I, false}, {"j", OP_J, false}, {"unloop", OP_UNLOOP, false},
    {"execute", OP_EXEC, false}, {"catch", OP_CATCH, false}, {"throw", OP_THROW, false},
    {"fdup", OP_FDUP, true}, {"fdrop", OP_FDROP, true}, {"fswap", OP_FSWAP, true},
    {"fover", OP_FOVER, true}, {"frot", OP_FROT, true}, {"fnip", OP_FNIP, true},
    {"fdepth", OP_FDEPTH, false},
    {"f+", OP_FADD, true}, {"f-", OP_FSUB, true}, {"f*", OP_FMUL, true}, {"f/", OP_FDIV, true},
    {"fnegate", OP_FNEG, true}, {"fabs", OP_FABS, true}, {"fmin", OP_FMIN, true},
    {"fmax", OP_FMAX, true}, {"fsqrt", OP_FSQRT, true}, {"fsin", OP_FSIN, true},
    {"fcos", OP_FCOS, true}, {"ftan", OP_FTAN, true}, {"fatan2", OP_FATAN2, true},
    {"f**", OP_FPOW, true}, {"fmod", OP_FMOD, false}, {"ffloor", OP_FFLOOR, true},
    {"fround", OP_FROUND, true}, {"fclamp", OP_FCLAMP, true}, {"fifelse", OP_FIFELSE, false},
    {"f=", OP_FEQ, false}, {"f<>", OP_FNE, false}, {"f<", OP_FLT, false}, {"f>", OP_FGT, false},
    {"f<=", OP_FLE, false}, {"f>=", OP_FGE, false}, {"f0=", OP_F0EQ, false},
    {"s>f", OP_S2F, false}, {"f>s", OP_F2S, false},
};
}  // namespace

Compiler::Compiler(Vm& v, Image& i, CompileHost& h) : vm(v), img(i), host(h) {
    for (auto& p : kPrims) dict[p.name] = Word{Word::Prim, p.op, 0, p.pure};
    defineHostConstants();
}

void Compiler::defineHostConstants() {
    // In name order: a string constant takes the next string index, so the order is part of
    // the bytecode (and must match the Java port).
    std::map<std::string, CompileHost::Const> sorted(host.constants.begin(), host.constants.end());
    for (auto& [name, c] : sorted) {
        switch (c.kind) {
            case CompileHost::Const::Int: dict[name] = Word{Word::Const, (uint32_t) c.i, 0, false}; break;
            case CompileHost::Const::Float: dict[name] = Word{Word::FConst, 0, c.f, true}; break;
            case CompileHost::Const::Str: dict[name] = Word{Word::SConst, stringIndex(c.s), 0, false}; break;
        }
    }
}

void Compiler::fail(const std::string& msg) const { throw CompileError(msg, line); }

std::string Compiler::token() {
    for (;;) {
        while (pos < src.size() && std::isspace((unsigned char) src[pos])) {
            if (src[pos] == '\n') line++;
            pos++;
        }
        if (pos >= src.size()) return {};
        size_t start = pos;
        while (pos < src.size() && !std::isspace((unsigned char) src[pos])) pos++;
        std::string t = src.substr(start, pos - start);
        if (t == "\\") {   // comment to end of line
            while (pos < src.size() && src[pos] != '\n') pos++;
            continue;
        }
        if (t == "(") {    // comment to ')' — kept for rc: stack comments
            std::string c = untilChar(')');
            if (compiling && currentPure && currentRc.body.empty() && currentRc.inputs.empty() &&
                currentRc.outputs.empty()) {
                // ( F: a b -- r )
                size_t fpos = c.find("F:");
                std::string s = fpos == std::string::npos ? c : c.substr(fpos + 2);
                size_t dash = s.find("--");
                auto words = [](const std::string& x) {
                    std::vector<std::string> out;
                    size_t p = 0;
                    while (p < x.size()) {
                        while (p < x.size() && std::isspace((unsigned char) x[p])) p++;
                        size_t b = p;
                        while (p < x.size() && !std::isspace((unsigned char) x[p])) p++;
                        if (p > b) out.push_back(x.substr(b, p - b));
                    }
                    return out;
                };
                if (dash != std::string::npos) {
                    currentRc.inputs = words(s.substr(0, dash));
                    currentRc.outputs = words(s.substr(dash + 2));
                }
            }
            continue;
        }
        return t;
    }
}

std::string Compiler::untilChar(char c) {
    if (pos < src.size()) pos++;   // the single space after the opening word
    size_t start = pos;
    while (pos < src.size() && src[pos] != c) {
        if (src[pos] == '\n') line++;
        pos++;
    }
    if (pos >= src.size()) fail(std::string("missing '") + c + "'");
    std::string s = src.substr(start, pos - start);
    pos++;
    return s;
}

void Compiler::emit8(uint8_t b) {
    if (vm.code.size() >= vm.lim.codeBytes) fail("code space full");
    vm.code.push_back(b);
    vm.isEntry.push_back(0);
}
void Compiler::emit16(uint16_t v) { emit8(v & 0xFF); emit8(v >> 8); }
void Compiler::emit32(uint32_t v) { for (int k = 0; k < 4; k++) emit8((v >> (8 * k)) & 0xFF); }
void Compiler::patch32(uint32_t at, uint32_t v) { std::memcpy(&vm.code[at], &v, 4); }

uint16_t Compiler::stringIndex(const std::string& s) {
    for (size_t k = 0; k < img.strings.size(); k++)
        if (img.strings[k] == s) return (uint16_t) k;
    if (img.strings.size() >= 65535) fail("too many strings");
    img.strings.push_back(s);
    return (uint16_t) (img.strings.size() - 1);
}

uint16_t Compiler::importSlot(const std::string& name) {
    auto it = importSlots.find(name);
    if (it != importSlots.end()) return it->second;
    std::function<void(Vm&)> fn;
    std::string err;
    if (!host.link || !host.link(name, fn, err)) fail(err.empty() ? "cannot link " + name : err);
    uint16_t k = (uint16_t) img.imports.size();
    img.imports.push_back(name);
    vm.slots.push_back(fn);
    vm.slotNames.push_back(name);
    importSlots[name] = k;
    return k;
}

// Numbers, specified exactly (the Java port follows this, not a C library):
//   decimal  [+|-]digit+            the value modulo 2^32 (so 4294967295 is -1)
//   hex      0x<hex>+ or $<hex>+    likewise
//   float    [+|-](digit+[.digit*] | .digit+)[(e|E)[+|-]digit*]   "1e", "2.5e-3", "100e",
//            "1.5": correctly rounded to double, then to binary32.
bool Compiler::number(const std::string& t, bool& isFloat, Cell& i, float& f) const {
    auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    auto hexVal = [](char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    if (t.empty()) return false;
    size_t h = t[0] == '$' ? 1 : (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) ? 2 : 0;
    if (h && t.size() > h) {
        uint32_t v = 0;
        for (size_t k = h; k < t.size(); k++) {
            int d = hexVal(t[k]);
            if (d < 0) return false;
            v = (v << 4) | (uint32_t) d;
        }
        isFloat = false;
        i = (Cell) v;
        return true;
    }
    size_t p = 0;
    bool neg = false;
    if (t[p] == '+' || t[p] == '-') neg = t[p++] == '-';
    size_t intStart = p;
    while (p < t.size() && isDigit(t[p])) p++;
    if (p == t.size() && p > intStart) {
        uint32_t v = 0;
        for (size_t k = intStart; k < t.size(); k++) v = v * 10u + (uint32_t) (t[k] - '0');
        isFloat = false;
        i = (Cell) (neg ? 0u - v : v);
        return true;
    }
    size_t digits = p - intStart;
    bool dotOrE = false;
    if (p < t.size() && t[p] == '.') {
        dotOrE = true;
        p++;
        while (p < t.size() && isDigit(t[p])) { p++; digits++; }
    }
    if (digits == 0) return false;
    size_t mantEnd = p;
    if (p < t.size() && (t[p] == 'e' || t[p] == 'E')) {
        dotOrE = true;
        p++;
        if (p < t.size() && (t[p] == '+' || t[p] == '-')) p++;
        while (p < t.size() && isDigit(t[p])) p++;
    }
    if (p != t.size() || !dotOrE) return false;
    std::string x = t;
    // "1e" and "1e+" have no exponent digits: the mantissa alone.
    bool expDigits = mantEnd < t.size() && isDigit(t.back());
    if (!expDigits) x = t.substr(0, mantEnd);
    isFloat = true;
    f = (float) std::strtod(x.c_str(), nullptr);
    return true;
}

bool Compiler::find(const std::string& name, uint32_t& xt) const {
    auto it = dict.find(name);
    if (it == dict.end() || it->second.kind != Word::Colon) return false;
    xt = it->second.v;
    return true;
}

static const std::unordered_set<std::string> kCompileOnly = {
    "if", "else", "then", "begin", "until", "again", "while", "repeat", "do", "loop", "+loop",
    "exit", "recurse", "[']", ";",
};

void Compiler::compile(const std::string& source) {
    src = source;
    pos = 0;
    line = 1;
    for (;;) {
        std::string t = token();
        if (t.empty()) break;
        if (compiling) compileWord(t);
        else interpretWord(t);
    }
    if (compiling) fail("unterminated definition '" + current + "'");
    img.code = vm.code;
    img.isEntry = vm.isEntry;
    img.data.assign(vm.mem.begin(), vm.mem.begin() + vm.here);
}

void Compiler::interpretWord(const std::string& t) {
    lastWasLit = false;
    if (t == ":" || t == "rc:") {
        current = token();
        if (current.empty()) fail("name expected after " + t);
        compiling = true;
        currentPure = t == "rc:";
        currentRc = RcWord{current, {}, {}, {}};
        currentXt = codeHere();
        if (vm.code.size() >= vm.lim.codeBytes) fail("code space full");
        ctl.clear();
        // Visible while compiling so the word can be referenced as data (and by recurse).
        return;
    }
    if (t == "variable" || t == "fvariable") {
        std::string n = token();
        if (vm.here + 4 > vm.mem.size()) fail("data space full");
        dict[n] = Word{Word::Var, vm.here, 0, false};
        vm.here += 4;
        return;
    }
    if (t == "create") {
        std::string n = token();
        dict[n] = Word{Word::Var, vm.here, 0, false};
        return;
    }
    if (t == "allot") {
        Cell n = vm.pop();
        if (n < 0 || vm.here + (uint32_t) n > vm.mem.size()) fail("data space full");
        vm.here += (uint32_t) n;
        return;
    }
    if (t == ",") {
        if (vm.here + 4 > vm.mem.size()) fail("data space full");
        vm.store((Cell) vm.here, vm.pop());
        vm.here += 4;
        return;
    }
    if (t == "f,") {
        if (vm.here + 4 > vm.mem.size()) fail("data space full");
        vm.fstore((Cell) vm.here, vm.fpop());
        vm.here += 4;
        return;
    }
    if (t == "constant") { std::string n = token(); dict[n] = Word{Word::Const, (uint32_t) vm.pop(), 0, false}; return; }
    if (t == "fconstant") { std::string n = token(); dict[n] = Word{Word::FConst, 0, vm.fpop(), true}; return; }
    if (t == "'") {
        std::string n = token();
        uint32_t xt;
        if (!find(n, xt)) fail("' needs a colon word: " + n);
        vm.push((Cell) xt);
        return;
    }
    if (t == "s\"" || t == "jp\"") {
        uint16_t k = stringIndex(untilChar('"'));
        vm.push(vm.stringLiteral ? vm.stringLiteral(k) : 0);
        return;
    }
    if (kCompileOnly.count(t)) fail("'" + t + "' is compile-only");

    bool isF;
    Cell i;
    float f;
    auto it = dict.find(t);
    if (it == dict.end()) {
        if (number(t, isF, i, f)) { if (isF) vm.fpush(f); else vm.push(i); return; }
        if (host.isSyscall && host.isSyscall(t)) {
            uint16_t k = importSlot(t);   // fails here if not granted
            vm.fuel = vm.lim.fuel;
            vm.slots[k](vm);
            return;
        }
        fail("unknown word '" + t + "'");
    }
    const Word& w = it->second;
    vm.fuel = vm.lim.fuel;
    switch (w.kind) {
        case Word::Prim: vm.runPrimitive((uint8_t) w.v); break;
        case Word::Colon: vm.execute(w.v); break;
        case Word::Const: vm.push((Cell) w.v); break;
        case Word::FConst: vm.fpush(w.f); break;
        case Word::Var: vm.push((Cell) w.v); break;
        case Word::SConst: vm.push(vm.stringLiteral ? vm.stringLiteral((uint16_t) w.v) : 0); break;
        case Word::Sys: vm.slots[w.v](vm); break;
    }
}

void Compiler::compileWord(const std::string& t) {
    if (currentPure && t != ";") {
        // A float constant goes into the lowerable body as its value ("%.9g"), so lowering
        // needs no dictionary.
        auto c = dict.find(t);
        if (c != dict.end() && c->second.kind == Word::FConst) {
            char b[32];
            snprintf(b, sizeof b, "%.9g", (double) c->second.f);
            currentRc.body.push_back(std::string(b) + "e");
        } else {
            currentRc.body.push_back(t);
        }
    }
    bool wasLit = lastWasLit;
    Cell lit = lastLit;
    lastWasLit = false;

    auto needPure = [&](bool ok, const std::string& why) {
        if (currentPure && !ok) fail("rc: word '" + current + "' uses '" + t + "' (" + why + ")");
    };

    if (t == ";") {
        if (!ctl.empty()) fail("unbalanced control flow in '" + current + "'");
        emit8(OP_RET);
        vm.isEntry[currentXt] = 1;
        dict[current] = Word{Word::Colon, currentXt, 0, currentPure};
        img.words.emplace_back(current, currentXt);
        if (currentPure) {
            if (currentRc.inputs.empty() && currentRc.outputs.empty())
                fail("rc: word '" + current + "' needs a stack comment ( F: in... -- out )");
            img.rcWords.push_back(currentRc);
        }
        compiling = false;
        return;
    }
    if (t == "if") { needPure(false, "branches are not lowerable yet"); emit8(OP_JZ); ctl.push_back({'i', codeHere()}); emit32(0); return; }
    if (t == "else") {
        if (ctl.empty() || ctl.back().kind != 'i') fail("else without if");
        emit8(OP_JMP);
        uint32_t at = codeHere();
        emit32(0);
        patch32(ctl.back().at, codeHere());
        ctl.back() = {'e', at};
        return;
    }
    if (t == "then") {
        if (ctl.empty() || (ctl.back().kind != 'i' && ctl.back().kind != 'e')) fail("then without if");
        patch32(ctl.back().at, codeHere());
        ctl.pop_back();
        return;
    }
    if (t == "begin") { needPure(false, "loops are not lowerable"); ctl.push_back({'b', codeHere()}); return; }
    if (t == "until" || t == "again") {
        if (ctl.empty() || ctl.back().kind != 'b') fail(t + " without begin");
        emit8(t == "until" ? OP_JZ : OP_JMP);
        emit32(ctl.back().at);
        ctl.pop_back();
        return;
    }
    if (t == "while") {
        if (ctl.empty() || ctl.back().kind != 'b') fail("while without begin");
        emit8(OP_JZ);
        ctl.push_back({'w', codeHere()});
        emit32(0);
        return;
    }
    if (t == "repeat") {
        if (ctl.size() < 2 || ctl.back().kind != 'w') fail("repeat without while");
        Ctl w = ctl.back(); ctl.pop_back();
        Ctl b = ctl.back(); ctl.pop_back();
        if (b.kind != 'b') fail("repeat without begin");
        emit8(OP_JMP);
        emit32(b.at);
        patch32(w.at, codeHere());
        return;
    }
    if (t == "do") { needPure(false, "loops are not lowerable"); emit8(OP_DO); ctl.push_back({'d', codeHere()}); return; }
    if (t == "loop" || t == "+loop") {
        if (ctl.empty() || ctl.back().kind != 'd') fail(t + " without do");
        emit8(t == "loop" ? OP_LOOP : OP_PLOOP);
        emit32(ctl.back().at);
        ctl.pop_back();
        return;
    }
    if (t == "exit") { needPure(false, "early exit"); emit8(OP_RET); return; }
    if (t == "recurse") { needPure(false, "recursion"); emit8(OP_CALL); emit32(currentXt); return; }
    if (t == "[']") {
        needPure(false, "execution tokens");
        std::string n = token();
        uint32_t xt;
        if (!find(n, xt)) fail("['] needs a colon word: " + n);
        emit8(OP_LIT); emit32(xt);
        return;
    }
    if (t == "s\"" || t == "jp\"") {
        needPure(false, "strings");
        uint16_t k = stringIndex(untilChar('"'));
        emit8(OP_SLIT); emit16(k);
        return;
    }

    auto it = dict.find(t);
    if (it == dict.end()) {
        bool isF;
        Cell i;
        float f;
        if (number(t, isF, i, f)) {
            if (isF) {
                uint32_t b;
                std::memcpy(&b, &f, 4);
                emit8(OP_FLIT); emit32(b);
            } else {
                needPure(false, "integer literal; use 2e for a float");
                emit8(OP_LIT); emit32((uint32_t) i);
                lastWasLit = true;
                lastLit = i;
            }
            return;
        }
        if (host.isSyscall && host.isSyscall(t)) {
            needPure(false, "syscalls are effects");
            if (wasLit && host.checkLiteralArg) {
                std::string err;
                if (!host.checkLiteralArg(t, lit, err)) fail(err);
            }
            uint16_t k = importSlot(t);
            emit8(OP_SYS); emit16(k);
            return;
        }
        if (t == current) fail("'" + current + "' is not defined yet: use recurse");
        fail("unknown word '" + t + "'");
    }
    const Word& w = it->second;
    switch (w.kind) {
        case Word::Prim: needPure(w.pure, "not an RC expression op"); emit8((uint8_t) w.v); break;
        case Word::Colon: needPure(w.pure, "not an rc: word"); emit8(OP_CALL); emit32(w.v); break;
        case Word::Const:
            needPure(false, "integer constant");
            emit8(OP_LIT); emit32(w.v);
            lastWasLit = true;
            lastLit = (Cell) w.v;
            break;
        case Word::FConst: { uint32_t b; std::memcpy(&b, &w.f, 4); emit8(OP_FLIT); emit32(b); break; }
        case Word::Var: needPure(false, "variables"); emit8(OP_LIT); emit32(w.v); break;
        case Word::SConst: needPure(false, "strings"); emit8(OP_SLIT); emit16((uint16_t) w.v); break;
        case Word::Sys: needPure(false, "syscalls"); emit8(OP_SYS); emit16((uint16_t) w.v); break;
    }
}

// ── Lowering rc: words to RC expressions ────────────────────────────────

std::string Compiler::lower(const Image& img, const std::string& word,
                            const std::unordered_map<std::string, std::string>& bindings) {
    const RcWord* w = nullptr;
    for (auto& r : img.rcWords)
        if (r.name == word) w = &r;
    if (!w) throw CompileError("no rc: word '" + word + "'", 0);

    std::vector<std::string> st;
    for (auto& in : w->inputs) {
        auto b = bindings.find(in);
        st.push_back(b != bindings.end() ? b->second : "@" + in);
    }
    auto pop = [&]() {
        if (st.empty()) throw CompileError("float stack underflow lowering '" + word + "'", 0);
        std::string s = st.back();
        st.pop_back();
        return s;
    };
    std::function<void(const RcWord&, int)> run = [&](const RcWord& rw, int depth) {
        if (depth > 16) throw CompileError("rc: words nest too deep", 0);
        for (auto& t : rw.body) {
            auto bin = [&](const char* op) { std::string b = pop(), a = pop(); st.push_back("(" + a + " " + op + " " + b + ")"); };
            auto fn1 = [&](const char* f) { std::string a = pop(); st.push_back(std::string(f) + "(" + a + ")"); };
            auto fn2 = [&](const char* f) { std::string b = pop(), a = pop(); st.push_back(std::string(f) + "(" + a + ", " + b + ")"); };
            if (t == "f+") bin("+");
            else if (t == "f-") bin("-");
            else if (t == "f*") bin("*");
            else if (t == "f/") bin("/");
            else if (t == "fnegate") { std::string a = pop(); st.push_back("(0 - " + a + ")"); }
            else if (t == "fabs") fn1("abs");
            else if (t == "fsqrt") fn1("sqrt");
            else if (t == "fsin") fn1("sin");
            else if (t == "fcos") fn1("cos");
            else if (t == "ftan") fn1("tan");
            else if (t == "ffloor") fn1("floor");
            else if (t == "fround") fn1("round");
            else if (t == "fmin") fn2("min");
            else if (t == "fmax") fn2("max");
            else if (t == "f**") fn2("pow");
            else if (t == "fatan2") fn2("atan2");
            else if (t == "fclamp") {
                std::string hi = pop(), lo = pop(), x = pop();
                st.push_back("min(max(" + x + ", " + lo + "), " + hi + ")");
            }
            else if (t == "fdup") { std::string a = pop(); st.push_back(a); st.push_back(a); }
            else if (t == "fdrop") pop();
            else if (t == "fswap") { std::string b = pop(), a = pop(); st.push_back(b); st.push_back(a); }
            else if (t == "fover") { std::string b = pop(), a = pop(); st.push_back(a); st.push_back(b); st.push_back(a); }
            else if (t == "frot") { std::string c = pop(), b = pop(), a = pop(); st.push_back(b); st.push_back(c); st.push_back(a); }
            else if (t == "fnip") { std::string b = pop(); pop(); st.push_back(b); }
            else {
                const RcWord* inner = nullptr;
                for (auto& r : img.rcWords)
                    if (r.name == t) inner = &r;
                if (inner) { run(*inner, depth + 1); continue; }
                // A float literal ("100e", "0.5"); constants are inlined as their value text.
                std::string x = t;
                if (!x.empty() && (x.back() == 'e' || x.back() == 'E')) x.pop_back();
                char* end = nullptr;
                double d = std::strtod(x.c_str(), &end);
                if (x.empty() || *end) throw CompileError("cannot lower '" + t + "' in '" + word + "'", 0);
                char buf[32];
                snprintf(buf, sizeof buf, "%.9g", d);
                std::string s = buf;
                st.push_back(s.find_first_of(".e") == std::string::npos ? s + ".0" : s);
            }
        }
    };
    run(*w, 0);
    if (st.size() != 1) throw CompileError("rc: word '" + word + "' must leave exactly one float", 0);
    return st[0];
}

// ── Image files (.tapf) ─────────────────────────────────────────────────
//
// magic "TAPF", u16 abi major, u16 abi minor, then tagged sections: u32 tag, u32 length,
// bytes. Strings are u32 length + UTF-8. A signature section is reserved ("SIG ") and not
// written by this proof of concept.

namespace {
constexpr uint16_t kAbiMajor = 0, kAbiMinor = 1;
struct Out {
    std::string b;
    void u16(uint16_t v) { b.append((const char*) &v, 2); }
    void u32(uint32_t v) { b.append((const char*) &v, 4); }
    void str(const std::string& s) { u32((uint32_t) s.size()); b += s; }
    void bytes(const std::vector<uint8_t>& v) { u32((uint32_t) v.size()); b.append((const char*) v.data(), v.size()); }
};
struct In {
    const std::string& b;
    size_t p = 0;
    bool ok = true;
    explicit In(const std::string& s) : b(s) {}
    uint32_t u32() { if (p + 4 > b.size()) { ok = false; return 0; } uint32_t v; std::memcpy(&v, &b[p], 4); p += 4; return v; }
    uint16_t u16() { if (p + 2 > b.size()) { ok = false; return 0; } uint16_t v; std::memcpy(&v, &b[p], 2); p += 2; return v; }
    std::string str() { uint32_t n = u32(); if (!ok || p + n > b.size()) { ok = false; return {}; } std::string s = b.substr(p, n); p += n; return s; }
    std::vector<uint8_t> bytes() { std::string s = str(); return std::vector<uint8_t>(s.begin(), s.end()); }
};
uint32_t tag(const char* t) { uint32_t v; std::memcpy(&v, t, 4); return v; }
}  // namespace

bool Image::save(const std::string& path, std::string* err) const {
    Out o;
    o.b = "TAPF";
    o.u16(kAbiMajor);
    o.u16(kAbiMinor);
    auto section = [&](const char* t, const Out& body) { o.u32(tag(t)); o.str(body.b); };
    { Out s; s.bytes(code); s.bytes(isEntry); section("CODE", s); }
    { Out s; s.bytes(data); section("DATA", s); }
    { Out s; s.u32((uint32_t) strings.size()); for (auto& x : strings) s.str(x); section("STRS", s); }
    { Out s; s.u32((uint32_t) imports.size()); for (auto& x : imports) s.str(x); section("IMPT", s); }
    { Out s; s.u32((uint32_t) words.size()); for (auto& [n, xt] : words) { s.str(n); s.u32(xt); } section("WRDS", s); }
    {
        Out s;
        s.u32((uint32_t) rcWords.size());
        for (auto& r : rcWords) {
            s.str(r.name);
            s.u32((uint32_t) r.inputs.size()); for (auto& x : r.inputs) s.str(x);
            s.u32((uint32_t) r.outputs.size()); for (auto& x : r.outputs) s.str(x);
            s.u32((uint32_t) r.body.size()); for (auto& x : r.body) s.str(x);
        }
        section("EXPT", s);
    }
    std::ofstream f(path, std::ios::binary);
    if (!f) { if (err) *err = "cannot write " + path; return false; }
    f.write(o.b.data(), (std::streamsize) o.b.size());
    return true;
}

bool Image::load(const std::string& path, std::string* err) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { if (err) *err = "cannot open " + path; return false; }
    std::string b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (b.size() < 8 || b.compare(0, 4, "TAPF") != 0) { if (err) *err = "not a TapForth image"; return false; }
    In in(b);
    in.p = 4;
    uint16_t major = in.u16(), minor = in.u16();
    if (major != kAbiMajor || minor > kAbiMinor) { if (err) *err = "unsupported ABI version"; return false; }
    *this = Image();
    while (in.ok && in.p < b.size()) {
        uint32_t t = in.u32();
        std::string body = in.str();
        In s(body);
        if (t == tag("CODE")) { code = s.bytes(); isEntry = s.bytes(); }
        else if (t == tag("DATA")) data = s.bytes();
        else if (t == tag("STRS")) { uint32_t n = s.u32(); for (uint32_t k = 0; k < n && s.ok; k++) strings.push_back(s.str()); }
        else if (t == tag("IMPT")) { uint32_t n = s.u32(); for (uint32_t k = 0; k < n && s.ok; k++) imports.push_back(s.str()); }
        else if (t == tag("WRDS")) {
            uint32_t n = s.u32();
            for (uint32_t k = 0; k < n && s.ok; k++) { std::string nm = s.str(); words.emplace_back(nm, s.u32()); }
        } else if (t == tag("EXPT")) {
            uint32_t n = s.u32();
            for (uint32_t k = 0; k < n && s.ok; k++) {
                RcWord r;
                r.name = s.str();
                uint32_t c = s.u32(); for (uint32_t q = 0; q < c && s.ok; q++) r.inputs.push_back(s.str());
                c = s.u32(); for (uint32_t q = 0; q < c && s.ok; q++) r.outputs.push_back(s.str());
                c = s.u32(); for (uint32_t q = 0; q < c && s.ok; q++) r.body.push_back(s.str());
                rcWords.push_back(r);
            }
        }
        if (!s.ok) in.ok = false;
    }
    if (!in.ok || isEntry.size() != code.size()) { if (err) *err = "corrupt image"; return false; }
    // Every operand must stay in code, and every branch target must land inside it.
    for (size_t ip = 0; ip < code.size();) {
        uint8_t op = code[ip];
        if (op >= OP_COUNT) { if (err) *err = "bad opcode in image"; return false; }
        ip += 1 + operandBytes(op);
        if (ip > code.size()) { if (err) *err = "truncated instruction in image"; return false; }
    }
    return true;
}

}  // namespace tapforth
