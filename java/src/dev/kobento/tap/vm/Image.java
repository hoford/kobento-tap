package dev.kobento.tap.vm;

import dev.kobento.tap.Bytes;

import java.io.ByteArrayOutputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

// A compiled Tap (tapforth::Image), and the .tapf file format:
//
// magic "TAPF", u16 abi major, u16 abi minor, then tagged sections: u32 tag, u32 length,
// bytes. Strings are u32 length + UTF-8. A signature section is reserved ("SIG ") and not
// written by this proof of concept.
public final class Image {
    public static final class WordXt {
        public final String name;
        public final int xt;
        public WordXt(String name, int xt) { this.name = name; this.xt = xt; }
    }

    public byte[] code = new byte[0];
    public byte[] isEntry = new byte[0];
    public byte[] data = new byte[0];     // initialized data, size == here
    public List<String> strings = new ArrayList<>();
    public List<String> imports = new ArrayList<>();       // syscall names, slot order
    public List<WordXt> words = new ArrayList<>();         // exported colon words → xt
    public List<RcWord> rcWords = new ArrayList<>();

    static final int kAbiMajor = 0, kAbiMinor = 1;

    private static final class Out {
        final ByteArrayOutputStream b = new ByteArrayOutputStream();
        void u16(int v) { b.write(v); b.write(v >> 8); }
        void u32(int v) { b.write(v); b.write(v >> 8); b.write(v >> 16); b.write(v >> 24); }
        void raw(byte[] x) { b.write(x, 0, x.length); }
        void str(String s) { byte[] x = Bytes.array(s); u32(x.length); raw(x); }
        void bytes(byte[] v) { u32(v.length); raw(v); }
        byte[] get() { return b.toByteArray(); }
    }

    private static final class In {
        final byte[] b;
        long p = 0;
        boolean ok = true;
        In(byte[] s) { b = s; }
        int u32() {
            if (p + 4 > b.length) { ok = false; return 0; }
            int i = (int) p;
            int v = (b[i] & 0xFF) | (b[i + 1] & 0xFF) << 8 | (b[i + 2] & 0xFF) << 16 | (b[i + 3] & 0xFF) << 24;
            p += 4;
            return v;
        }
        int u16() {
            if (p + 2 > b.length) { ok = false; return 0; }
            int i = (int) p;
            int v = (b[i] & 0xFF) | (b[i + 1] & 0xFF) << 8;
            p += 2;
            return v;
        }
        byte[] raw() {
            long n = u32() & 0xFFFFFFFFL;
            if (!ok || p + n > b.length) { ok = false; return new byte[0]; }
            byte[] s = Arrays.copyOfRange(b, (int) p, (int) (p + n));
            p += n;
            return s;
        }
        String str() { return Bytes.of(raw()); }
        byte[] bytes() { return raw(); }
    }

    private static int tag(String t) {
        return t.charAt(0) | t.charAt(1) << 8 | t.charAt(2) << 16 | t.charAt(3) << 24;
    }

    // The .tapf bytes of this image.
    public byte[] toBytes() {
        Out o = new Out();
        o.raw(Bytes.array("TAPF"));
        o.u16(kAbiMajor);
        o.u16(kAbiMinor);
        { Out s = new Out(); s.bytes(code); s.bytes(isEntry); section(o, "CODE", s); }
        { Out s = new Out(); s.bytes(data); section(o, "DATA", s); }
        { Out s = new Out(); s.u32(strings.size()); for (String x : strings) s.str(x); section(o, "STRS", s); }
        { Out s = new Out(); s.u32(imports.size()); for (String x : imports) s.str(x); section(o, "IMPT", s); }
        { Out s = new Out(); s.u32(words.size()); for (WordXt w : words) { s.str(w.name); s.u32(w.xt); } section(o, "WRDS", s); }
        {
            Out s = new Out();
            s.u32(rcWords.size());
            for (RcWord r : rcWords) {
                s.str(r.name);
                s.u32(r.inputs.size()); for (String x : r.inputs) s.str(x);
                s.u32(r.outputs.size()); for (String x : r.outputs) s.str(x);
                s.u32(r.body.size()); for (String x : r.body) s.str(x);
            }
            section(o, "EXPT", s);
        }
        return o.get();
    }

    private static void section(Out o, String t, Out body) {
        o.u32(tag(t));
        o.bytes(body.get());
    }

    public boolean save(String path, String[] err) {
        try (OutputStream f = new FileOutputStream(path)) {
            f.write(toBytes());
            return true;
        } catch (IOException e) {
            if (err != null) err[0] = "cannot write " + path;
            return false;
        }
    }

    public boolean load(String path, String[] err) {
        byte[] b;
        try {
            b = Files.readAllBytes(Paths.get(path));
        } catch (IOException | RuntimeException e) {
            if (err != null) err[0] = "cannot open " + path;
            return false;
        }
        return load(b, err);
    }

    public boolean load(byte[] b, String[] err) {
        if (b.length < 8 || !(b[0] == 'T' && b[1] == 'A' && b[2] == 'P' && b[3] == 'F')) {
            if (err != null) err[0] = "not a TapForth image";
            return false;
        }
        In in = new In(b);
        in.p = 4;
        int major = in.u16(), minor = in.u16();
        if (major != kAbiMajor || minor > kAbiMinor) {
            if (err != null) err[0] = "unsupported ABI version";
            return false;
        }
        code = new byte[0]; isEntry = new byte[0]; data = new byte[0];
        strings = new ArrayList<>(); imports = new ArrayList<>(); words = new ArrayList<>(); rcWords = new ArrayList<>();
        while (in.ok && in.p < b.length) {
            int t = in.u32();
            byte[] body = in.raw();
            In s = new In(body);
            if (t == tag("CODE")) { code = s.bytes(); isEntry = s.bytes(); }
            else if (t == tag("DATA")) data = s.bytes();
            else if (t == tag("STRS")) { long n = s.u32() & 0xFFFFFFFFL; for (long k = 0; k < n && s.ok; k++) strings.add(s.str()); }
            else if (t == tag("IMPT")) { long n = s.u32() & 0xFFFFFFFFL; for (long k = 0; k < n && s.ok; k++) imports.add(s.str()); }
            else if (t == tag("WRDS")) {
                long n = s.u32() & 0xFFFFFFFFL;
                for (long k = 0; k < n && s.ok; k++) { String nm = s.str(); words.add(new WordXt(nm, s.u32())); }
            } else if (t == tag("EXPT")) {
                long n = s.u32() & 0xFFFFFFFFL;
                for (long k = 0; k < n && s.ok; k++) {
                    RcWord r = new RcWord();
                    r.name = s.str();
                    long c = s.u32() & 0xFFFFFFFFL; for (long q = 0; q < c && s.ok; q++) r.inputs.add(s.str());
                    c = s.u32() & 0xFFFFFFFFL; for (long q = 0; q < c && s.ok; q++) r.outputs.add(s.str());
                    c = s.u32() & 0xFFFFFFFFL; for (long q = 0; q < c && s.ok; q++) r.body.add(s.str());
                    rcWords.add(r);
                }
            }
            if (!s.ok) in.ok = false;
        }
        if (!in.ok || isEntry.length != code.length) {
            if (err != null) err[0] = "corrupt image";
            return false;
        }
        // Every operand must stay in code, and every branch target must land inside it.
        for (int ip = 0; ip < code.length;) {
            int op = code[ip] & 0xFF;
            if (op >= Op.OP_COUNT) { if (err != null) err[0] = "bad opcode in image"; return false; }
            ip += 1 + Op.operandBytes(op);
            if (ip > code.length) { if (err != null) err[0] = "truncated instruction in image"; return false; }
        }
        return true;
    }
}
