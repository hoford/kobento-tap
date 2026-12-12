package dev.kobento.tap.host;

import dev.kobento.tap.vm.Err;
import dev.kobento.tap.vm.Trap;

import java.util.ArrayList;
import java.util.List;

// ── Handles ──
//
// A handle is type << 24 | generation << 16 | slot. Freed slots are reused last-freed first.
public final class Handles {
    public long maxLive = 1024, maxBytes = 1 << 20;

    private final List<HandleEntry> slots = new ArrayList<>();
    private final List<Integer> free = new ArrayList<>(), frame = new ArrayList<>();
    private long live = 0, bytes = 0;

    // Frame-scoped until keep().
    public int make(HandleEntry e) {
        if (live >= maxLive) throw new Trap(Err.E_NOMEM, "too many live handles");
        if (bytes + e.bytes > maxBytes) throw new Trap(Err.E_NOMEM, "heap limit reached");
        int idx;
        if (!free.isEmpty()) idx = free.remove(free.size() - 1);
        else {
            if (slots.size() >= 0xFFFF) throw new Trap(Err.E_NOMEM, "handle table full");
            idx = slots.size();
            slots.add(new HandleEntry());
        }
        int gen = (slots.get(idx).gen + 1) & 0xFF;
        e.gen = gen;
        e.live = true;
        e.kept = false;
        slots.set(idx, e);
        live++;
        bytes += e.bytes;
        frame.add(idx);
        return (e.type & 0xFF) << 24 | gen << 16 | idx;
    }

    // Throws Trap E_STALE / E_TYPE.
    public HandleEntry get(int h, int type) {
        int idx = h & 0xFFFF, ty = (h >>> 24) & 0xFF, gen = (h >>> 16) & 0xFF;
        if (idx >= slots.size() || !slots.get(idx).live || slots.get(idx).gen != gen)
            throw new Trap(Err.E_STALE, "stale or invalid handle");
        if (ty != type || slots.get(idx).type != type) throw new Trap(Err.E_TYPE, "wrong handle type");
        return slots.get(idx);
    }

    private boolean valid(int h) {
        int idx = h & 0xFFFF;
        return idx < slots.size() && slots.get(idx).live && slots.get(idx).gen == ((h >>> 16) & 0xFF);
    }

    public void keep(int h) {
        if (valid(h)) slots.get(h & 0xFFFF).kept = true;
    }

    private void drop(int idx) {
        int gen = slots.get(idx).gen;
        bytes -= slots.get(idx).bytes;
        HandleEntry empty = new HandleEntry();
        empty.gen = gen;
        slots.set(idx, empty);
        free.add(idx);
        live--;
    }

    public void release(int h) {
        if (valid(h)) drop(h & 0xFFFF);
    }

    // Free everything created this frame and not kept.
    public void endFrame() {
        for (int idx : frame)
            if (idx < slots.size() && slots.get(idx).live && !slots.get(idx).kept) drop(idx);
        frame.clear();
    }

    public long live() { return live; }
    public long bytes() { return bytes; }
}
