package dev.kobento.tap.vm;

import java.util.Arrays;

// A growable byte vector (std::vector<uint8_t>).
public final class ByteBuf {
    private byte[] a;
    private int n;

    public ByteBuf() { a = new byte[256]; }
    public ByteBuf(byte[] init) { a = Arrays.copyOf(init, Math.max(16, init.length)); n = init.length; }

    public int size() { return n; }
    public int get(int i) { return a[i] & 0xFF; }
    public void set(int i, int v) { a[i] = (byte) v; }
    public void add(int v) {
        if (n == a.length) a = Arrays.copyOf(a, a.length * 2);
        a[n++] = (byte) v;
    }
    public void resize(int size) {
        if (size > a.length) a = Arrays.copyOf(a, Math.max(size, a.length * 2));
        if (size > n) Arrays.fill(a, n, size, (byte) 0);
        n = size;
    }
    public byte[] toArray() { return Arrays.copyOf(a, n); }
    public void assign(byte[] b) { a = Arrays.copyOf(b, Math.max(16, b.length)); n = b.length; }
}
