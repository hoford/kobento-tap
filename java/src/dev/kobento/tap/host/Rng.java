package dev.kobento.tap.host;

// xorshift32: the same sequence in C++ and Java for a given seed.
public final class Rng {
    public int s;

    public Rng() { this(0x92D68CA2); }   // 2463534242
    public Rng(int seed) { s = seed != 0 ? seed : 0x92D68CA2; }

    public int next() { s ^= s << 13; s ^= s >>> 17; s ^= s << 5; return s; }
}
