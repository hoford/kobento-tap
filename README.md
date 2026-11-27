# kobento-tap

**Taps:** real-world data providers for [RemoteCompose](https://developer.android.com/jetpack/androidx/releases/compose-remote) documents, played by [Kobento](https://mcp.kobento.dev/). This is a proof of concept.

A **Tap** is a small, sandboxed program, written in **TapForth**, that reads part of the world (CPU, battery, network, a weather API...). It emits typed values for a **Shape**, a contract such as `sys.cpu@1`. A **Bento** binds a document's needs to Taps. A RemoteCompose document binds to Shapes, never to a vendor, through its named variables. Clicks in the document come back to the Taps as `tap://instance/action` host actions.

![dashboard](docs/dashboard.png)

```sh
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
build/kobento-tap-player bentos/mac-dashboard/bento.json 1000 640
build/taprun bentos/mac-dashboard/bento.json --seconds 5          # tap lines on stdout
build/tapc lower bentos/mac-dashboard/rc.fs gauge-sweep pct=@cpu.load
```

It needs `../kobento-libs` (the player) and `../kobento-tools` (json2rc, to regenerate the document) next to this checkout.

| Doc | What |
|---|---|
| [docs/BUILT.md](docs/BUILT.md) | **What was built**, how it was verified, upstream bugs found, next steps |
| [docs/TAPFORTH_VM.md](docs/TAPFORTH_VM.md) | The VM: machine model, instruction set, compiler, lowering, images |
| [docs/taps-design.md](docs/taps-design.md) | The ecosystem design: Taps, Shapes, Bentos, wire format, binding |
| [docs/tapforth-syscalls.md](docs/tapforth-syscalls.md) | The syscall ABI and the platform APIs it asks for (with errata from the build) |

A minimal Tap (`taps/mac-memory/main.fs`):

```forth
\ implements sys.memory@1.   caps: mem
: poll ( -- )
  mem-used  fdup #used f>field   u:bytes st:short fmt-unit #used_text  s>field
  mem-total fdup #total f>field  u:bytes st:short fmt-unit #total_text s>field
  commit ;
: main ( -- )  poll  ['] poll cfg:interval every drop ;
```

Not affiliated with or endorsed by Google. No LICENSE file yet; Apache-2.0 would match the rest of Kobento.
