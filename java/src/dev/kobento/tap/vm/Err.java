package dev.kobento.tap.vm;

// Error codes ("ior"): 0 is OK, negative is an error. -1..-12 are the syscall ABI codes of
// tapforth-syscalls.md §4; -20 and below are VM faults. (src/vm/tapforth.h enum Err)
public final class Err {
    private Err() {}

    public static final int OK = 0,
        E_DENIED = -1, E_NOMEM = -2, E_TIMEOUT = -3, E_NOTFOUND = -4, E_TYPE = -5,
        E_NET = -6, E_PARSE = -7, E_BUSY = -8, E_STALE = -9, E_FUEL = -10, E_RANGE = -11,
        E_HTTP = -12,
        E_STACK = -20, E_RSTACK = -21, E_FSTACK = -22, E_ADDR = -23, E_DIV0 = -24,
        E_BADOP = -25, E_XT = -26;

    public static String errName(int c) {
        switch (c) {
            case OK: return "ok";
            case E_DENIED: return "denied";
            case E_NOMEM: return "nomem";
            case E_TIMEOUT: return "timeout";
            case E_NOTFOUND: return "notfound";
            case E_TYPE: return "type";
            case E_NET: return "net";
            case E_PARSE: return "parse";
            case E_BUSY: return "busy";
            case E_STALE: return "stale";
            case E_FUEL: return "fuel";
            case E_RANGE: return "range";
            case E_HTTP: return "http";
            case E_STACK: return "stack";
            case E_RSTACK: return "rstack";
            case E_FSTACK: return "fstack";
            case E_ADDR: return "addr";
            case E_DIV0: return "div0";
            case E_BADOP: return "badop";
            case E_XT: return "xt";
            default: return "throw";
        }
    }
}
