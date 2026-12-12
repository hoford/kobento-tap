package dev.kobento.tap.host;

import java.util.TimeZone;

public final class RealClock implements Clock {
    private static final long T0 = System.nanoTime();

    @Override public double nowMs() { return (System.nanoTime() - T0) / 1e6; }
    @Override public long epoch() { return Math.floorDiv(System.currentTimeMillis(), 1000L); }
    @Override public int tzOffset() { return TimeZone.getDefault().getOffset(System.currentTimeMillis()) / 1000; }
}
