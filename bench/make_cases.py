#!/usr/bin/env python3
"""Writes the benchmark cases (bench/cases/<name>/) from the table below.

A benchmark case is a conformance case (docs/PARITY.md): a Tap, an optional script and
fixtures, and an expected.txt. `tapc bench` and the Java port refuse to time a case whose trace
differs from expected.txt, so both runtimes are always timed doing the same, correct work, down
to the number of VM instructions. Each workload logs one checksum at the end, so the trace shows
the work was done and stays short.

After changing a case: run this, `tapc conform --print` it and READ the trace, then
`tapc conform --bless` it, then check the Java side with `bench/run.sh`.

    python3 bench/make_cases.py
"""
import json
import os
import shutil

HERE = os.path.dirname(os.path.abspath(__file__))
CASES = os.path.join(HERE, "cases")

PRELUDE = """\\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
"""

# The pure-VM cases do their work in one action callback, which may take up to the host's fuel
# ceiling. Not in main: main runs while the Tap loads, and loading is timed on its own.
BIG = {"fuel": 5000000, "fuelPerSec": 20000000}
GO = "action tap://t/go\ntick\n"

cases = {}


def case(name, what, src, caps=None, limits=None, script=None, fixtures=None):
    cases[name] = dict(what=what, src=src, caps=caps or {}, limits=limits, script=script, fixtures=fixtures)


# ── The interpreter ─────────────────────────────────────────────────────

case("vm-dispatch", "integer loop: instruction dispatch and the data stack", """
: work ( -- ) 0 400000 0 do i xor 3 + loop .n ;
: main ['] work act:go on-action ;
""", limits=BIG, script=GO)

case("vm-calls", "recursive fib 24: call, return and the return stack", """
: fib ( n -- f ) dup 2 < if exit then dup 1- recurse swap 2 - recurse + ;
: work ( -- ) 24 fib .n ;
: main ['] work act:go on-action ;
""", limits=BIG, script=GO)

case("vm-memory", "sieve of Eratosthenes to 8000, ten times: bounds-checked c@ and c!", """
create flags 8000 allot
: clear ( -- ) 8000 0 do 1 flags i + c! loop ;
: strike ( p -- ) dup dup + begin dup 8000 < while 0 over flags + c! over + repeat 2drop ;
: sieve ( -- n ) clear 0 8000 2 do flags i + c@ if 1+ i strike then loop ;
: work ( -- ) 0 10 0 do drop sieve loop .n ;
: main ['] work act:go on-action ;
""", limits=BIG, script=GO)

case("vm-float", "float arithmetic: a damped recurrence, no transcendentals", """
: work ( -- ) 0e 1e 200000 0 do fswap 0.999e f* fover 0.001e f* f+ fswap 1.0000001e f* loop f+ .f ;
: main ['] work act:go on-action ;
""", limits=BIG, script=GO)

case("vm-trig", "fsin and fcos: fdlibm in C++, StrictMath in Java", """
: work ( -- ) 0e 100000 0 do i s>f 0.001e f* fdup fsin fswap fcos f* f+ loop .f ;
: main ['] work act:go on-action ;
""", limits=BIG, script=GO)

# ── The host ────────────────────────────────────────────────────────────

case("host-timers", "16 timers every 10 ms for 2 s: per-callback overhead (3200 callbacks)", """
variable hits
: hit ( -- ) 1 hits +! ;
: report ( -- ) hits @ .n ;
: main 16 0 do ['] hit 10 every drop loop ['] report act:stop on-action ;
""", script="run 2000\naction tap://t/stop\ntick\n")

case("host-strings", "n>str, s+ and s-len, 100 a callback for 100 callbacks: string handles", """
variable total
: work ( -- ) 0 100 0 do i n>str s" , " s+ s-len + loop total +! ;
: report ( -- ) total @ .n ;
: main ['] work 10 every drop ['] report act:stop on-action ;
""", script="run 1000\naction tap://t/stop\ntick\n")

case("host-frames", "a frame of 2 fields and 8 list rows every 10 ms, 100 frames: the commit path", """
variable k
: frame ( -- )
  1 k +!  k @ dup #n n>field  s>f 0.5e f* #f f>field
  8 0 do k @ i + s>f i #items.v f>item loop  8 #items list-n!
  commit ;
: main ['] frame 10 every drop ;
""", script="run 1000\n")

case("host-json", "json-parse and four path lookups, 50 a callback for 40 callbacks: web.json", """
\ TapForth strings have no escapes, so the JSON text arrives as a canned HTTP response.
variable body  variable total
: walk ( -- n )
  body @ json-parse throw >r
  r@ s" vals" j@ throw j-len
  r@ s" vals" j@ throw 2 j-at throw j>n throw +
  r@ s" deep.a.b[2].c" j@ throw j>n throw +
  r@ s" name" j@ throw j>s throw s-len +
  r> drop ;
: work ( -- ) body @ if 0 50 0 do walk + loop total +! then ;
: got ( resp status -- ) drop resp-body keep body ! ;
: report ( -- ) total @ .n ;
: main GET s" https://api.example.com/doc" http throw ['] got swap send throw
  ['] work 10 every drop ['] report act:stop on-action ;
""", caps={"web.http": {"hosts": ["api.example.com"]}, "web.json": {}}, script="run 400\naction tap://t/stop\ntick\n",
     fixtures={"http": {"https://api.example.com/doc": {"status": 200, "body": json.dumps(
         {"name": "bench", "vals": [1.5, 2.5, 3.5, 4.5], "deep": {"a": {"b": [10, 20, {"c": 7}]}},
          "pad": "0123456789abcdef" * 8})}}})

case("host-kv", "200 kv@ a callback for 50 callbacks over 20 keys: storage.kv", """
variable total
: key ( i -- s ) n>str ;
: fill ( -- ) 20 0 do i 7 * n>str i key kv! drop loop ;
: work ( -- ) 0 200 0 do i 20 mod key kv@ throw s-len + loop total +! ;
: report ( -- ) total @ .n ;
: main fill ['] work 10 every drop ['] report act:stop on-action ;
""", caps={"storage.kv": {}}, script="run 500\naction tap://t/stop\ntick\n")

case("compute-fft", "a 1024-point FFT, 200 times: compute.fft in native code", """
create re 1024 floats allot  create im 1024 floats allot  create sig 1024 floats allot
: fill ( -- ) 1024 0 do i s>f 0.05e f* fsin sig i floats + f! loop ;
: once ( -- ) sig re 1024 vcopy  im 1024 0e vfill  re im 1024 fft drop ;
: work ( -- ) fill 200 0 do once loop re 1024 vrms .f ;
: main ['] work act:go on-action ;
""", caps={"compute.fft": {}, "compute.vec": {}}, limits=dict(BIG, data=16384), script=GO)


def big_source():
    # 300 words that each call the one before: the compiler, linker and dictionary.
    lines = [": w0 ( n -- n ) 1+ ;"]
    for k in range(1, 300):
        lines.append(f": w{k} ( n -- n ) dup 3 and if w{k - 1} else 2 * 1+ then 7 xor ;")
    lines.append(": main 0 w299 .n ;")
    return "\n".join(lines) + "\n"


case("load-compile", "compiling 300 words: load time; run time is negligible", big_source())


def write():
    if os.path.isdir(CASES):
        for name in os.listdir(CASES):
            d = os.path.join(CASES, name)
            if name not in cases and os.path.isdir(d):
                shutil.rmtree(d)
    for name, c in sorted(cases.items()):
        d = os.path.join(CASES, name)
        os.makedirs(d, exist_ok=True)
        tap = {"tap": name, "version": "1", "implements": "conform.thing@1", "doc": c["what"], "caps": c["caps"]}
        if c["limits"]:
            tap["limits"] = c["limits"]
        with open(os.path.join(d, "tap.json"), "w") as f:
            json.dump(tap, f, indent=1)
            f.write("\n")
        with open(os.path.join(d, "main.fs"), "w") as f:
            f.write(PRELUDE + c["src"].lstrip("\n"))
        for opt, fname in (("script", "script.txt"),):
            p = os.path.join(d, fname)
            if c[opt]:
                with open(p, "w") as f:
                    f.write(c[opt])
            elif os.path.exists(p):
                os.remove(p)
        p = os.path.join(d, "fixtures.json")
        if c["fixtures"]:
            with open(p, "w") as f:
                json.dump(c["fixtures"], f, indent=1)
                f.write("\n")
        elif os.path.exists(p):
            os.remove(p)
    print(f"{len(cases)} cases in {CASES}")


if __name__ == "__main__":
    write()
