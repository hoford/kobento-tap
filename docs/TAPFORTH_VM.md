# TapForth VM

This is a fresh VM written for Taps, not a zForth fork. Source: [`src/vm/tapforth.h`](../src/vm/tapforth.h) and [`src/vm/tapforth.cpp`](../src/vm/tapforth.cpp) (about 1,200 lines of C++17).

Status: proof of concept, 2026-11-13. Built and tested on macOS (Apple silicon).

## Why not fork zForth

zForth is a good model: tiny, interactive, and I/O only through host syscalls. TapForth keeps those three ideas. Every other part of zForth had to change:

| Need | zForth | TapForth |
|---|---|---|
| Memory safety | One flat dictionary, and `@`/`!` can reach any of it, code included | Code is in a separate space the program can't address. Data is a bounds-checked byte arena. |
| Types | One cell type, chosen at build time (int *or* float) | 32-bit int cells **and** a separate binary32 float stack, so RC's FLOAT matches bit for bit |
| Host objects | Raw cells | Typed, generation-checked handles (strings, JSON, requests, responses) |
| Capabilities | Every syscall the host defines is reachable | Syscalls are imported by name and linked per Tap against its manifest. A syscall that wasn't granted can't link. |
| Fairness | Runs to completion | Fuel: an instruction budget for each callback |
| Distribution | Source text | A `.tapf` image with code, data, strings, an import table, word table and lowerable `rc:` words |
| Lowering | — | `rc:` words compile to RC expressions |

Rewriting these into zForth's single-dictionary design would have touched nearly every line. The new VM is about the same size as zForth plus these features.

## Machine model

```
 ┌──────────── per Tap ─────────────────────────────────────────────┐
 │ code (bytecode, read-only to the program)   isEntry bitmap       │
 │ data arena (bytes, bounds-checked)          here                 │
 │ data stack: int32 cells (256)    float stack: binary32 (64)      │
 │ return stack: uint32 (128) — return addresses, loop index/limit  │
 │ import slots → host syscalls (linked per Tap, capability-checked)│
 │ handle table (host side): strings, JSON nodes, requests, resps   │
 │ fuel: instructions left in this callback                         │
 └──────────────────────────────────────────────────────────────────┘
```

- **Cells** are 32-bit signed and wrap on overflow (two's complement, computed in unsigned arithmetic, so it isn't undefined behaviour in C++). Flags are `-1` and `0`.
- **Floats** sit on their own stack and are IEEE-754 binary32, the same as RC's `FLOAT`. That's what lets the lowering below be exact.
- **Addresses** are byte offsets into the data arena. `@ ! c@ c! f@ f! +!` check the bounds and trap with `E_ADDR` when out of range. The program can't read or write code.
- **Execution tokens** (xt) are code offsets. `execute`, `catch`, timers and handlers accept only offsets marked in `isEntry`, which are word starts. Jumping into the middle of an instruction is impossible.
- **Handles** are `type:8 | gen:8 | index:16`. A stale handle (freed, wrong generation) traps with `E_STALE`, and a handle of the wrong type traps with `E_TYPE`. Handles made during a callback are freed when it returns unless the Tap calls `keep`.

## Instruction set

Bytecode is token-threaded: a 1-byte opcode followed by 0, 2 or 4 operand bytes (little-endian).

| Group | Opcodes |
|---|---|
| Literals and flow | `lit i32`, `flit f32`, `slit u16` (string literal → handle), `call u32`, `ret`, `jmp u32`, `jz u32`, `sys u16` (import slot), `execute`, `catch`, `throw` |
| Stack | `dup drop swap over rot -rot nip tuck pick 2dup 2drop ?dup depth`, `>r r> r@` |
| Integer | `+ - * / mod negate abs min max and or xor invert lshift rshift = <> < > <= >= 0= 0< 0> 1+ 1-` |
| Memory | `@ ! c@ c! +! f@ f! cells here` |
| Loops | `(do)`, `(loop) u32`, `(+loop) u32`, `i j unloop` (ANS boundary-crossing rule for `+loop`) |
| Float stack | `fdup fdrop fswap fover frot fnip fdepth` |
| Float math | `f+ f- f* f/ fnegate fabs fmin fmax fsqrt fsin fcos ftan fatan2 f** fmod ffloor fround fclamp fifelse` |
| Float compare/convert | `f= f<> f< f> f<= f>= f0=`, `s>f f>s` |

`f>s` truncates and saturates, and NaN converts to 0. `/` and `mod` trap with `E_DIV0` on zero, and `INT_MIN -1 /` saturates instead of crashing the host.

### Faults

Every fault is a `Trap{code, message}`. The codes are the ABI iors from [tapforth-syscalls.md §4](tapforth-syscalls.md):

| Code | Cause |
|---|---|
| `E_FUEL` -10 | The instruction budget ran out. **Not catchable**: the host decides. |
| `E_STACK` -20, `E_RSTACK` -21, `E_FSTACK` -22 | Overflow or underflow, or `r>` without `>r` in this word |
| `E_ADDR` -23 | Data access outside the arena |
| `E_DIV0` -24 | |
| `E_XT` -26 | `execute` / `every` / `send` given a non-word |
| `E_BADOP` -25 | A corrupt instruction stream (only possible from a hand-edited image, and `Image::load` checks for it first) |

- `catch ( xt -- ior )` restores all three stack depths and pushes the code.
- `throw ( n -- )` raises `n` when it isn't zero, which makes the `ior` convention cheap: `j@ throw`.
- An uncaught fault in a callback goes to the host. The host:
  1. publishes `<instance>._ok=0` and `_err=<name>`, keeping the last good values;
  2. backs off that Tap's timers ×2 (up to ×8) on `E_FUEL`;
  3. calls the Tap's `on-error` handler if it has one;
  4. disables the Tap after 20 faults.

## Compiler

The outer interpreter is in C++, not in Forth. That is a deliberate change from classic Forth: the program can't redefine the compiler, so no immediate words are user-definable.

| Construct | Notes |
|---|---|
| `: name … ;` | Colon definition |
| `rc: name ( F: in… -- out ) … ;` | Pure, lowerable definition: checked as it compiles (below) |
| `variable`, `fvariable`, `create`, `allot`, `,`, `f,`, `constant`, `fconstant` | Run at top level |
| `if else then`, `begin until`, `begin again`, `begin while repeat`, `do loop`, `do +loop`, `exit`, `recurse` | Control-flow stack is checked: an unbalanced definition is a compile error with a line number |
| `' name`, `['] name` | xt of a colon word |
| `s" …"`, `jp" …"` | String literals (the second is a JSON path, same thing) |
| `\ …`, `( … )` | Comments. An `rc:` word's stack comment is parsed for its float input and output names. |
| Numbers | `42`, `-7`, `0x1F`, `$1F`; floats `1e`, `2.5e-3`, `100e`, and also plain `1.5` |

Top-level code runs as it is read, with fuel, so `6 7 * constant k` works.

**The host predefines constants for each Tap:**

| Constants | What they are |
|---|---|
| `#field`, `#list`, `#list.field`, `#list.cap` | Field ids from the bound Shape |
| `act:<name>` | Action ids |
| `cfg:<name>` | Typed config values (int, float or string) |
| `u:<unit>`, `st:<style>`, `t:<style>` | Formatting constants |
| `GET`, `POST` | HTTP methods |
| `l:<level>` | Log levels |

**Checks done while compiling:**
- **Syscalls link at compile time.** The first use of a syscall name allocates an import slot and asks the host to link it. If the Tap's manifest doesn't grant the syscall's capability group, compilation fails with, for example: `'http' needs capability "net.http", which denied/tap.json does not grant`.
- **Shape types are checked at compile time.** When a field syscall directly follows a field-id constant, as in `#temp f>field`, the host checks the field's type and list membership against the Shape. `s" x" #value s>field` into a float field fails to compile: `field 'value' is a number in test.thing@1`.

## Lowering (`rc:` → RemoteCompose expressions)

An `rc:` word may use only:
- float literals and float constants;
- the float stack words `fdup fdrop fswap fover frot fnip`;
- `f+ f- f* f/ fnegate fabs fmin fmax fsqrt fsin fcos ftan fatan2 f** ffloor fround fclamp`;
- other `rc:` words.

Integer words, variables, strings, syscalls, branches and loops are compile errors inside `rc:`. Each of these words has a direct RC expression equivalent.

`Compiler::lower` evaluates the word symbolically on a stack of expression strings. Inputs come from the stack comment, and the caller binds them:

```forth
rc: unit ( F: pct -- u )  0e 100e fclamp 100e f/ ;
rc: gauge-sweep ( F: pct -- deg )  unit 270e f* ;
```
```
$ tapc lower rc.fs gauge-sweep pct=@cpu.load
((min(max(@cpu.load, 0.0), 100.0) / 100.0) * 270.0)
```

The output is the json2rc expression syntax. `make_dashboard.py` writes it straight into the document, where the player re-evaluates it whenever `cpu.load` changes. The Tap sends one number and the gauge geometry is computed in the player.

The same word still runs in the VM. The test suite checks that the VM's result matches the value the lowered expression describes (`pct-of`: `3e 4e` → 75).

**Not lowered yet:**
- branches (`fifelse` exists in the VM; RC has `ifElse`);
- loops (RC's `VAR1`/`VAR2` loops);
- an automatic VM-vs-player bit-exactness sweep.

## Images (`.tapf`)

```
"TAPF" u16 abi_major u16 abi_minor
section* := u32 tag, u32 length, bytes
  CODE  code bytes + isEntry bitmap
  DATA  initialised data arena (0 .. here)
  STRS  string literals
  IMPT  imported syscall names, in slot order
  WRDS  word name → xt
  EXPT  rc: words (name, inputs, outputs, body tokens) for lowering
  SIG   reserved (ed25519 over the rest); not written yet
```

`Image::load` rejects an image that:
- has the wrong magic, an ABI it doesn't support, or a truncated section;
- contains an opcode outside the instruction set or an instruction whose operand runs past the end of code.

A loaded image is linked the same way as source: by import name, against the manifest's capabilities.

`tapc build` writes images and `tapc disasm` lists them. Running a Tap from an image instead of source is the next step (see [BUILT.md](BUILT.md)).

## Size and speed (this build)

| | |
|---|---|
| VM and compiler | 928 lines of C++ |
| Per-Tap state | code ≤ 64 KB, arena 16 KB, stacks (256 + 128) × 4 B + 64 × 4 B by default. Each is set in `budget` in `tap.json`. |
| Dashboard Taps | 120–672 bytes of bytecode each |
| Per callback | ≈ 640 VM instructions for the CPU sample (it shifts and emits a 30-entry history and 6 cores). 15–160 for the other Taps. |

At these sizes the VM's cost is noise next to the syscalls it makes. The same budget fits next to the renderer on an ESP32-S3 (the MCU column in [tapforth-syscalls.md §2.4](tapforth-syscalls.md)).
