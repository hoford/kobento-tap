package dev.kobento.tap.host;

public final class ProcRow {
    public String name = "";
    public double cpuSec = 0;    // cumulative CPU seconds
    public double mem = 0;       // resident bytes
    public int pid = 0;

    public ProcRow() {}
    public ProcRow(String name, double cpuSec, double mem, int pid) {
        this.name = name; this.cpuSec = cpuSec; this.mem = mem; this.pid = pid;
    }
}
