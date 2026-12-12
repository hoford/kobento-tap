package dev.kobento.tap.host;

import java.util.List;

// ── Storage ──
//
// Scopes: "tap:<instance>" (one Tap's own), "doc:<bento>" (shared by the Taps bound to one
// document). Quotas are enforced by the shared syscall code, from the sizes reported here.
public interface StorageService {
    String get(String scope, String key);   // null: absent
    void put(String scope, String key, String value);
    boolean del(String scope, String key);
    // Keys in a scope, sorted; and their total size (keys + values, bytes).
    List<String> keys(String scope);
    long bytes(String scope);
    // Files: names are flat ("notes.txt"), checked by the syscall layer.
    String readFile(String scope, String name);   // null: absent
    void writeFile(String scope, String name, String data);
    boolean deleteFile(String scope, String name);
    List<String> files(String scope);   // sorted
    long fileBytes(String scope);
}
