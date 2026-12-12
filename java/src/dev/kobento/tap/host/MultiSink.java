package dev.kobento.tap.host;

import java.util.ArrayList;
import java.util.List;

public final class MultiSink implements Sink {
    public final List<Sink> sinks = new ArrayList<>();
    @Override public void apply(List<Change> changes) { for (Sink s : sinks) s.apply(changes); }
}
