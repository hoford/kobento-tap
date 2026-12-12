package dev.kobento.tap.host;

import dev.kobento.tap.Bytes;
import dev.kobento.tap.json.Json;
import dev.kobento.tap.json.JsonValue;

import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.List;

public final class Bento {
    public String id = "", dir = "", doc = "", shapesDir = "", tapsDir = "";
    public final List<Binding> needs = new ArrayList<>();

    private static String normal(String dir, String p) {
        if (p.isEmpty()) return p;
        String s = Paths.get(Bytes.text(dir)).resolve(Bytes.text(p)).normalize().toString();
        return Bytes.utf8(s.isEmpty() ? "." : s);
    }

    public boolean load(String path, String[] err) {
        JsonValue v = new JsonValue();
        if (!Json.parseFile(path, v, err)) return false;
        Path parent = Paths.get(Bytes.text(path)).getParent();
        dir = parent == null ? "" : Bytes.utf8(parent.toString());
        if (dir.isEmpty()) dir = ".";
        Path fn = Paths.get(Bytes.text(dir)).getFileName();
        id = v.str("id", fn == null ? "" : Bytes.utf8(fn.toString()));
        doc = normal(dir, v.str("doc"));
        shapesDir = normal(dir, v.str("shapes", "shapes"));
        tapsDir = normal(dir, v.str("taps", "taps"));
        JsonValue n = v.get("needs");
        if (n != null && n.isObj()) {
            for (JsonValue.Member m : n.o) {
                Binding b = new Binding();
                b.instance = m.key;
                b.shape = m.value.str("shape");
                b.tap = m.value.str("tap");
                JsonValue c = m.value.get("config");
                if (c != null && c.isObj()) for (JsonValue.Member cv : c.o) b.config.put(cv.key, cv.value);
                needs.add(b);
            }
        }
        return true;
    }
}
