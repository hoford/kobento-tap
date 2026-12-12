package dev.kobento.tap.host;

import java.util.Map;
import java.util.function.Consumer;

// ── Google ──
//
// Operations, with string arguments, answered with JSON text:
//   chat.spaces   {}                         → [{"id","name","type","last","unread"}]
//   chat.messages {"space","n"}              → [{"id","text","sender","mine","time"}]
//   chat.send     {"space","text"}           → {"id","time"}
//   calendar.events {"from","to"} (epoch s)  → [{"id","title","start","end","where"}]
// `account()` is the signed-in account ("" when nobody is signed in).
public interface GoogleService {
    boolean provides(String group);   // "google.chat", "google.calendar"
    String account();
    // `done` may be called on any thread, once. `args` is sorted by key.
    void call(String op, Map<String, String> args, Consumer<GoogleResult> done);
}
