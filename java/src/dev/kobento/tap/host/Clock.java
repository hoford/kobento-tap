package dev.kobento.tap.host;

// The host's clock (src/host/services.h): core, always present.
public interface Clock {
    double nowMs();      // monotonic
    long epoch();        // UTC seconds
    int tzOffset();      // seconds east of UTC
}
