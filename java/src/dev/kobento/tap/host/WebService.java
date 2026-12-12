package dev.kobento.tap.host;

import java.util.function.Consumer;

// ── Web ──
public interface WebService {
    // Start a request. `done` may be called on any thread, once.
    void request(HttpReq req, Consumer<HttpResp> done);
}
