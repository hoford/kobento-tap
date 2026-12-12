package dev.kobento.tap.host;

import java.util.List;

public interface Sink {
    // One committed frame: apply all of it, then repaint once.
    void apply(List<Change> changes);

    // Tap lines (kobento-net /named format), one frame per block, ending in @commit.
    static String tapLines(List<Change> changes) {
        StringBuilder out = new StringBuilder();
        for (Change c : changes) {
            // A tap line is one line: newlines in a string value are flattened.
            String text = c.value.text().replace('\n', ' ');
            out.append(c.name).append('=').append(text).append('\n');
        }
        return out.append("@commit\n").toString();
    }
}
