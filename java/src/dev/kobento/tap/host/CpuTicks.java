package dev.kobento.tap.host;

// Per core, cumulative (uint64 values in longs).
public final class CpuTicks {
    public long[] busy = new long[0], total = new long[0];
}
