package dev.kobento.tap.vm;

// A VM fault or an uncaught THROW. Carries the ior. No stack trace: CATCH uses it as control flow.
public final class Trap extends RuntimeException {
    public final int code;
    public final String msg;

    public Trap(int code, String msg) {
        super(msg, null, false, false);
        this.code = code;
        this.msg = msg;
    }
}
