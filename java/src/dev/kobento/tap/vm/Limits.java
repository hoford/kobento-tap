package dev.kobento.tap.vm;

// tapforth::Limits. dataBytes and codeBytes are uint32 in C++ (at most 2^26 here).
public final class Limits {
    public int dataBytes = 16384;   // data arena
    public int codeBytes = 65536;   // bytecode
    public int dstack = 256, rstack = 128, fstack = 64;
    public long fuel = 200000;      // instructions per callback (uint64)
}
