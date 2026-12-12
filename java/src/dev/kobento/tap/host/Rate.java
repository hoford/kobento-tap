package dev.kobento.tap.host;

import java.util.ArrayDeque;

// A sliding count of events in the last window (rate limits).
public final class Rate {
    public final ArrayDeque<Double> at = new ArrayDeque<>();

    public boolean allow(double now, double windowMs, long max) {
        while (!at.isEmpty() && at.peekFirst() <= now - windowMs) at.pollFirst();
        if ((long) at.size() >= max) return false;
        at.addLast(now);
        return true;
    }
}
