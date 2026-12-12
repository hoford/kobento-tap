package dev.kobento.tap.host;

// Something the host reports besides frames: faults, logs, throttling (taprun, conformance).
public final class HostEvent {
    public final String instance, kind, text;   // kind: log, fault, throttle, disabled
    public final int level;
    public HostEvent(String instance, String kind, String text, int level) {
        this.instance = instance; this.kind = kind; this.text = text; this.level = level;
    }
}
