package dev.kobento.tap.host;

import dev.kobento.tap.vm.Vm;

// A syscall: name, the capability group that grants it, its stack effect (for docs and
// `tapc syscalls`), and the implementation.
public final class SysDef {
    public interface Fn { void call(Tap t, Vm vm); }

    public final String name, cap, effect;
    public final Fn fn;
    public SysDef(String name, String cap, String effect, Fn fn) { this.name = name; this.cap = cap; this.effect = effect; this.fn = fn; }
}
