// TapForth: the VM that runs Taps. A fresh design (not a zForth fork), built for this job:
//
//  * token-threaded bytecode in a code space the program cannot write;
//  * a byte-addressed data arena, every access bounds-checked;
//  * 32-bit cells on the data stack, binary32 floats on their own stack (RC's FLOAT, so a
//    pure `rc:` word computes the same bits in the VM and in the player);
//  * host objects (strings, JSON, requests) are opaque handles, never pointers;
//  * a fuel budget per callback, so a looping Tap cannot stall the renderer;
//  * syscalls are imported by name and linked through a host callback that enforces the
//    Tap's capabilities: a syscall that was not granted cannot be compiled or linked.
//
// See docs/TAPFORTH_VM.md for the design and the instruction set.
#pragma once

#include <cstdint>
#include <exception>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace tapforth {

using Cell = int32_t;

// Error codes ("ior"): 0 is OK, negative is an error. -1..-12 are the syscall ABI codes of
// tapforth-syscalls.md §4; -20 and below are VM faults.
enum Err : int32_t {
    OK = 0,
    E_DENIED = -1, E_NOMEM = -2, E_TIMEOUT = -3, E_NOTFOUND = -4, E_TYPE = -5,
    E_NET = -6, E_PARSE = -7, E_BUSY = -8, E_STALE = -9, E_FUEL = -10, E_RANGE = -11,
    E_HTTP = -12,
    E_STACK = -20, E_RSTACK = -21, E_FSTACK = -22, E_ADDR = -23, E_DIV0 = -24,
    E_BADOP = -25, E_XT = -26,
};
const char* errName(int32_t code);

// A VM fault or an uncaught THROW. Carries the ior.
struct Trap : std::exception {
    int32_t code;
    std::string msg;
    Trap(int32_t c, std::string m) : code(c), msg(std::move(m)) {}
    const char* what() const noexcept override { return msg.c_str(); }
};

// Compile/link failure, with a line number.
struct CompileError : std::exception {
    std::string msg;
    int line;
    CompileError(std::string m, int l) : msg(std::move(m)), line(l) {}
    const char* what() const noexcept override { return msg.c_str(); }
};

enum Op : uint8_t {
    OP_NOP = 0, OP_LIT, OP_FLIT, OP_SLIT, OP_CALL, OP_RET, OP_JMP, OP_JZ, OP_SYS, OP_EXEC,
    OP_CATCH, OP_THROW,
    OP_DUP, OP_DROP, OP_SWAP, OP_OVER, OP_ROT, OP_NROT, OP_NIP, OP_TUCK, OP_PICK,
    OP_2DUP, OP_2DROP, OP_QDUP, OP_DEPTH,
    OP_TOR, OP_RFROM, OP_RFETCH,
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_NEG, OP_ABS, OP_MIN, OP_MAX,
    OP_AND, OP_OR, OP_XOR, OP_INVERT, OP_LSHIFT, OP_RSHIFT,
    OP_EQ, OP_NE, OP_LT, OP_GT, OP_LE, OP_GE, OP_ZEQ, OP_ZLT, OP_ZGT, OP_INC, OP_DEC,
    OP_FETCH, OP_STORE, OP_CFETCH, OP_CSTORE, OP_PSTORE, OP_FFETCH, OP_FSTORE,
    OP_CELLS, OP_HERE,
    OP_DO, OP_LOOP, OP_PLOOP, OP_I, OP_J, OP_UNLOOP,
    OP_FDUP, OP_FDROP, OP_FSWAP, OP_FOVER, OP_FROT, OP_FNIP, OP_FDEPTH,
    OP_FADD, OP_FSUB, OP_FMUL, OP_FDIV, OP_FNEG, OP_FABS, OP_FMIN, OP_FMAX, OP_FSQRT,
    OP_FSIN, OP_FCOS, OP_FTAN, OP_FATAN2, OP_FPOW, OP_FMOD, OP_FFLOOR, OP_FROUND,
    OP_FCLAMP, OP_FIFELSE,
    OP_FEQ, OP_FNE, OP_FLT, OP_FGT, OP_FLE, OP_FGE, OP_F0EQ,
    OP_S2F, OP_F2S,
    OP_COUNT
};
const char* opName(uint8_t op);

struct Limits {
    uint32_t dataBytes = 16384;   // data arena
    uint32_t codeBytes = 65536;   // bytecode
    int dstack = 256, rstack = 128, fstack = 64;
    uint64_t fuel = 200000;       // instructions per callback
};

class Vm {
public:
    explicit Vm(const Limits& l = {});

    Limits lim;
    std::vector<uint8_t> code;
    std::vector<uint8_t> isEntry;   // 1 where a word starts: the only valid EXECUTE targets
    std::vector<uint8_t> mem;       // data arena, mem.size() == lim.dataBytes
    uint32_t here = 0;              // next free data byte

    // Import slots, filled by the linker. OP_SYS k calls slots[k].
    std::vector<std::function<void(Vm&)>> slots;
    std::vector<std::string> slotNames;
    // String literal k → a string handle (host-owned).
    std::function<Cell(uint16_t)> stringLiteral;

    uint64_t fuel = 0;       // remaining in the current callback
    uint64_t executed = 0;   // lifetime instruction count (stats)

    // Stacks.
    void push(Cell v) { if (dsp >= lim.dstack) overflow(E_STACK); ds[dsp++] = v; }
    Cell pop() { if (dsp <= 0) underflow(E_STACK); return ds[--dsp]; }
    Cell& top() { if (dsp <= 0) underflow(E_STACK); return ds[dsp - 1]; }
    void fpush(float v) { if (fsp >= lim.fstack) overflow(E_FSTACK); fs[fsp++] = v; }
    float fpop() { if (fsp <= 0) underflow(E_FSTACK); return fs[--fsp]; }
    void rpush(uint32_t v) { if (rsp >= lim.rstack) overflow(E_RSTACK); rs[rsp++] = v; }
    uint32_t rpop() { if (rsp <= 0) underflow(E_RSTACK); return rs[--rsp]; }
    int depth() const { return dsp; }
    int fdepth() const { return fsp; }
    void resetStacks() { dsp = rsp = fsp = 0; }
    const Cell* dataStack() const { return ds.data(); }

    // Data arena access, bounds-checked.
    Cell fetch(Cell addr) const;
    void store(Cell addr, Cell v);
    float ffetch(Cell addr) const;
    void fstore(Cell addr, float v);
    uint8_t cfetch(Cell addr) const;
    void cstore(Cell addr, uint8_t v);

    // Run the word at `xt` to completion. Throws Trap. Callers set `fuel` first.
    void execute(uint32_t xt);
    // Run one primitive opcode (interpret mode).
    void runPrimitive(uint8_t op);

private:
    std::vector<Cell> ds;
    std::vector<uint32_t> rs;
    std::vector<float> fs;
    int dsp = 0, rsp = 0, fsp = 0;

    [[noreturn]] void overflow(int32_t code) const;
    [[noreturn]] void underflow(int32_t code) const;
    void checkAddr(Cell addr, int n) const;
    uint32_t u32(uint32_t at) const;
    void run(uint32_t ip);
};

// ── Images and the compiler ─────────────────────────────────────────────

struct RcWord {   // a pure `rc:` word, kept for lowering to an RC expression
    std::string name;
    std::vector<std::string> inputs, outputs;   // float-stack names from the stack comment
    std::vector<std::string> body;              // tokens
};

struct Image {
    std::vector<uint8_t> code;
    std::vector<uint8_t> isEntry;
    std::vector<uint8_t> data;     // initialized data, size == here
    std::vector<std::string> strings;
    std::vector<std::string> imports;              // syscall names, slot order
    std::vector<std::pair<std::string, uint32_t>> words;   // exported colon words → xt
    std::vector<RcWord> rcWords;

    bool save(const std::string& path, std::string* err) const;
    bool load(const std::string& path, std::string* err);
};

// What the compiler asks the host.
struct CompileHost {
    // Link a syscall by name for this Tap: fill `fn`, or return false with `err` (unknown
    // syscall, or not granted by the manifest).
    std::function<bool(const std::string& name, std::function<void(Vm&)>& fn, std::string& err)> link;
    // Is `name` a syscall at all (granted or not)? Lets the compiler say "not granted"
    // rather than "unknown word".
    std::function<bool(const std::string& name)> isSyscall;
    // Words the host predefines for this Tap: shape field ids (#temp), actions
    // (act:refresh), config (cfg:lat), units (u:pct). Int, float or string constants.
    struct Const { enum Kind { Int, Float, Str } kind; Cell i; float f; std::string s; };
    std::unordered_map<std::string, Const> constants;
    // Called when a syscall is compiled right after an integer literal (e.g. `#temp
    // f>field`), so the host can type-check field use at compile time.
    std::function<bool(const std::string& sys, Cell literal, std::string& err)> checkLiteralArg;
};

class Compiler {
public:
    Compiler(Vm& vm, Image& img, CompileHost& host);
    // Compile (and run top-level code of) a source text. Throws CompileError.
    void compile(const std::string& source);
    // Look up a colon word's xt; false if absent.
    bool find(const std::string& name, uint32_t& xt) const;
    // Lower a pure rc: word to an RC infix expression (the json2rc expression syntax).
    // `bindings` maps the word's input names to expressions (e.g. "@mem.used").
    static std::string lower(const Image& img, const std::string& word,
                             const std::unordered_map<std::string, std::string>& bindings);

private:
    struct Word {
        enum Kind { Prim, Colon, Const, FConst, Var, Sys, SConst } kind;
        uint32_t v = 0;      // opcode, xt, value, address, or import slot
        float f = 0;
        bool pure = false;   // usable inside rc:
    };
    Vm& vm;
    Image& img;
    CompileHost& host;
    std::unordered_map<std::string, Word> dict;
    std::unordered_map<std::string, uint16_t> importSlots;

    // Parse state
    std::string src;
    size_t pos = 0;
    int line = 1;
    bool compiling = false;
    std::string current;      // word being defined
    uint32_t currentXt = 0;
    bool currentPure = false;
    RcWord currentRc;
    struct Ctl { char kind; uint32_t at; };   // 'i' if, 'e' else, 'b' begin, 'w' while, 'd' do
    std::vector<Ctl> ctl;
    bool lastWasLit = false;
    Cell lastLit = 0;

    std::string token();
    std::string untilChar(char c);
    void emit8(uint8_t b);
    void emit16(uint16_t v);
    void emit32(uint32_t v);
    void patch32(uint32_t at, uint32_t v);
    uint32_t codeHere() const { return (uint32_t) vm.code.size(); }
    void compileWord(const std::string& t);
    void interpretWord(const std::string& t);
    bool number(const std::string& t, bool& isFloat, Cell& i, float& f) const;
    uint16_t stringIndex(const std::string& s);
    uint16_t importSlot(const std::string& name);
    [[noreturn]] void fail(const std::string& msg) const;
    void defineHostConstants();
};

}  // namespace tapforth
