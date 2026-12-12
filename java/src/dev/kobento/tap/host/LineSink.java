package dev.kobento.tap.host;

import dev.kobento.tap.Bytes;

import java.util.List;

// Prints tap lines (kobento-net /named format), one frame per block, ending in @commit.
public final class LineSink implements Sink {
    @Override
    public void apply(List<Change> changes) {
        byte[] b = Bytes.array(Sink.tapLines(changes));
        System.out.write(b, 0, b.length);
        System.out.flush();
    }
}
