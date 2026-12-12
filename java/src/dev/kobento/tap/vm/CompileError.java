package dev.kobento.tap.vm;

// Compile/link failure, with a line number.
public final class CompileError extends RuntimeException {
    public final String msg;
    public final int line;

    public CompileError(String msg, int line) {
        super(msg, null, false, false);
        this.msg = msg;
        this.line = line;
    }
}
