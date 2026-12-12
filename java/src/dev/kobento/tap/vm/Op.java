package dev.kobento.tap.vm;

// Opcodes (src/vm/tapforth.h enum Op), their names and operand sizes.
public final class Op {
    private Op() {}

    public static final int
        OP_NOP = 0, OP_LIT = 1, OP_FLIT = 2, OP_SLIT = 3, OP_CALL = 4, OP_RET = 5, OP_JMP = 6, OP_JZ = 7,
        OP_SYS = 8, OP_EXEC = 9, OP_CATCH = 10, OP_THROW = 11,
        OP_DUP = 12, OP_DROP = 13, OP_SWAP = 14, OP_OVER = 15, OP_ROT = 16, OP_NROT = 17, OP_NIP = 18,
        OP_TUCK = 19, OP_PICK = 20, OP_2DUP = 21, OP_2DROP = 22, OP_QDUP = 23, OP_DEPTH = 24,
        OP_TOR = 25, OP_RFROM = 26, OP_RFETCH = 27,
        OP_ADD = 28, OP_SUB = 29, OP_MUL = 30, OP_DIV = 31, OP_MOD = 32, OP_NEG = 33, OP_ABS = 34,
        OP_MIN = 35, OP_MAX = 36,
        OP_AND = 37, OP_OR = 38, OP_XOR = 39, OP_INVERT = 40, OP_LSHIFT = 41, OP_RSHIFT = 42,
        OP_EQ = 43, OP_NE = 44, OP_LT = 45, OP_GT = 46, OP_LE = 47, OP_GE = 48, OP_ZEQ = 49, OP_ZLT = 50,
        OP_ZGT = 51, OP_INC = 52, OP_DEC = 53,
        OP_FETCH = 54, OP_STORE = 55, OP_CFETCH = 56, OP_CSTORE = 57, OP_PSTORE = 58, OP_FFETCH = 59,
        OP_FSTORE = 60, OP_CELLS = 61, OP_HERE = 62,
        OP_DO = 63, OP_LOOP = 64, OP_PLOOP = 65, OP_I = 66, OP_J = 67, OP_UNLOOP = 68,
        OP_FDUP = 69, OP_FDROP = 70, OP_FSWAP = 71, OP_FOVER = 72, OP_FROT = 73, OP_FNIP = 74, OP_FDEPTH = 75,
        OP_FADD = 76, OP_FSUB = 77, OP_FMUL = 78, OP_FDIV = 79, OP_FNEG = 80, OP_FABS = 81, OP_FMIN = 82,
        OP_FMAX = 83, OP_FSQRT = 84,
        OP_FSIN = 85, OP_FCOS = 86, OP_FTAN = 87, OP_FATAN2 = 88, OP_FPOW = 89, OP_FMOD = 90, OP_FFLOOR = 91,
        OP_FROUND = 92, OP_FCLAMP = 93, OP_FIFELSE = 94,
        OP_FEQ = 95, OP_FNE = 96, OP_FLT = 97, OP_FGT = 98, OP_FLE = 99, OP_FGE = 100, OP_F0EQ = 101,
        OP_S2F = 102, OP_F2S = 103,
        OP_COUNT = 104;

    private static final String[] NAMES = {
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

    public static String opName(int op) { return op >= 0 && op < OP_COUNT ? NAMES[op] : "?"; }

    // Operand bytes after each opcode.
    public static int operandBytes(int op) {
        switch (op) {
            case OP_LIT: case OP_FLIT: case OP_CALL: case OP_JMP: case OP_JZ:
            case OP_LOOP: case OP_PLOOP: return 4;
            case OP_SLIT: case OP_SYS: return 2;
            default: return 0;
        }
    }
}
