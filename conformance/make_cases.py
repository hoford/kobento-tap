#!/usr/bin/env python3
"""Writes the conformance cases (conformance/cases/<name>/) from the table below.

Each case is a Tap (tap.json + main.fs), optionally a script, fixtures and its own Shape. The
C++ runner (`tapc conform`) and the Java runner (`Conform`) must both print the case's
expected.txt. After changing a case: run this, then `tapc conform --bless` on it, READ the new
expected.txt (a blessed trace is only as good as the review), then check the Java side.

    python3 conformance/make_cases.py
"""
import json
import os
import shutil

HERE = os.path.dirname(os.path.abspath(__file__))
CASES = os.path.join(HERE, "cases")

# Every main.fs starts with these: print words that log through the host, so the trace shows
# them as "log t 1 <text>".
PRELUDE = """\\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
"""

cases = {}


def case(name, src, caps=None, limits=None, script=None, fixtures=None, shape=None, files=None, prelude=True, extra=None):
    cases[name] = dict(src=src, caps=caps or {}, limits=limits, script=script, fixtures=fixtures,
                       shape=shape, files=files or {}, prelude=prelude, extra=extra or {})


# ── VM ──────────────────────────────────────────────────────────────────

case("vm-arith", """
: main
  2 3 + 4 * .n   7 2 mod .n   -7 2 mod .n   -7 2 / .n   7 -2 / .n
  -7 abs 3 max .n   -7 3 min .n   0x10 $10 + .n   $FFFFFFFF .n   4294967295 .n
  2147483647 1+ .n   -2147483648 -1 / .n   -2147483648 -1 mod .n   -2147483648 negate .n
  1 31 lshift .n   -1 1 rshift .n   1 32 lshift .n   5 -1 lshift .n   -8 2 rshift .n
  6 3 and .n   6 3 or .n   6 3 xor .n   0 invert .n   5 negate .n   -2147483648 abs .n
  3 4 < .n   3 4 > .n   4 4 <= .n   4 4 >= .n   3 4 = .n   3 4 <> .n
  0 0= .n   -1 0< .n   1 0> .n   0 0> .n
  3 1- .n   3 1+ .n   3 cells .n   65536 65536 * .n   100000 100000 * .n ;
""")

case("vm-stack", """
: main
  1 2 3 rot .n .n .n   1 2 3 -rot .n .n .n   1 2 nip .n   1 2 tuck .n .n .n
  10 20 30 2 pick .n drop drop drop   5 6 2dup .n .n .n .n   7 8 2drop depth .n
  0 ?dup .n   9 ?dup .n .n   11 >r r@ .n r> .n   depth .n
  1 2 3 depth .n drop drop drop ;
""")

case("vm-control", """
: sign ( n -- s ) dup 0< if drop -1 else 0> if 1 else 0 then then ;
: count-up ( -- ) 0 begin 1+ dup 5 = until .n ;
: while-loop ( -- ) 0 begin dup 3 < while 1+ repeat .n ;
: sum10 ( -- ) 0 10 0 do i + loop .n ;
: down ( -- ) 0 0 10 do i + -2 +loop .n ;
: nested ( -- ) 0 3 0 do 2 0 do i j 10 * + + loop loop .n ;
: first-big ( -- ) 100 0 do i 7 > if i .n unloop exit then loop 999 .n ;
: fact ( n -- n! ) dup 1 > if dup 1- recurse * then ;
: twice ( n xt -- n' ) dup >r execute r> execute ;
: bump ( n -- n+1 ) 1+ ;

: plus-cross ( -- ) 0 -3 3 do i + -1 +loop .n ;
: main
  -5 sign .n  0 sign .n  7 sign .n
  count-up while-loop sum10 down nested first-big
  5 fact .n  12 fact .n
  1 ['] bump twice .n
  plus-cross ;
""")

case("vm-float", """
: main
  1.5e 2e f* .f   10 s>f 4e f/ .f   1e 3e f/ .f   0.1e 0.2e f+ .f
  2e 3e f< .n   2e 2e f= .n   2e 3e f<> .n   3e 2e f> .n   2e 2e f<= .n   2e 2e f>= .n   0e f0= .n
  5e 0e 1e fclamp .f   -1 1e 2e fifelse .f   0 1e 2e fifelse .f
  2.5e fround .f   -2.5e fround .f   0.5e fround .f   1.49999e fround .f   -0.4e fround .f
  2.7e ffloor .f   -2.2e ffloor .f   7.5e 2e fmod .f   -7.5e 2e fmod .f
  2e 10e f** .f   2e 0.5e f** .f   1e 1e fatan2 .f   -1e -1e fatan2 .f
  2e fsqrt .f   1e fsin .f   1e fcos .f   1e ftan .f   100e fsin .f   0.5e fcos .f
  3e fnegate .f   -3e fabs .f   1e 2e fmin .f   1e 2e fmax .f
  0e 0e f/ fdup .f   1e fmin .f   0e 0e f/ 1e fmax .f
  1e 0e f/ .f   -1e 0e f/ .f   -1e fsqrt .f
  1e10 f>s .n   -1e10 f>s .n   0e 0e f/ f>s .n   2.9e f>s .n   -2.9e f>s .n
  1e 2e 3e frot .f .f .f   1e 2e fover .f .f .f   1e 2e fnip .f   fdepth .n
  16777217 s>f f>s .n   123456789 s>f .f ;
""")

case("vm-memory", """
variable x  fvariable fx  42 constant k  2.5e fconstant fk
create tbl 10 , 20 , 30 ,
create buf 8 allot
create ftbl 1.5e f, 2.5e f,
: main
  7 x !  x @ .n   5 x +!  x @ .n   k .n   fk .f
  tbl 2 cells + @ .n   tbl @ .n
  65 buf c!  66 buf 1+ c!  buf c@ .n  buf 1+ c@ .n  300 buf c!  buf c@ .n
  3.25e fx f!  fx f@ .f   ftbl 4 + f@ .f
  here .n ;
""")

case("vm-numbers", """
: main
  1e .f   1.5 .f   -2.5e-3 .f   100e .f   .5 .f   1. .f   1e+ .f   +3 .n   -0 .n   +1.5e2 .f
  0x7fffffff .n   0X10 .n   $ff .n   $DEADBEEF .n   4294967296 .n   99999999999 .n
  1e40 .f   1e-50 .f   3.4028235e38 .f   1.17549435e-38 .f   16777217e0 .f   0.1 .f ;
""")

case("vm-faults", """
: div0 1 0 / ;
: mod0 1 0 mod ;
: addr 99999999 @ ;
: neg-addr -4 @ ;
: under drop ;
: rstack r> ;
: rfetch r@ ;
: badxt 12345 execute ;
: thr -5 throw ;
: thr0 0 throw 7 ;
: funder fdrop ;
: loopless i ;
: ok 7 ;
: storeout 1 16384 ! ;
: cout 1 16384 c! ;
: pickfar 1 5 pick ;
: main
  ['] div0 catch .n   ['] mod0 catch .n   ['] addr catch .n   ['] neg-addr catch .n
  ['] under catch .n   ['] rstack catch .n   ['] rfetch catch .n   ['] badxt catch .n
  ['] thr catch .n   ['] thr0 catch .n .n   ['] funder catch .n   ['] loopless catch .n
  ['] ok catch .n .n   ['] storeout catch .n   ['] cout catch .n   ['] pickfar catch .n
  depth .n ;
""")

case("vm-overflow", """
: deep ( n -- ) dup 0> if 1- recurse then ;
: push-many 0 begin 1+ dup again ;
: fpush-many begin 1e again ;
: main
  10 ['] deep catch .n drop
  500 ['] deep catch .n
  ['] push-many catch .n
  ['] fpush-many catch .n
  depth .n fdepth .n ;
""", limits={"dstack": 16, "rstack": 16, "fstack": 4})

case("vm-fuel", """
: spin begin again ;
: tick ( -- ) s" tick" .s spin ;
: main ['] tick 100 every drop ['] spin catch .n ;
""", limits={"fuel": 500}, script="run 1000\n")

case("vm-uncaught", """
: main 1 0 / ;
""")

case("rc-lower", """
rc: pct-of ( F: used total -- pct ) f/ 100e f* ;
rc: sweep ( F: pct -- deg ) 0e 100e fclamp 2.7e f* ;
rc: both ( F: u t -- deg ) pct-of sweep ;
rc: shape ( F: a b -- c ) fover fover f* frot frot fswap f- fabs fsqrt fmax fnegate ;
rc: trig ( F: x -- y ) fdup fsin fswap fcos fatan2 0.5 f** ffloor fround fmin ;
2.5e fconstant two5
rc: uses-const ( F: x -- y ) two5 f* ;
: main 3e 4e pct-of .f  80e sweep .f  1e 4e both .f  2e 3e shape .f  0.7e uses-const .f ;
""", script="tick\nlower pct-of used=@mem.used total=@mem.total\nlower both u=@a t=@b\nlower shape\nlower trig x=@t\nlower uses-const\nlower nosuch\nimage\n")

case("ce-unknown-word", ": main nosuchword ;\n")
case("ce-unbalanced", ": main 1 if 2 ;\n")
case("ce-then", ": main then ;\n")
case("ce-compile-only", "if\n: main ;\n")
case("ce-rc-impure", "rc: p ( F: a -- b ) 1 + ;\n: main ;\n")
case("ce-rc-comment", "rc: p 2e f* ;\n: main ;\n")
case("ce-no-main", ": other ;\n")
case("ce-missing-quote", ': main s" unterminated ;\n')
case("ce-tick-nonword", "variable v\n: main ['] v drop ;\n")
case("ce-recurse-name", ": main main ;\n")
case("ce-toplevel-fault", "1 0 /\n: main ;\n")
case("ce-code-full", ": a 1 2 3 4 5 6 7 8 9 10 + + + + + + + + + ;\n: main a a a a a a ;\n", limits={"code": 40})
case("ce-data-full", "create big 100 allot\n: main ;\n", limits={"data": 64})

# ── core and str ────────────────────────────────────────────────────────

case("str-basic", """
: main
  s" foo" s" bar" s+ .s   s" héllo" s-len .n   s" a" s" a" s= .n   s" a" s" b" s= .n
  s" héllo wörld" 4 s-trunc .s   s" abc" 5 s-trunc .s   s" abc" 0 s-trunc .s   s" abc" 3 s-trunc .s
  -42 n>str .s   0 n>str .s   -2147483648 n>str .s
  0.125e 2 f>str .s   2.675e 2 f>str .s   2.5e 0 f>str .s   3.5e 0 f>str .s   -0.3e 0 f>str .s
  1e 9 f>str .s   1e 20 f>str .s   123456.789e 3 f>str .s   -1e-9 3 f>str .s
  s"   -42abc" str>n .n .n   s" abc" str>n .n .n   s" 99999999999" str>n .n .n   s" -99999999999" str>n .n .n
  s" +7" str>n .n .n   s" - 7" str>n .n .n
  s"  2.5e3x" str>f .n .f   s" .5" str>f .n .f   s" e5" str>f .n .f   s" 1e" str>f .n .f   s" -1.5e-2" str>f .n .f
  s" 1e999" str>f .n .f   s" 3." str>f .n .f ;
""")

case("fmt-unit", """
: u ( unit -- ) ( F: r -- ) fdup fdup dup st:short fmt-unit .s  dup st:long fmt-unit .s  st:value fmt-unit .s ;
: each ( F: r -- ) 10 0 do fdup i u loop fdrop ;
: main  42.5e each  0e each  -3.7e each  1234567e each  9.99e each  0.004e each
  95e u:mins st:short fmt-unit .s  -1e u:mins st:short fmt-unit .s
  100000e u:s st:short fmt-unit .s  -0.4e u:degC st:short fmt-unit .s ;
""")

case("fmt-imperial", """
: main 20e u:degC st:long fmt-unit .s  100e u:kmh st:short fmt-unit .s  -40e u:degC st:short fmt-unit .s ;
""", fixtures={"imperial": 1})

case("fmt-time", """
: t ( epoch -- ) dup t:hm fmt-time .s dup t:hms fmt-time .s dup t:date fmt-time .s
  dup t:dow fmt-time .s dup t:rel fmt-time .s 9 fmt-time .s ;
: main
  epoch t   epoch 3725 + t   epoch 90000 - t   0 t   951782400 t   -86400 t
  59 fmt-dur .s  3600 fmt-dur .s  90061 fmt-dur .s  -1 fmt-dur .s  tz .n ;
""", fixtures={"clock": {"epoch": 1767225600 + 13 * 3600 + 5 * 60 + 9, "tz": 3600}})

case("time-rand", """
: later ( -- ) ms .n epoch .n rand .n ;
: main ms .n epoch .n tz .n rand .n rand .n rand .n ['] later 1500 after drop ;
""", fixtures={"seed": 1}, script="run 2000\n")

# ── scheduling, actions, frames ─────────────────────────────────────────

case("timers", """
variable n  variable tid
: fire ( -- ) ms .n  n @ 1+ dup n !  3 = if tid @ cancel s" cancelled" .s then ;
: once ( -- ) s" once" .s ms .n ;
: main ['] fire 100 every tid !  ['] once 250 after drop ;
""", script="run 1000\n")

case("timer-limits", """
: tick ms .n ;
: main ['] tick 1 every drop  ['] tick 1000 every drop  ['] tick 1000 every drop ;
""", limits={"timers": 2, "minIntervalMs": 50}, script="run 200\n")

case("str-line", """
: show ( s n -- ) s-line dup s-len .n .s ;
: main
  s" Title\nsecond line\r\n\nlast" dup 0 show  dup 1 show  dup 2 show  dup 3 show  dup 4 show  -1 show
  s" one" dup 0 show 1 show  s" " 0 show  s" a\n" 1 show ;
""")

case("actions-decoded", """
: go ( -- ) s" text" arg-s .n .s  s" a&b" arg-s .n .s  s" pct" arg-s .n .s  s" bad" arg-s .n .s  s" plain" arg-s .n .s ;
: main ['] go act:go on-action ;
""", script="action tap://t/go?text=h%C3%A9llo+world%21&a%26b=1%3D2&pct=50%25&bad=%zz%4&plain=x\ntick\n")

case("actions", """
: go ( -- ) s" go" .s  s" by" arg-n .n .n  s" name" arg-s .n .s  s" none" arg-n .n .n ;
: stop ( -- ) s" stop" .s ;
: main ['] go act:go on-action  ['] stop act:stop on-action ;
""", script="action tap://t/go?by=5&name=ada\naction tap://t/stop\naction tap://t/a\naction tap://nobody/go\naction tap://t/go\ntick\n")

case("visible-error", """
: vis ( flag -- ) s" visible" .s .n ;
: err ( ior -- ) s" on-error" .s .n ;
: bad ( -- ) 1 0 / ;
: main ['] vis on-visible ['] err on-error ['] bad act:go on-action ;
""", script="visible 0\nvisible 0\nvisible 1\naction tap://t/go\ntick\n")

case("frames", """
: show ( -- )
  2.5e #f f>field  7 #n n>field  s" hi" #s s>field
  1.5e 0 #items.v f>item  s" a" 0 #items.t s>item  2 #items list-n!
  \ numbers into string fields convert at run time (a literal field id is checked when compiling)
  3.75e #out 0 + f>field  42 1 #items.t 0 + n>item  9 #f 0 + n>field
  commit ;
: again ( -- ) show ;
: broken ( -- ) s" stale-data" err! commit ;
: main show ['] again act:go on-action ['] broken act:stop on-action ;
""", script="action tap://t/go\ntick\nadvance 1000\naction tap://t/go\ntick\naction tap://t/stop\ntick\n")

case("frames-maxhz", """
variable k
: emit ( -- ) k @ 1+ dup k ! #n n>field commit ;
: main emit ['] emit 50 every drop ;
""", shape={"shape": "conform.thing", "version": 1, "max_hz": 4,
            "fields": {"n": "int"}, "actions": ["go"]}, script="run 1000\n")

case("frames-errors", """
: over-cap ( -- ) 1e 8 #items.v f>item ;
: count-over ( -- ) 9 #items list-n! ;
: bad-fid ( -- ) 1e 77 0 + f>field ;
: item-as-field ( -- ) 1e #items.v 0 + f>field ;
: str-into-num ( -- ) s" x" #f 0 + s>field ;
: main ['] over-cap catch .n ['] count-over catch .n ['] bad-fid catch .n ['] item-as-field catch .n ['] str-into-num catch .n ;
""")

case("config", """
: main cfg:place .s cfg:zone .s cfg:lat .f cfg:n .n u:pct .n st:long .n t:dow .n GET .n POST .n l:warn .n sort:mem .n
  act:b .n #items .n #items.cap .n #items.t .n #out .n ;
""", extra={"config": {"place": {"type": "string", "default": "London"}, "zone": {"type": "string", "default": "Europe"},
                       "lat": {"type": "float", "default": 51.5072}, "n": {"type": "int", "default": 600000}}})

case("ce-shape-type", ': main s" oops" #f s>field ;\n')
case("ce-shape-item", ": main 1e #f f>item ;\n")

case("handles", """
variable kept  variable loose  variable rel
: use ( -- ) kept @ .s  loose @ ['] .s catch .n drop  rel @ ['] .s catch .n drop ;
: main
  s" kept" keep kept !  s" loose" loose !  s" released" keep dup rel ! release
  ['] use act:go on-action
  s" now" .s ;
""", script="action tap://t/go\ntick\n")

# ── capabilities and services ───────────────────────────────────────────

case("caps-denied", ': main GET s" https://example.com/" http 2drop ;\n')
case("caps-unknown-group", ": main ;\n", caps={"bogus.thing": {}})
case("caps-service-missing", ": main ;\n", caps={"google.chat": {}}, fixtures={"services": ["web", "storage", "compute", "system"]})
case("caps-group-missing", ": main ;\n", caps={"system.wifi": {}},
     fixtures={"system": {"provides": ["system.cpu"]}})
case("caps-legacy", """
: got ( resp status -- ) .n resp-json .n s" a" j@ .n j>n .n .n ;
: main GET s" https://api.example.com/x" http .n ['] got swap send .n ;
""", caps={"net.http": {"hosts": ["api.example.com"]}, "json": {}},
     fixtures={"http": {"https://api.example.com/x": {"status": 200, "body": "{\"a\": 41.6}"}}})

# ── limits ──────────────────────────────────────────────────────────────

case("limit-fuelpersec", """
: burn ( -- ) 0 100 0 do i + loop drop  ms .n ;
: main ['] burn 10 every drop ;
""", limits={"fuel": 5000, "fuelPerSec": 2500}, script="run 2100\n")

case("limit-fuel-ceiling", """
: spin begin again ;
: main ['] spin catch .n ;
""", limits={"fuel": 999999999, "data": 999999999, "timers": 1000, "minIntervalMs": 1},
     fixtures={"ceiling": {"fuel": 777, "timers": 3, "minIntervalMs": 25}}, script="limits\n")

case("limit-strbytes", """
: grow ( s -- s ) dup s+ ;
: main s" abcd" grow .s  s" abcd" grow grow .s  s" abcd" grow grow grow .s ;
""", limits={"strBytes": 16})

case("limit-heap", """
: main 0 begin 1+ s" 0123456789" keep drop dup .n again ;
""", limits={"heapBytes": 64})

case("limit-handles", """
: main 0 begin 1+ s" x" drop dup .n again ;
""", limits={"handles": 4})

case("limit-log", """
: more ( -- ) 10 0 do i 100 + .n loop ;
: main 10 0 do i .n loop ['] more 1500 after drop ;
""", limits={"logPerSec": 3}, script="run 2000\n")

case("limit-faults", """
: bad 1 0 / ;
: main ['] bad act:go on-action ;
""", limits={"faults": 3}, script="action tap://t/go\naction tap://t/go\naction tap://t/go\naction tap://t/go\naction tap://t/go\ntick\n")

# ── web ─────────────────────────────────────────────────────────────────

WEB_FX = {"http": {
    "https://api.example.com/ok": {"status": 200, "body": "{\"temp\": 18.25, \"name\": \"Paris\", \"list\": [1, 2, 3], \"deep\": {\"x\": [{\"y\": 5}]}}"},
    "https://api.example.com/500": {"status": 500, "body": "oops"},
    "https://api.example.com/bad": {"status": 200, "body": "{not json"},
    "https://api.example.com/down": {"error": "connection refused"},
    "https://api.example.com/big": {"status": 200, "body": "0123456789012345678901234567890123456789"},
}}

case("web-http", """
: got ( resp status -- )
  dup .n 200 <> if drop exit then
  dup resp-body .s
  resp-json throw >r
  r@ s" temp" j@ throw j>f throw .f
  r@ s" name" j@ throw j>s throw .s
  r@ s" list" j@ throw j-len .n
  r@ s" list" j@ throw 2 j-at throw j>n throw .n
  r@ s" deep.x[0].y" j@ throw j>n throw .n
  r@ s" nope" j@ .n .n
  r@ s" name" j@ throw j>f .n .f
  r@ s" temp" #f jf>field .n
  r> drop commit ;
: other ( resp status -- ) .n resp-json .n .n ;
: req ( url -- ) GET swap http throw ['] got swap send .n ;
: req2 ( url -- ) GET swap http throw ['] other swap send .n ;
: main
  s" https://api.example.com/ok" req
  s" https://api.example.com/500" req
  s" https://api.example.com/bad" req2
  s" https://api.example.com/down" req2
  GET s" https://evil.example.org/" http .n .n
  GET s" ftp://api.example.com/" http .n .n
  s" [10, [20, 30], true, null]" json-parse .n dup j-len .n 1 j-at .n j-len .n
  s" [1,2" json-parse .n .n ;
""", caps={"web.http": {"hosts": ["api.example.com"]}, "web.json": {}}, limits={"httpInflight": 8}, fixtures=WEB_FX,
     script="tick\ntick\n")

case("web-post", """
: got ( resp status -- ) .n drop ;
: main POST s" https://api.example.com/ok" http throw >r
  s" application/json" s" Content-Type" r@ req-header  s" {}" r@ req-body
  ['] got r> send .n ;
""", caps={"web.http": {"hosts": ["*.example.com"]}}, fixtures=WEB_FX, script="tick\n")

case("web-inflight", """
: got ( resp status -- ) s" got" .s .n drop ;
: one ( url -- ) GET swap http throw ['] got swap send .n ;
: main s" https://api.example.com/big" one  s" https://api.example.com/ok" one ;
""", caps={"web.http": {"hosts": ["api.example.com"]}},
     limits={"httpInflight": 1, "httpBytes": 20}, fixtures=WEB_FX, script="tick\ntick\n")

case("web-rate", """
: got ( resp status -- ) .n drop ;
: one ( -- ) GET s" https://api.example.com/ok" http throw ['] got swap send .n ;
: later ( -- ) s" a minute on" .s one one ;
: main one one one one ['] later 60000 after drop ;
""", caps={"web.http": {"hosts": ["api.example.com"]}},
     limits={"httpInflight": 8, "httpPerMin": 3}, fixtures=WEB_FX, script="tick\nadvance 59990\nadvance 10\ntick\n")

# ── storage ─────────────────────────────────────────────────────────────

case("storage-kv", """
: main
  s" one" s" k1" kv! .n   s" two" s" k2" kv! .n   s" uno" s" k1" kv! .n
  s" k1" kv@ .n .s   s" nope" kv@ .n .s   s" bad key!" kv@ .n .s   s" .hidden" kv@ .n drop
  2.5e s" f" kvf! .n   s" f" kvf@ .n .f   s" k2" kvf@ .n .f
  kv-count .n   0 kv-key .n .s   2 kv-key .n .s   9 kv-key .n .s
  s" k2" kv-del .n   s" k2" kv-del .n   kv-count .n ;
""", caps={"storage.kv": {}})

case("storage-quota", """
: main
  s" 0123456789" s" a" kv! .n   s" 0123456789" s" b" kv! .n   s" x" s" c" kv! .n
  s" 01234567890123456789" s" a" kv! .n   s" short" s" a" kv! .n   kv-count .n
  s" a" kv-del .n   s" a" kv-del .n   s" z" s" b" kv! .n ;
""", caps={"storage.kv": {}}, limits={"kvKeys": 2, "kvBytes": 24, "writesPerMin": 4})

case("storage-doc", """
: main s" shared value" s" note" doc! .n  s" mine" s" note" kv! .n ;
""", caps={"storage.doc": {}, "storage.kv": {}}, fixtures={"also": [{"instance": "u", "dir": "reader"}]},
     files={"reader/tap.json": {"tap": "reader", "version": "1", "implements": "conform.thing@1",
                                 "caps": {"storage.doc": {}, "storage.kv": {}}},
            "reader/main.fs": PRELUDE + ": main s\" note\" doc@ .n .s  s\" note\" kv@ .n .s  doc-count .n ;\n"})

case("storage-file", """
: main
  s" hello" s" a.txt" file! .n   s"  world" s" a.txt" file+ .n   s" a.txt" file@ .n .s
  s" x" s" b.txt" file! .n   s" 0123456789" s" a.txt" file! .n
  file-count .n   0 file-name .n .s   s" zz" file@ .n .s   s" a.txt" file-del .n   file-count .n
  s" ../etc" file@ .n drop ;
""", caps={"storage.file": {}}, limits={"files": 1, "fileBytes": 12})

case("storage-big-read", """
: main s" 0123456789" s" f" file! .n  s" 0123456789" s" f" file+ .n  s" f" file@ .n .s ;
""", caps={"storage.file": {}}, limits={"strBytes": 16})

# ── compute ─────────────────────────────────────────────────────────────

case("compute-vec", """
create a 8 floats allot  create b 8 floats allot
: fill ( -- ) 8 0 do i s>f 1.5e f* i 3 mod s>f f- a i floats + f! loop ;
: main fill
  a 8 vsum .f  a 8 vmean .f  a 8 vmin .f  a 8 vmax .f  a 8 vrms .f  a 8 vstd .f
  a 0 vmean .f  a 0 vmin .f
  a b 8 vcopy  b 8 2e vscale  b 8 vsum .f   b 3 9e vfill  b 8 vsum .f
  a a 4 + 4 vcopy  a 8 vsum .f ;
""", caps={"compute.vec": {}})

case("compute-vec-fault", """
create a 4 floats allot
: main a 9999 vsum ;
""", caps={"compute.vec": {}})

case("compute-fft", """
create re 16 floats allot  create im 16 floats allot  create mag 8 floats allot  create sig 16 floats allot
: clear ( -- ) re 16 0e vfill  im 16 0e vfill ;
: show ( addr n -- ) 0 do dup i floats + f@ .f loop drop ;
: main
  clear 1e re f!  re im 8 fft .n  re 8 show
  clear 8 0 do i s>f 0.7853981633974483e f* fsin re i floats + f! loop
  re sig 8 vcopy
  re im 8 fft .n  re 4 show  im 4 show
  re im 8 ifft .n  re 8 show
  sig mag 8 fft-mag .n  mag 4 show
  re im 6 fft .n  re im 16 fft .n  re im 1 fft .n ;
""", caps={"compute.fft": {}, "compute.vec": {}}, limits={"fftMax": 8})

# ── google ──────────────────────────────────────────────────────────────

GOOGLE_FX = {"google": {
    "account": "ada@example.com",
    "chat.spaces": {"json": [{"id": "spaces/A", "name": "Grace Hopper", "type": "DM", "last": "see you", "unread": 1},
                              {"id": "spaces/B", "name": "Team", "type": "SPACE", "last": "ok", "unread": 0}]},
    "chat.messages": {"json": [{"id": "m1", "text": "hello", "sender": "Grace Hopper", "mine": False, "time": 1767225600}]},
    "chat.send": {"json": {"id": "m2", "time": 1767225660}},
    "calendar.events": {"json": [{"id": "e1", "title": "Standup", "start": 1767258000, "end": 1767258900, "where": "Room 1"}]},
    "photos.album": {"json": [{"id": "p1", "url": "https://lh3.example/pw/a", "w": 4000, "h": 3000},
                              {"id": "p2", "url": "https://lh3.example/pw/b", "w": 3000, "h": 4000}]},
}}

case("google", """
: spaces ( j ior -- ) .n dup j-len .n  dup 0 j-at throw s" name" j@ throw j>s throw .s  1 j-at throw s" unread" j@ throw j>n throw .n ;
: msgs ( j ior -- ) .n 0 j-at throw s" text" j@ throw j>s throw .s ;
: sent ( j ior -- ) .n dup s" id" j@ throw j>s throw .s s" echo" j@ throw j>s throw .s ;
: events ( j ior -- ) .n 0 j-at throw s" title" j@ throw j>s throw .s ;
: main
  g-account .n .s
  ['] spaces gchat-spaces .n
  s" spaces/A" 10 ['] msgs gchat-messages .n
  s" On my way" s" spaces/A" ['] sent gchat-send .n
  epoch dup 86400 + ['] events gcal-events .n ;
""", caps={"google.chat": {}, "google.calendar": {}, "web.json": {}}, fixtures=GOOGLE_FX,
     limits={"googleInflight": 8}, script="tick\n")

case("google-photos", """
: photos ( j ior -- ) .n dup j-len .n  dup 1 j-at throw s" url" j@ throw j>s throw .s  1 j-at throw s" h" j@ throw j>n throw .n ;
: main  s" https://photos.app.goo.gl/x" ['] photos gphotos-album .n ;
""", caps={"google.photos": {}, "web.json": {}}, fixtures=GOOGLE_FX, script="tick\n")

case("google-limits", """
: done ( j ior -- ) .n drop ;
: main 5 0 do ['] done gchat-spaces .n loop ;
""", caps={"google.chat": {}, "web.json": {}}, fixtures=GOOGLE_FX, limits={"googleInflight": 8, "googlePerMin": 3},
     script="tick\n")

case("google-signedout", """
: done ( j ior -- ) .n .n ;
: main g-account .n .s ['] done gchat-spaces .n ;
""", caps={"google.chat": {}}, fixtures={"google": {"account": ""}}, script="tick\n")

case("google-nocal", ": main ;\n", caps={"google.calendar": {}},
     fixtures={"google": {"account": "a@b.c", "provides": ["google.chat"]}})

# ── system ──────────────────────────────────────────────────────────────

SYS_FX = {"system": {
    "text": {"dev.host": "bench", "dev.os": "TestOS 1.0", "dev.model": "Model9", "dev.chip": "Chip X",
             "net.ip": "10.0.0.7", "net.if": "en0", "wifi.ssid": "Lab"},
    "number": {"uptime": 93784, "loadavg": 1.25, "thermal": 1, "mem.total": 17179869184, "mem.used": 8589934592,
               "swap.used": 1048576, "batt.pct": 81, "batt.charging": 1, "on.ac": 1, "batt.mins": 0,
               "disk.total": 494384795648, "disk.free": 123456789012, "wifi.rssi": -58, "wifi.on": 1},
    "cpu": [[[100, 1000], [200, 1000]], [[150, 1100], [300, 1100]], [[150, 1200], [400, 1200]]],
    "net": [[5000000000, 1000], [5000004096, 1512], [4000000000, 2000]],
    "procs": [[{"name": "a", "cpuSec": 10, "mem": 300, "pid": 5}, {"name": "b", "cpuSec": 20, "mem": 100, "pid": 3},
               {"name": "c", "cpuSec": 5, "mem": 300, "pid": 9}],
              [{"name": "a", "cpuSec": 11, "mem": 300, "pid": 5}, {"name": "b", "cpuSec": 20.5, "mem": 100, "pid": 3},
               {"name": "c", "cpuSec": 6, "mem": 300, "pid": 9}, {"name": "d", "cpuSec": 1, "mem": 50, "pid": 1}]],
    "wall": [100, 102],
}}

case("system", """
: rows ( n -- ) 0 do i proc-name .s i proc-cpu .f i proc-mem .f loop ;
: core5 ( -- ) 5 cpu-core fdrop ;
: main
  dev-host .s dev-os .s dev-model .s dev-chip .s uptime .n loadavg .f thermal .n
  cpu-sample .n cpu-load .f 0 cpu-core .f
  cpu-sample .n cpu-load .f 0 cpu-core .f 1 cpu-core .f
  cpu-sample .n cpu-load .f 1 cpu-core .f  ['] core5 catch .n
  mem-total .f mem-used .f swap-used .f
  batt-pct .n batt-charging .n on-ac .n batt-mins .n
  disk-total .f disk-free .f
  net-ip .s net-if .s net-delta .f .f net-delta .f .f net-delta .f .f
  wifi-rssi .n wifi-ssid .s wifi-on .n
  3 sort:mem proc-top .n 3 rows
  10 sort:cpu proc-top .n 4 rows ;
""", caps={g: {} for g in ["system.dev", "system.cpu", "system.mem", "system.power", "system.disk",
                           "system.net", "system.wifi", "system.proc"]}, fixtures=SYS_FX)

case("system-unknown", """
: main batt-pct .n batt-mins .n wifi-rssi .n mem-total .f dev-host s-len .n ;
""", caps={"system.power": {}, "system.wifi": {}, "system.mem": {}, "system.dev": {}}, fixtures={"system": {}})


case("system-loc", """
: main loc-ok .n loc-lat .f loc-lon .f loc-acc .f loc-age .n loc-place .s ;
""", caps={"system.loc": {}}, fixtures={"system": {
    "number": {"loc.lat": 51.5072, "loc.lon": -0.1276, "loc.acc": 35, "loc.age": 120},
    "text": {"loc.place": "London"}}})

case("system-loc-unknown", """
: main loc-ok .n loc-lat .f loc-lon .f loc-acc .f loc-age .n loc-place s-len .n ;
""", caps={"system.loc": {}}, fixtures={"system": {}})

# ── media.session ─────────────────────────────────────────────────────

MEDIA = {"media": {
    "text": {"media.app": "Music", "media.title": "Blue in Green", "media.artist": "Miles Davis",
             "media.album": "Kind of Blue", "media.art": "https://example.com/kob.jpg"},
    "number": {"media.state": 2, "media.pos": 61.5, "media.dur": 337}}}

case("media-session", """
: show ( -- ) med-state .n med-title .s med-pos .f ;
: main
  med-state .n med-app .s med-title .s med-artist .s med-album .s med-art .s med-pos .f med-dur .f ;
: go ( -- )   s" toggle" med-cmd .n show  s" next" med-cmd .n show  42.25e med-seek .n show
  -3e med-seek .n show  s" seek" med-cmd .n  s" bogus" med-cmd .n ;
: main  main ['] go act:go on-action ;
""", caps={"media.session": {}}, fixtures=MEDIA, script="action tap://t/go\ntick\n")

# Nothing playing: zeros and empty strings, and a control is E_NOTFOUND.
case("media-none", """
: main med-state .n med-title s-len .n med-pos .f med-dur .f s" play" med-cmd .n 5e med-seek .n ;
""", caps={"media.session": {}}, fixtures={"media": {}})

# A host without the service: the Tap does not load.
case("media-missing", """
: main med-state .n ;
""", caps={"media.session": {}}, fixtures={"services": ["web", "storage", "compute"]})

# ── Keyed families: notify, audio, sensor, speech, xr ────────────────

case("notify-feed", """
: row ( i -- ) dup notif-app .s dup notif-title .s dup notif-text .s notif-time .n ;
: main notif-count dup .n 0 do i row loop
  1 notif-dismiss .n 0 notif-open .n 5 notif-title s-len .n ;
""", caps={"notify.feed": {}}, fixtures={"notify": {
    "number": {"notif.count": 2, "notif.0.time": 1767225600, "notif.1.time": 1767225660},
    "text": {"notif.0.app": "Chat", "notif.0.title": "Ada", "notif.0.text": "Lunch?",
             "notif.1.app": "Calendar", "notif.1.title": "Standup", "notif.1.text": "in 5 min"},
    "fail": ["open"]}})

case("audio-volume", """
: main vol .n vol-muted .n 140 vol-set .n vol .n -5 vol-set .n vol .n
  -1 vol-mute .n vol-muted .n 0 vol-mute .n vol-muted .n ;
""", caps={"audio.volume": {}}, fixtures={"audio": {"number": {"vol.pct": 40, "vol.muted": 0}}})

case("audio-unknown", """
: main vol .n vol-muted .n ;
""", caps={"audio.volume": {}}, fixtures={"audio": {}})

case("sensor-env", """
: main light .f worn .n ;
""", caps={"sensor.env": {}}, fixtures={"sensor": {"number": {"light": 312.5, "worn": 1}}})

case("sensor-unknown", """
: main light .f worn .n ;
""", caps={"sensor.env": {}}, fixtures={"sensor": {}})

case("speech", """
: main s" Hello there" say .n hush .n heard-state .n listen .n heard .s heard-state .n ;
""", caps={"speech.say": {}, "speech.listen": {}}, fixtures={"speech": {
    "number": {"listen.state": 2}, "text": {"listen.text": "buy milk"}}})

# A host may give one group of a family and not the other.
case("speech-say-only", """
: main heard-state .n ;
""", caps={"speech.listen": {}}, fixtures={"speech": {"provides": ["speech.say"]}})

case("xr", """
: main head-yaw .f head-pitch .f head-roll .f
  0 hand-seen .n 1 hand-seen .n 1 hand-pinch .f 1 hand-pos .f .f .f 0 hand-pinch .f
  room-floor .f room-planes .n ;
""", caps={"xr.head": {}, "xr.hand": {}, "xr.room": {}}, fixtures={"xr": {"number": {
    "head.yaw": 12.5, "head.pitch": -30, "head.roll": 2.25, "hand.l.seen": 0, "hand.r.seen": 1,
    "hand.r.pinch": 0.75, "hand.r.x": 0.1, "hand.r.y": -0.2, "hand.r.z": 0.4,
    "room.floor": 1.62, "room.planes": 3}}})

def write():
    if os.path.isdir(CASES):
        for name in os.listdir(CASES):
            d = os.path.join(CASES, name)
            if name not in cases and os.path.isdir(d):
                shutil.rmtree(d)
    for name, c in sorted(cases.items()):
        d = os.path.join(CASES, name)
        os.makedirs(d, exist_ok=True)
        tap = {"tap": name, "version": "1", "implements": "conform.thing@1", "caps": c["caps"]}
        tap.update(c["extra"])
        # Traces log a lot: every case may log 10000 lines a second unless it tests that limit.
        tap["limits"] = dict({"logPerSec": 10000}, **(c["limits"] or {}))
        with open(os.path.join(d, "tap.json"), "w") as f:
            json.dump(tap, f, indent=1)
            f.write("\n")
        with open(os.path.join(d, "main.fs"), "w") as f:
            f.write((PRELUDE if c["prelude"] else "") + c["src"].lstrip("\n"))
        for opt, fname in (("script", "script.txt"),):
            p = os.path.join(d, fname)
            if c[opt]:
                with open(p, "w") as f:
                    f.write(c[opt])
            elif os.path.exists(p):
                os.remove(p)
        for opt, fname in (("fixtures", "fixtures.json"), ("shape", "shape.json")):
            p = os.path.join(d, fname)
            if c[opt]:
                with open(p, "w") as f:
                    json.dump(c[opt], f, indent=1, ensure_ascii=False)
                    f.write("\n")
            elif os.path.exists(p):
                os.remove(p)
        for rel, content in c["files"].items():
            p = os.path.join(d, rel)
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, "w") as f:
                if isinstance(content, str):
                    f.write(content)
                else:
                    json.dump(content, f, indent=1)
                    f.write("\n")
    print(f"{len(cases)} cases in {CASES}")


if __name__ == "__main__":
    write()
