package dev.kobento.tap.host;

// A clock that moves only when told to: conformance runs and tests.
public final class ManualClock implements Clock {
    public double ms = 0;
    public long epoch0 = 1767225600L;   // 2026-01-01T00:00:00Z
    public int tz = 0;

    @Override public double nowMs() { return ms; }
    @Override public long epoch() { return epoch0 + (long) (ms / 1000.0); }
    @Override public int tzOffset() { return tz; }
}
