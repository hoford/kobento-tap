package dev.kobento.tap.host;

import dev.kobento.tap.Bytes;
import dev.kobento.tap.CLib;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.nio.file.StandardCopyOption;

// A directory on disk: <root>/<scope>/kv/<key> and <root>/<scope>/files/<name>, the same layout
// as the C++ DirStorage. Everything is loaded at start and kept in memory too.
public final class DirStorage extends MemoryStorage {
    public final String root;

    public DirStorage(String root) {
        this.root = root;
        load();
    }

    // Scope "tap:cpu" → directory "tap%3Acpu"; keys and file names are already restricted to
    // [A-Za-z0-9._-] by the syscall layer.
    static String dirName(String s) {
        StringBuilder out = new StringBuilder();
        for (int k = 0; k < s.length(); k++) {
            char c = s.charAt(k);
            if (CLib.isalnum(c) || c == '.' || c == '_' || c == '-') out.append(c);
            else out.append(String.format("%%%02X", (int) c));
        }
        return out.toString();
    }

    static String undirName(String s) {
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < s.length(); i++) {
            if (s.charAt(i) == '%' && i + 2 < s.length()) {
                out.append((char) (stoi16(s.substring(i + 1, i + 3)) & 0xFF));
                i += 2;
            } else {
                out.append(s.charAt(i));
            }
        }
        return out.toString();
    }

    // std::stoi(x, nullptr, 16): leading hex digits; none is an error.
    private static int stoi16(String x) {
        int v = 0, k = 0;
        for (; k < x.length() && CLib.isalnum(x.charAt(k)); k++) {
            int d = Character.digit(x.charAt(k), 16);
            if (d < 0) break;
            v = v * 16 + d;
        }
        if (k == 0) throw new IllegalArgumentException("stoi");
        return v;
    }

    // File names on disk are Java text; our names are byte strings.
    private static String fsName(String bytes) { return Bytes.text(bytes); }

    private static void spill(Path p, String data) {
        try {
            Files.createDirectories(p.getParent());
            Path tmp = p.resolveSibling(p.getFileName().toString() + ".tmp");
            Files.write(tmp, Bytes.array(data));
            // Whole value or the old one, never half.
            Files.move(tmp, p, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
        } catch (IOException e) {
            // As the C++ (std::ofstream / rename without error checks… rename throws there).
            throw new RuntimeException(e.getMessage(), e);
        }
    }

    private static String extension(String name) {
        int dot = name.lastIndexOf('.');
        return dot <= 0 || name.equals("..") ? "" : name.substring(dot);
    }

    private void load() {
        File r = new File(root);
        if (!r.isDirectory()) return;
        File[] scopes = r.listFiles();
        if (scopes == null) return;
        for (File scope : scopes) {
            if (!scope.isDirectory()) continue;
            String sc;
            try {
                sc = undirName(Bytes.utf8(scope.getName()));
            } catch (IllegalArgumentException e) {
                continue;
            }
            for (String kind : new String[] {"kv", "files"}) {
                File d = new File(scope, kind);
                if (!d.isDirectory()) continue;
                File[] fl = d.listFiles();
                if (fl == null) continue;
                for (File f : fl) {
                    if (!f.isFile() || extension(f.getName()).equals(".tmp")) continue;
                    String data = Bytes.readFile(f.getPath());
                    if (data == null) data = "";
                    (kind.equals("kv") ? kv : fs).computeIfAbsent(sc, x -> new java.util.TreeMap<>())
                        .put(Bytes.utf8(f.getName()), data);
                }
            }
        }
    }

    private Path path(String sc, String kind, String name) {
        return Paths.get(root, dirName(sc), kind, fsName(name));
    }

    @Override public synchronized void put(String sc, String k, String v) {
        super.put(sc, k, v);
        spill(path(sc, "kv", k), v);
    }
    @Override public synchronized boolean del(String sc, String k) {
        try { Files.deleteIfExists(path(sc, "kv", k)); } catch (IOException | RuntimeException ignored) { }
        return super.del(sc, k);
    }
    @Override public synchronized void writeFile(String sc, String n, String d) {
        super.writeFile(sc, n, d);
        spill(path(sc, "files", n), d);
    }
    @Override public synchronized boolean deleteFile(String sc, String n) {
        try { Files.deleteIfExists(path(sc, "files", n)); } catch (IOException | RuntimeException ignored) { }
        return super.deleteFile(sc, n);
    }
}
