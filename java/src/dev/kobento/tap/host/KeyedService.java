package dev.kobento.tap.host;

// The smaller device families (notify, audio, sensor, speech, xr): readings by key, and
// commands. src/host/services.h lists each family's keys; SysKeyed's words name them.
public interface KeyedService {
    boolean provides(String group);
    String text(String key);       // "" if unknown
    double number(String key);     // NaN if unknown
    // 0, or an error (Err.E_NOTFOUND: nothing to act on; Err.E_RANGE: an unknown command).
    int control(String cmd, String s, double n);
}
