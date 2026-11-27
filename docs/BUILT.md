# What was built: kobento-tap proof of concept

Date: 2026-11-13. Platform: macOS 26.5 on Apple silicon. Engine: kobento-libs (`rccore`, `rcskia`, `rcplayer`) and kobento-tools `json2rc`, both at their `main` as cloned that day.

This turns the design in [taps-design.md](taps-design.md) and [tapforth-syscalls.md](tapforth-syscalls.md) into running code. Real-world data providers ("Taps"), written in a sandboxed Forth (TapForth), feed a RemoteCompose document through named variables. The document is played by the Kobento C++ desktop player, and its clicks route back to the Taps. Nothing depends on Home Assistant or any hub: everything comes from the Mac's own system calls, plus one public HTTP API.

![The dashboard](dashboard.png)

*`kobento-tap-player bentos/mac-dashboard/bento.json`. Every value is a named variable written by a Tap. The memory bar, gauge sweep and sparkline heights are lowered `rc:` words that the player computes. "by memory" is the result of clicking the sort chip, which the document sent to the `top` Tap as `tap://top/sort`. Host and IP are pinned with `--pin` for the screenshot.*

## The pieces

```
kobento-tap/
  src/vm/          TapForth VM + compiler + lowering + .tapf images         (fresh, not zForth)
  src/host/        Tap host: Shapes, manifests, Bentos, handles, scheduler,
                   HTTP worker, sinks; syscall groups core/str/json/net.http
                   and the macOS system groups (sys_mac.mm)
  src/json/        a small JSON parser (Shapes, manifests, HTTP bodies)
  shapes/          8 Shapes: sys.device sys.cpu sys.memory power.battery
                   sys.disk net.link sys.procs weather.current
  taps/            8 Taps in TapForth: mac-device mac-cpu mac-memory mac-power
                   mac-disk mac-net mac-procs open-meteo
  bentos/mac-dashboard/
                   bento.json (needs → Taps), rc.fs (pure words for the doc),
                   make_dashboard.py → dashboard.json → json2rc → dashboard.rc
  player/          kobento-tap-player: rcplayer (Skia/Metal) + the Tap host
  tools/           tapc (check, build, disasm, lower, syscalls), taprun (headless)
  tests/           70 checks: VM, compiler, sandbox, lowering, images, host
```

### Data flow

```
 macOS (sysctl, mach, IOKit, CoreWLAN, libproc, getifaddrs)     api.open-meteo.com
        │  syscalls, granted per Tap by tap.json "caps"                 │ net.http + json
        ▼                                                               ▼
 ┌────────────── TapHost (one thread; HTTP on a worker) ─────────────────────────┐
 │  Tap = manifest + Shape + TapForth VM (fuel, arena, handles)                   │
 │  timers ─▶ callback ─▶ f>field / s>item … ─▶ commit ─▶ frame (+ _ok _err _ts)  │
 │  dedupe (only changed values) ─▶ Sink                                         │
 └────────────────────────────────────────────────────────────────────────────────┘
        │ RcSink                         │ LineSink              │ NetSink
        ▼                                ▼                       ▼
 rccore overrideFloat/Text/…       stdout tap lines        POST /named to a
 of the doc's NAMED_VARIABLEs      (name=value, @commit)   kobento-net display
        │
 dashboard.rc  ──click──▶ HostActionMetadata "tap://top/sort" ──▶ TapHost.action ──▶ Tap handler
```

## How to build and run

```sh
# next to kobento-libs, kobento-tools (and kobento-desktop if you want to reuse its Skia download)
cmake -S kobento-tap -B kobento-tap/build -G Ninja \
      -DFETCHCONTENT_SOURCE_DIR_SKIA=$PWD/kobento-desktop/build/_deps/skia-src   # optional
cmake --build kobento-tap/build
ctest --test-dir kobento-tap/build                 # 70 checks

cd kobento-tap
python3 bentos/mac-dashboard/make_dashboard.py     # regenerates dashboard.rc (needs node)
build/kobento-tap-player bentos/mac-dashboard/bento.json 1000 640
build/taprun bentos/mac-dashboard/bento.json --seconds 5              # tap lines on stdout
build/taprun bentos/mac-dashboard/bento.json --net 192.168.1.40:8937 # drive a kobento-net display
```

Toolchain used here:
- CMake 4 and Ninja from `pip install --user cmake ninja`;
- Node 22.20.0 LTS from nodejs.org (SHA-256 checked) for `json2rc`;
- Apple Command Line Tools clang 21.

## What works, and how it was verified

| Claim | Evidence |
|---|---|
| The VM is sandboxed: stack, address, div0, bad xt and fuel faults are contained | `tests/tap_tests.cpp` `testSandbox`. An infinite loop stops at the fuel limit, and the host publishes `s._err=fuel`. |
| Capabilities are enforced when a Tap links | Fixture `tests/fixtures/denied` uses `http` without `net.http`. It fails to compile: `'http' needs capability "net.http", which denied/tap.json does not grant`. |
| Shapes are type-checked when a Tap compiles | Fixture `badtype` writes a string into a float field and fails to compile. Writing outside a list's capacity traps with `E_RANGE`. |
| Pure words lower to RC expressions | `testLowering`, and `tapc lower`. The dashboard's memory %, gauge sweep, bar lengths and 30 sparkline columns are all lowered `rc:` words, evaluated in the player. |
| Images round-trip, and corrupt ones are refused | `testImageRoundTrip` |
| 8 Taps run together with no faults | `taprun … --seconds 10.5`: 47 callbacks, 0 faults (table below) |
| The document binds to the Shapes | The player checks every named variable under a bound instance against its Shape: `bind: 87 document variables bound to Taps, 0 problems` |
| Values reach the screen | Headless renders (`--screenshot`) at each step, and the Metal window. The final render is above. |
| Clicks reach Taps | `--click 548,473@6` in a headless run logs `action tap://top/sort`, and the list re-sorts by memory. `tap://wx/refresh` re-fetches the weather. |
| The same frames drive a kobento-net display | `taprun --net 127.0.0.1:18937` against `kobento-net/python/reference_receiver.py`: 12 of 12 `POST /named` returned 200 in 3 s. |
| Live HTTP + JSON | `open-meteo` fetches, parses, maps WMO codes and formats with host units. A malformed reply is caught with `catch` and becomes `_err=parse`, not a fault. |

Ten seconds of the dashboard Bento:

| instance | tap | callbacks | faults | bytecode (bytes) | VM instructions |
|---|---|---:|---:|---:|---:|
| dev | mac-device | 6 | 0 | 190 | 225 |
| cpu | mac-cpu | 11 | 0 | 235 | 7039 |
| mem | mac-memory | 6 | 0 | 120 | 174 |
| batt | mac-power | 3 | 0 | 205 | 135 |
| disk | mac-disk | 2 | 0 | 123 | 76 |
| net | mac-net | 11 | 0 | 273 | 821 |
| top | mac-procs | 6 | 0 | 281 | 941 |
| wx | open-meteo | 2 | 0 | 672 | 142 |

The whole PoC is about 4,400 lines: C++, Objective-C++, TapForth and Python. `libtapcore.a` is 0.8 MB. The player binary is 24 MB, almost all of it Skia.

## The syscalls that exist

`build/tapc syscalls` prints the live table. These are the groups (capabilities):

| Group | Granted | Syscalls |
|---|---|---|
| core | always | `f>field n>field s>field f>item n>item s>item list-n! commit err!`, `ms epoch tz rand`, `every after cancel`, `on-action arg-n arg-s on-visible on-error`, `log log-n log-f keep release` |
| str | always | `s+ s-len s= s-trunc n>str f>str str>n str>f`, `fmt-unit fmt-time fmt-dur` (host formatting, honouring `--imperial`) |
| json | manifest | `json-parse j@ j>f j>n j>s j-len j-at jf>field` |
| net.http | manifest + host allowlist | `http req-header req-body send resp-json resp-body` (async, libcurl on a worker thread, redirects off) |
| dev | manifest | `dev-host dev-os dev-model dev-chip uptime loadavg thermal` |
| cpu | manifest | `cpu-sample cpu-load cpu-core` (Mach `host_processor_info`, deltas per Tap) |
| mem | manifest | `mem-total mem-used swap-used` (`host_statistics64`: app + wired + compressed) |
| power | manifest | `batt-pct batt-charging on-ac batt-mins` (IOKit power sources) |
| disk | manifest | `disk-total disk-free` (the APFS Data volume, important-usage capacity) |
| net.if | manifest | `net-ip net-if net-delta` (`NET_RT_IFLIST2` 64-bit counters) |
| wifi | manifest | `wifi-rssi wifi-ssid wifi-on` (CoreWLAN; the SSID needs Location permission, so it's empty here and the Tap shows "Wi-Fi") |
| proc | manifest | `proc-top proc-name proc-cpu proc-mem` (`libproc`; only processes the user can inspect) |

## Choices made while building

1. **One host thread.** Taps never run concurrently. HTTP runs on a worker thread, and its completions come back as callbacks on the host thread. This is the MCU model, and it's why there are no locks in Tap code.
2. **Dedupe in the host.** A Tap may emit every field on every tick. Only changed values reach a sink, which matters for e-paper and kobento-net. Commits faster than a Shape's `max_hz` are held back and sent later, not dropped.
3. **A Tap reports its own health.** Every committed frame carries `_ok`, `_err` and `_ts`. A fault keeps the last good values and marks them stale. The dashboard shows `_err` in each card's title row, so a broken Tap shows its error in its own card without blanking the screen.
4. **Pull model in the player.** The player writes only names the document declares (`NAMED_VARIABLE`), as rcstage does on the MCU. Values for undeclared names (per-core loads, here) are cached, so a reloaded document gets them.
5. **Variable types come from the Shape.** `make_dashboard.py` declares each variable with its Shape's type, and the player re-checks the pairing when it loads (`bind:` line).
6. **A design fixture is a pinned value.** `--pin name=value` fixes a variable whatever the Taps send. It's how the screenshot hides the host name, and it's the same thing a designer needs to preview edge cases.

## Bugs and gaps found upstream

These are also recorded as P12–P14 in [tapforth-syscalls.md §12](tapforth-syscalls.md).

| # | Where | What | Status |
|---|---|---|---|
| P12 | rccore `RemoteContext::loadText` | Didn't bump `mLayoutEpoch` (floats and ints did), so a changed string wasn't re-measured and a longer value was clipped to the old width | **Fixed** in kobento-libs, branch `fix/tap-poc-findings`. The player's workaround is removed. |
| P13 | rccore `inflateLayout` | Click and touch containers were kept out of the data pass entirely, including the inline `DATA_TEXT` an action carries, so `HostActionMetadata` delivered `""` | **Fixed** on the same branch: the `DATA_TEXT` children of those containers are now loaded, as androidx's `EventHandlerModifierOperation.apply` does. The document workaround is removed. |
| P14 | androidx `RowLayout` / `ColumnLayout` (the reference) | Weighted children share out `selfWidth − fixed children` and `spacedBy` is added afterwards, so the row overflows by the total spacing. rccore copies this on purpose (`LayoutOperations.cpp`, "Java line ~517"). | **Not changed** in rccore, which would break parity with Java. Fix it upstream in androidx: subtract `spacedBy × (visible − 1)` from the space before distributing weights. The dashboard keeps its `spacer` gutters. |

The kobento-libs fixes come with a regression test, `tests/host_named_text_test.cpp`, and a json2rc-built fixture, `tests/fixtures/host_named_text.{json,rc}`:
- It fails three checks without the fixes (`metadata was ""`, no epoch bump, clipped text) and passes with them.
- All 9 kobento-libs test suites pass on the branch.
- The test drives the clock with `overrideFloat(ID_ANIMATION_TIME, t)`. A resized component eases to its new size (the layout animation), and the document's own clock is wall time.

The P1–P11 asks in [tapforth-syscalls.md §0](tapforth-syscalls.md) still stand. This build hit these, and worked around them:

| Ask | Status in this build |
|---|---|
| P1: batched setter | No engine batch API. Frames are applied in a loop with one repaint after. Since P12 is fixed, each changed string bumps the layout epoch, and one re-measure per frame still covers them all. |
| P2: named-variable change listener | Not used: input from the document goes only through actions. |
| P3: list a document's named variables | Done in the player by walking the ops, as rcstage does. It should be an engine API. |

## Known limits of the proof of concept

- **macOS only** for the system groups. The VM, host, core, str, json and net.http are portable C++17 plus libcurl. A Linux `sys_linux.cpp` (`/proc`, `sysfs`) or an ESP-IDF one would slot in beside `sys_mac.mm`.
- **Taps run from source.** `tapc build` writes `.tapf` images and `tapc disasm` reads them, but the host doesn't load images yet. It needs the `cfg:` constants turned back into syscalls first: the errata in tapforth-syscalls.md §12 explains why.
- **No signing** of images, no secrets, no `store`, `ble`, `hw`, `mqtt`, `ws` or `blob` groups. None of them was needed for a standalone Mac.
- **Floats are binary32.** Byte counters are kept 64-bit in the host (`net-delta`), and values over 2²⁴ lose precision in the VM. A 64-bit `d` cell pair (spec §2.1) is the general fix.
- **Lowering covers straight-line float code only:** no branches or loops yet.
- **No recording or replay ("tapes")** yet. Every input already goes through a syscall, so recording them is mechanical.
- **No `--pin`-style fixtures in kobento-net** or the MCU player yet. The player has them; the network path doesn't.

## Next steps, in order

1. Merge `fix/tap-poc-findings` (P12, P13) into kobento-libs, and raise P14 against androidx `RowLayout`/`ColumnLayout`.
2. Load and run `.tapf` images in the host: config as syscalls, plus the `SIG` section.
3. Record and replay tapes: `taprun --record` and `tapc test`, giving fixtures for designers and regression tests for Taps.
4. Put the host in kobento-mcu as an `rctap` component next to `rcstage`, starting with on-device `dev`, `power` and `wifi` from `device_state.cpp`. The Taps above port unchanged wherever the board implements their groups.
5. Add `GET /events` to kobento-net, so a display's clicks reach Taps running on a hub, which completes the loop for remote displays.
6. Add branches to lowering (`fifelse` → `ifElse`), then RC loops for list-shaped derived values.
