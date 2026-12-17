package dev.kobento.tap.host;

import dev.kobento.tap.json.Json;
import dev.kobento.tap.json.JsonValue;

import java.util.Map;
import java.util.function.Consumer;

// A Google account with canned answers: "account", op → {status, json, error}.
public final class FixtureGoogle implements GoogleService {
    public JsonValue answers = new JsonValue();

    @Override
    public boolean provides(String g) {
        JsonValue p = answers.get("provides");
        if (p == null || !p.isArr()) return g.equals("google.chat") || g.equals("google.calendar") || g.equals("google.photos");
        for (JsonValue x : p.a) if (x.s.equals(g)) return true;
        return false;
    }

    @Override public String account() { return answers.str("account"); }

    @Override
    public void call(String op, Map<String, String> args, Consumer<GoogleResult> done) {
        GoogleResult r = new GoogleResult();
        JsonValue a;
        if (account().isEmpty()) {
            r.status = -1;   // E_DENIED
            r.error = "not signed in";
        } else if ((a = answers.get(op)) != null) {
            r.status = (int) a.num("status", 0);
            JsonValue j = a.get("json");
            if (j != null) r.json = Json.dump(j);
            r.error = a.str("error");
        } else {
            r.status = -4;   // E_NOTFOUND
            r.error = "no fixture for " + op;
        }
        // The text sent is echoed into the reply's "echo" so a case can see what went out.
        if (op.equals("chat.send") && r.status == 0) {
            String text = args.get("text");
            JsonValue v = new JsonValue();
            Json.parse(r.json.isEmpty() ? "{}" : r.json, v);
            if (v.isObj() && text != null) {
                v.o.add(new JsonValue.Member("echo", JsonValue.ofStr(text)));
                r.json = Json.dump(v);
            }
        }
        done.accept(r);
    }
}
