package dev.kobento.tap.host;

import dev.kobento.tap.json.JsonValue;

import java.util.function.Consumer;

// Canned HTTP replies (src/host/fixtures.h): url → {status, body, error}.
public final class FixtureWeb implements WebService {
    public JsonValue replies = new JsonValue();

    @Override
    public void request(HttpReq req, Consumer<HttpResp> done) {
        HttpResp r = new HttpResp();
        JsonValue rep = replies.get(req.url);
        if (rep == null) {
            r.error = "no fixture for " + req.url;
        } else {
            r.status = (long) rep.num("status", 200);
            r.body = rep.str("body");
            r.error = rep.str("error");
            if (r.error.isEmpty() && (long) r.body.length() > req.maxBytes) { r.body = ""; r.status = 0; r.error = "response over httpBytes"; }
        }
        done.accept(r);   // synchronously: the host runs it on its next tick
    }
}
