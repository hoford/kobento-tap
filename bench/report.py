#!/usr/bin/env python3
"""Turns the raw lines of bench/run.sh into the comparison table (bench/README.md says what each
column means).

    python3 bench/report.py bench/results/<file>.txt
"""
import sys


def parse(path):
    rows, notes, fails = {}, [], []
    for line in open(path):
        line = line.rstrip("\n")
        if line.startswith("#"):
            notes.append(line)
            continue
        parts = line.split()
        if len(parts) >= 3 and parts[1] == "bench":
            lang, name = parts[0], parts[2]
            rows.setdefault(name, {})[lang] = {k: float(v) for k, v in (p.split("=") for p in parts[3:])}
        elif line.strip():
            fails.append(line)
    return rows, notes, fails


def fmt_us(us):
    return f"{us / 1000:.2f} ms" if us >= 1000 else f"{us:.0f} µs"


def main():
    rows, notes, fails = parse(sys.argv[1])
    for n in notes:
        print(n)
    print()
    head = ["case", "C++ run", "Java run", "Java/C++", "C++ ns/op", "Java ns/op",
            "C++ load", "Java load", "Java cold run"]
    table = []
    for name in sorted(rows):
        c, j = rows[name].get("c++"), rows[name].get("java")
        if not c or not j:
            table.append([name, "-", "-", "missing", "", "", "", "", ""])
            continue
        if c["executed"] != j["executed"]:
            table.append([name, "-", "-", "DIFFERENT WORK", "", "", "", "", ""])
            continue
        vm = name.startswith("vm-")   # ns/op means something only where the VM does the work
        key = "load_us" if name.startswith("load-") else "run_us"   # a load- case measures loading
        table.append([
            name, fmt_us(c["run_us"]), fmt_us(j["run_us"]), f"{j[key] / c[key]:.2f}×" + (" load" if key == "load_us" else ""),
            f"{c['ns_per_op']:.2f}" if vm else "", f"{j['ns_per_op']:.2f}" if vm else "",
            fmt_us(c["load_us"]), fmt_us(j["load_us"]), fmt_us(j["run_cold_us"]),
        ])
    w = [max(len(str(r[k])) for r in table + [head]) for k in range(len(head))]
    print("  ".join(h.ljust(w[k]) for k, h in enumerate(head)))
    for r in table:
        print("  ".join((str(v).ljust(w[k]) if k == 0 else str(v).rjust(w[k])) for k, v in enumerate(r)))
    for f in fails:
        print(f)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
