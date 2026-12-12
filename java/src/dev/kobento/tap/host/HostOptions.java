package dev.kobento.tap.host;

// Options for the whole host.
public final class HostOptions {
    public boolean imperial = false;   // user preference for fmt-unit: °F instead of °C
    public boolean verbose = false;
    public TapLimits ceiling = TapLimits.hostCeiling();   // the most any Tap may have
}
