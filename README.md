# kobento-tap

**Taps:** real-world data providers for [RemoteCompose](https://developer.android.com/jetpack/androidx/releases/compose-remote) documents, played by [Kobento](https://mcp.kobento.dev/). This is a proof of concept.

A **Tap** is a small, sandboxed program, written in **TapForth**, that reads part of the world (CPU, battery, network, a weather API...). It emits typed values for a **Shape**, a contract such as `sys.cpu@1`. A **Bento** binds a document's needs to Taps. A RemoteCompose document binds to Shapes, never to a vendor, through its named variables. Clicks in the document come back to the Taps as `tap://instance/action` host actions.

![dashboard](docs/dashboard.png)

```sh
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
cmake -S . -B build-core -G Ninja -DKOBENTO_TAP_PLAYER=OFF && cmake --build build-core   # no player, no Skia
build/kobento-tap-player bentos/mac-dashboard/bento.json 1000 640
build/taprun bentos/mac-dashboard/bento.json --seconds 5          # tap lines on stdout
build/tapc lower bentos/mac-dashboard/rc.fs gauge-sweep pct=@cpu.load
```

It needs `../kobento-libs` (the player) and `../kobento-tools` (json2rc, to regenerate the document) next to this checkout.

A Tap asks for **services** (Web, Storage, Compute, Google, System) by capability group, and a host that doesn't provide one refuses to load the Tap. Every Tap runs under **Tap Limits**: fuel per callback and per second, memory, handles, timers, request rates, storage quotas, Google call rates and FFT size, each capped by the host. There are two implementations, C++ (`src/`) and Java (`java/`), and they are held to the same behaviour by a shared conformance suite (`conformance/`).

```sh
build-core/tapc conform conformance/cases/*      # C++: every case's trace must equal expected.txt
conformance/run.sh                               # C++ and Java
build/tap_rc_test .                              # a Tap driving a real RC document (rccore)
java/test.sh && java/rc-test.sh                  # Java: unit tests + conformance; the same Tap in androidx remote-core
bench/run.sh                                     # C++ against Java on the same work (bench/README.md)
```

| Doc | What |
|---|---|
| [docs/SERVICES.md](docs/SERVICES.md) | The five services, their groups and syscalls, and the bridge a host implements |
| [docs/TAP_LIMITS.md](docs/TAP_LIMITS.md) | Every limit, its default and host ceiling, and what happens at it |
| [docs/PARITY.md](docs/PARITY.md) | How C++ and Java are kept identical: the conformance suite and the rules it enforces |
| [docs/BUILT.md](docs/BUILT.md) | **What was built**, how it was verified, upstream bugs found, next steps |
| [docs/TAPFORTH_VM.md](docs/TAPFORTH_VM.md) | The VM: machine model, instruction set, compiler, lowering, images |
| [docs/taps-design.md](docs/taps-design.md) | The ecosystem design: Taps, Shapes, Bentos, wire format, binding |
| [docs/tapforth-syscalls.md](docs/tapforth-syscalls.md) | The syscall ABI and the platform APIs it asks for (with errata from the build) |

A minimal Tap (`taps/mac-memory/main.fs`):

```forth
\ implements sys.memory@1.   caps: system.mem
: poll ( -- )
  mem-used  fdup #used f>field   u:bytes st:short fmt-unit #used_text  s>field
  mem-total fdup #total f>field  u:bytes st:short fmt-unit #total_text s>field
  commit ;
: main ( -- )  poll  ['] poll cfg:interval every drop ;
```

Not affiliated with or endorsed by Google. No LICENSE file yet; Apache-2.0 would match the rest of Kobento.
