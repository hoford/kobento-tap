package dev.kobento.tap;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;

// Byte strings. C++ std::string holds bytes (UTF-8 text); so do the strings of this port: a
// Java String whose every char is one byte, 0..255 (ISO-8859-1). Lengths, truncation, hashing
// and comparisons are then byte-based exactly as in C++, with no UTF-8 decoding on the way.
// Convert at the edges only: text(…) for display to a Java/Android UI, utf8(…) for Java text
// going in.
public final class Bytes {
    private Bytes() {}

    public static String of(byte[] b) { return new String(b, StandardCharsets.ISO_8859_1); }
    public static String of(byte[] b, int off, int len) { return new String(b, off, len, StandardCharsets.ISO_8859_1); }
    public static byte[] array(String s) { return s.getBytes(StandardCharsets.ISO_8859_1); }

    // Java text → byte string (its UTF-8 bytes).
    public static String utf8(String text) { return of(text.getBytes(StandardCharsets.UTF_8)); }
    // Byte string → Java text (decoded as UTF-8).
    public static String text(String bytes) { return new String(array(bytes), StandardCharsets.UTF_8); }

    // A whole file as a byte string; null if it cannot be read. `path` is a byte string too.
    public static String readFile(String path) {
        try {
            if (Files.isDirectory(Paths.get(text(path)))) return null;
            return of(Files.readAllBytes(Paths.get(text(path))));
        } catch (IOException | RuntimeException e) {
            return null;
        }
    }
}
