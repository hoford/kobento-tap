package dev.kobento.tap.host;

import dev.kobento.tap.json.Json;
import dev.kobento.tap.json.JsonValue;

import java.util.ArrayList;
import java.util.List;

// ── Shapes ──
public final class Shape {
    public String id = "";       // "sys.cpu"
    public int version = 1;
    public double maxHz = 0;     // 0: no limit
    public final List<FieldDef> fields = new ArrayList<>();
    public final List<ListDef> lists = new ArrayList<>();
    public final List<String> actions = new ArrayList<>();

    // Field ids: scalar fields are 0..n-1; a list item field is 0x100*(list+1) + field.
    public static int itemFid(int list, int field) { return 0x100 * (list + 1) + field; }

    static Value.Type typeOf(String s) {
        if (s.equals("int") || s.equals("integer") || s.equals("enum") || s.equals("bool")) return Value.Type.Int;
        if (s.equals("string") || s.equals("text")) return Value.Type.Str;
        return Value.Type.Float;
    }

    static void loadFields(JsonValue obj, List<FieldDef> out) {
        if (obj == null || !obj.isObj()) return;
        for (JsonValue.Member m : obj.o) {
            JsonValue def = m.value;
            FieldDef f = new FieldDef();
            f.name = m.key;
            f.type = typeOf(def.isStr() ? def.s : def.str("type", "float"));
            f.unit = def.isObj() ? def.str("unit") : "";
            out.add(f);
        }
    }

    public boolean load(String path, String[] err) {
        JsonValue v = new JsonValue();
        if (!Json.parseFile(path, v, err)) return false;
        return parse(v, path, err);
    }

    public boolean parse(JsonValue v, String where, String[] err) {
        id = v.str("shape");
        version = (int) v.num("version", 1);
        maxHz = v.num("max_hz", 0);
        loadFields(v.get("fields"), fields);
        JsonValue ls = v.get("lists");
        if (ls != null && ls.isObj()) {
            for (JsonValue.Member m : ls.o) {
                ListDef l = new ListDef();
                l.name = m.key;
                l.capacity = (int) m.value.num("capacity", 8);
                loadFields(m.value.get("fields"), l.fields);
                lists.add(l);
            }
        }
        JsonValue acts = v.get("actions");
        if (acts != null) {
            if (acts.isArr()) for (JsonValue a : acts.a) actions.add(a.s);
            else if (acts.isObj()) for (JsonValue.Member m : acts.o) actions.add(m.key);
        }
        if (id.isEmpty()) { err[0] = where + ": no \"shape\" id"; return false; }
        return true;
    }
}
