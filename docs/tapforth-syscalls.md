# TapForth: VM model and syscall ABI

Companion to [taps-design.md](taps-design.md), expanding §6.3. Status: draft 0.1 (2026-11-13). This is a design only.

Part 0 asks for APIs that don't exist yet in RemoteCompose, kobento-net and kobento-mcu. Everything is still in development, so the ABI is designed for what *should* exist, not around today's gaps.

---

## 0. Platform APIs this design needs (things to add upstream)

| # | Where | Addition | Why |
|---|---|---|---|
| P1 | RC player (androidx `remote-player-core`, Kobento C++/TS engines) | **Batched named-variable setter:** `beginUpdate()`, `setNamed{Float,Int,Long,String,Color,Bool}(name, v)`, `commit()`. One invalidation per commit | Tap frames are applied atomically, with no half-updated repaint |
| P2 | RC player | **Named-variable observer:** `onNamedChanged(name, value)` fires when a *document* changes a named variable (`ValueChange` action, touch expression settle) | "Input" fields: the UI selects a stock, a tab or a date, and the Tap reacts |
| P3 | RC player | **Introspection:** `listNamedVariables() -> [(name, type, id)]` | The binder validates doc ↔ Shape before showing it |
| P4 | RC format | A **properties-header key** (next free after 32) carrying the Bento `needs` table (compact CBOR or UTF8 TOML) | Single-file documents describe themselves |
| P5 | RC format/player | **Wall-clock system variables:** `SYS_EPOCH` (seconds), `SYS_TZ_OFFSET`, `SYS_LOCALE_ID` | Every clock or agenda UI needs them, and they shouldn't cost a Tap |
| P6 | RC format/player | **Blob-by-hash bitmap reference:** a bitmap op whose source is a named string `blob:<sha256>`, which the player resolves from a cache | Album art and maps without re-sending the document |
| P7 | kobento-net v2 | `@commit` line semantics on `/named`; `GET /events` (long-poll, returns `tap://` action lines and input-field changes); `PUT /blob/<hash>`; pairing token header `X-Kobento-Token` | Return path, blobs, LAN auth |
| P8 | kobento-net v2 | `POST /taps` (install image), `GET /taps` (list/status), `GET /taps/<id>/log`, `DELETE /taps/<id>` | Ship on-device Taps without reflashing |
| P9 | kobento-mcu | An `rctap` component next to `rcstage`: Tap VM host, scheduler, syscall table, link-time capability check | The on-device runtime |
| P10 | kobento-mcu | **Board profile logical names:** `button.a`, `i2c.env`, `led.status` → physical pins and buses | Portable hardware Taps |
| P11 | Kobento MCP | `find_shapes`, `get_shape`, `get_fixtures`, `check_tap`, `run_tape`, `lower_word`, `bind`, `simulate` | Authoring by agents |

P1–P3 decide the most. If they exist, kobento-net `/named` and an in-process on-device Tap become the same code path.

---

## 1. Design principles

1. **Capabilities are checked at link time.** An image imports syscalls **by name@version**. The loader resolves only what the manifest declares *and* what the binder granted. A word that wasn't granted can't be called: there is no runtime "permission denied" path to forget, because the call can't link.
2. **Handles, never pointers.** Host objects (strings, buffers, JSON nodes, requests, timers, secrets) are opaque 32-bit handles. A Tap can't address host memory.
3. **Nothing blocks.** Every I/O call returns immediately and completes through a callback xt. The VM never waits, so one Tap can never stall the renderer.
4. **Every input is a syscall.** Time, randomness, network, sensors and config all enter through syscalls, so a run can be **recorded to a tape and replayed bit-exactly** (§9).
5. **Emit by field id, not by name string.** The Shape is compiled into the image. `temp` is field #0, the loader maps it to `wx.temp` (or to an RC variable ID directly on-device), and the type is checked at link time.
6. **The host dedupes and rate-limits.** A Tap may emit blindly. The host drops unchanged values and enforces the Shape's `max_hz`.
7. **Forth conventions.** Stack-effect comments, an `ior` result (0 = ok, negative = error), and `throw`/`catch` for errors.

---

## 2. VM model

### 2.1 Cells, stacks, types

| Item | Choice | Note |
|---|---|---|
| Cell | 32-bit signed | Same on every tier, so images are portable |
| Float | **Separate float stack**, IEEE-754 binary32 | Matches RC `FLOAT` exactly, which makes lowering (§8) bit-exact. ANS `F` words |
| Double | 64-bit via cell pairs (`d`) | For epoch-ms and `LONG` fields |
| Strings | Handle (`s`) into host string pool, immutable UTF-8 | `s" ..."` literals live in the image's string section |
| Bool | Cell, 0 / -1 | Forth flag |
| Color | Cell, ARGB 0xAARRGGBB | Matches RC `ColorConstant` |

### 2.2 Handle layout

```
 31      24 23     16 15                0
 ┌────────┬─────────┬──────────────────┐
 │  type  │   gen   │      index       │
 └────────┴─────────┴──────────────────┘
type: STR=1 BUF=2 JSON=3 REQ=4 RESP=5 TIMER=6 SUB=7 SEC=8 BLOB=9 WS=10 ADV=11 GATT=12
gen:  generation counter, so stale handles fail with E_STALE instead of aliasing
```

### 2.3 Handle lifetimes

- **Frame-scoped (default):** handles created inside a callback are freed when the callback returns. This covers almost all strings and JSON nodes, and needs no manual frees.
- **Kept:** `keep ( h -- h )` promotes a handle to Tap lifetime, counted against quota. `drop-h ( h -- )` frees it.
- Timers, subscriptions and sockets are kept implicitly until cancelled or closed.

### 2.4 Memory and fuel quotas (manifest-declared, tier-capped)

| Quota | MCU default | MCU max | Hub default |
|---|---|---|---|
| Dictionary (code + data) | 8 KB | 32 KB | 256 KB |
| Data / return / float stack | 64 / 32 / 16 cells | 256 / 64 / 32 | 1024 / 256 / 64 |
| Host pool (strings, buffers, JSON) | 8 KB | 64 KB | 4 MB |
| Fuel per callback | 20 000 instr | 200 000 | 5 000 000 |
| Timers / subscriptions | 4 / 4 | 16 / 16 | 64 / 64 |
| In-flight HTTP | 1 | 2 | 8 |
| HTTP response (buffered) | 4 KB | 32 KB | 2 MB |

When a callback runs out of fuel, it is aborted. The host then:
1. throws `E_FUEL` into the Tap's `on-error` handler if there is one, otherwise
2. sets `_ok=0` and `_err="fuel"`, then
3. applies exponential backoff to that Tap's timers.

### 2.5 Scheduler

- Single-threaded and cooperative. Each device runs one host loop, and each Tap has its own VM context and stacks.
- Callbacks are queued and run in the player's idle time between frames.
- Priority, highest first: actions, then input changes, then lifecycle, then network completions, then timers.
- A Tap's events never run re-entrantly.

### 2.6 Lifecycle

```
load image → link imports (capability check) → run `main` once (registers handlers)
          → event loop … → on-stop xt (optional) → unload (all handles freed)
```

Visibility (the Bento is on screen or off) is an event, so Taps can pause polling.

---

## 3. Syscall dispatch and image format

### 3.1 Dispatch

zForth's single `sys` primitive takes an id. TapForth keeps that, but ids are **image-local**:
- The image's import table lists `("net.http/send", 1)`.
- The loader writes the host function index into slot *k*.
- The compiled call is `SYSCALL k`, a 2-byte op.

Pure vocabularies (`str`, `rc`) are VM opcodes or inline host functions with no capability gate.

### 3.2 Image (`.tapf`)

```
magic "TAPF"  u16 abi_major  u16 abi_minor  u32 flags
section CODE      threaded code / bytecode
section DATA      initialized data
section STRS      string literals (UTF-8, length-prefixed)
section IMPORTS   [ (name utf8, ver u16) ... ]      → syscall slots
section SHAPE     shape id@ver, field table [(fid, name, type, unit)], lists, actions, inputs
section CONFIG    config schema [(kid, name, type, default, secret?)]
section EXPORTS   lowered RC expressions (§8)  [(name, inputs[], rpn bytes)]
section SOURCE    optional: original .fs for inspection/debug
section SIG       ed25519 over everything above
```

### 3.3 Manifest (`tap.toml`, the source of SHAPE, CONFIG and capabilities)

```toml
tap        = "openmeteo"
version    = "0.3.0"
implements = "weather.current@1"
tier       = ["device", "hub"]          # where it may run

[caps]
"net.http" = { hosts = ["api.open-meteo.com"], max_bytes = 6144 }
json       = {}
store      = { bytes = 128 }

[config]
lat  = { type = "float", required = true }
lon  = { type = "float", required = true }
poll = { type = "int", default = 600, unit = "s", min = 300 }

[budget]
fuel = 40000
pool = 12288
```

---

## 4. Error model

| ior | Name | Meaning |
|---|---|---|
| 0 | OK | |
| -1 | E_DENIED | Runtime refusal (for example a host not in the allowlist for a computed URL) |
| -2 | E_NOMEM | Pool or quota exhausted |
| -3 | E_TIMEOUT | |
| -4 | E_NOTFOUND | JSON path, kv key, BLE device… |
| -5 | E_TYPE | Wrong value type (JSON string where a float was expected) |
| -6 | E_NET | Connect, TLS or DNS failure |
| -7 | E_PARSE | |
| -8 | E_BUSY | In-flight limit reached |
| -9 | E_STALE | Handle generation mismatch |
| -10 | E_FUEL | Out of fuel (delivered to `on-error` only) |
| -11 | E_RANGE | Index out of range or list capacity exceeded |
| -12 | E_HTTP | Non-2xx status (status available separately) |

- Words that can fail return `ior` on top of the stack.
- `?ior ( ior -- )` throws on nonzero.
- An uncaught throw in a callback goes to `on-error ( ior xt-name -- )` if registered. Otherwise the host sets `_ok=0` and `_err=<name>`, and leaves the last good values in place.

---

## 5. Syscall reference

The notation follows ANS Forth: `( data -- data )`, with `F:` marking the float stack. In the tables:
- `s` is a string handle, `b` a buffer handle, `j` a JSON handle
- `fid`, `lid`, `aid`, `kid`, `iid` are compile-time ids from SHAPE and CONFIG
- `xt` is an execution token

Words marked ★ are the minimum set for a v1 implementation.

### 5.1 `core`: always linked

**Emitting fields** (Shape-typed; the type is checked at link time against the field's declared type)

| Word | Effect | Note |
|---|---|---|
| ★ `f>field` | `( fid -- ) F: ( r -- )` | float field |
| ★ `n>field` | `( n fid -- )` | int / enum field |
| `d>field` | `( d fid -- )` | long field (epoch ms) |
| ★ `s>field` | `( s fid -- )` | string field |
| `?>field` | `( flag fid -- )` | bool field |
| `c>field` | `( argb fid -- )` | color field |
| `blob>field` | `( blobh fid -- )` | image field, see `blob` |
| ★ `f>item` / `n>item` / `s>item` / … | `( i fid -- ) F: ( r -- )` etc. | list item field; `i` < capacity, otherwise E_RANGE |
| ★ `list-n!` | `( n lid -- )` | live count of a list |
| `list-clear` | `( lid -- )` | count = 0, items blanked |
| ★ `commit` | `( -- )` | close the frame. Sets `_ts=now` and `_ok=1` unless `err!` ran this frame |
| ★ `err!` | `( s -- )` | `_ok=0`, `_err=s`, committed with the frame |
| `field@` | `( fid -- … )` | read back the last emitted value (for deltas) |

**Time and randomness** (recorded on the tape)

| Word | Effect |
|---|---|
| ★ `ms` | `( -- d )` monotonic ms |
| ★ `epoch` | `( -- n )` wall clock, seconds UTC |
| `tz` | `( -- n )` current offset, seconds |
| `rand` | `( -- n )` 32-bit random |

**Timers**

| Word | Effect | Note |
|---|---|---|
| ★ `every` | `( ms xt -- tid )` | The host may coalesce timers within ±10% to batch radio wake-ups |
| `after` | `( ms xt -- tid )` | one-shot |
| `cancel` | `( tid -- )` | |
| `at-epoch` | `( n xt -- tid )` | wall-clock alarm, survives tz/DST changes (for `alarm.list`) |

**Actions, inputs, config, lifecycle**

| Word | Effect | Note |
|---|---|---|
| ★ `on-action` | `( xt aid -- )` | xt: `( -- )`. Arguments are read with the `arg` words |
| `arg-f` / `arg-n` / `arg-s` | `( kid -- r ior )` etc. | query parameters of `tap://inst/act?k=v`, typed by the Shape's action schema |
| `on-input` | `( xt iid -- )` | xt: `( -- )`. Fires when the doc changes an input field (needs P2) |
| `input-f` / `input-n` / `input-s` | `( iid -- … )` | current value |
| ★ `cfg-f` / `cfg-n` / `cfg-s` | `( kid -- … )` | binding config |
| `on-config` | `( xt -- )` | rebind without reload |
| `on-visible` | `( xt -- )` | xt: `( flag -- )`, Bento shown or hidden |
| `on-error` | `( xt -- )` | xt: `( ior -- )` |
| `on-stop` | `( xt -- )` | |
| ★ `log` | `( s level -- )` | 0 debug … 3 error. Goes to `GET /taps/<id>/log` |

### 5.2 `str`: pure, always linked

| Word | Effect |
|---|---|
| ★ `s+` | `( s1 s2 -- s )` |
| `s-len` `s-sub` `s-find` `s=` | `( s -- n )` `( s i n -- s )` `( s pat -- i )` `( s1 s2 -- flag )` |
| ★ `n>s` | `( n -- s )` |
| ★ `f>s` | `( prec -- s ) F: ( r -- )` |
| `s>n` / `s>f` | `( s -- n ior )` / `( s -- ior ) F: ( -- r )` |
| `s-upper` `s-trunc` | `( s -- s )` `( s n -- s )` (truncates on a grapheme boundary and adds …) |
| `s-hex>b` `b>s-hex` | |

**Formatting** (locale and user unit preference come from the host, not the Tap)

| Word | Effect | Note |
|---|---|---|
| ★ `fmt-unit` | `( unit style -- s ) F: ( r -- )` | `unit` is a unit id (degC, %, hPa, kWh, km/h…). The host converts to the user's preference (°F, mph) **and** formats: `19°`, `66°F`, `1.2 kWh`. Style ids: `short`, `long`, `value-only` |
| `fmt-num` | `( prec style -- s ) F: ( r -- )` | grouping and sign per locale. Styles: `plain`, `signed`, `percent`, `compact` (1.2K) |
| `fmt-money` | `( cur -- s ) F: ( r -- )` | for `ticker.quote` |
| ★ `fmt-time` | `( epoch style -- s )` | `hm`, `hms`, `day`, `date`, `rel` ("in 5 min"), `dow` |
| `fmt-dur` | `( secs style -- s )` | |
| `unit-conv` | `( from to -- ior ) F: ( r -- r' )` | when a Tap must emit numeric values in canonical units |

**Rule:** numeric fields are always emitted in the Shape's canonical unit, and `*_text` fields always go through `fmt-unit`. The UI uses numbers for geometry and text for display, so it never needs to know what unit the user prefers.

### 5.3 `buf`: pure byte buffers (BLE, I²C, binary APIs)

| Word | Effect |
|---|---|
| `buf` | `( n -- b )` |
| `b-len` | `( b -- n )` |
| `b@` `b!` | `( b i -- u8 )` `( u8 b i -- )` |
| `u16le@` `i16le@` `u32le@` `u16be@` … | `( b i -- n )` |
| `f32le@` | `( b i -- ) F: ( -- r )` |
| `b-sub` `b+` `b>s` `s>b` | |
| `crc8` / `crc16` | `( b poly -- n )` |

### 5.4 `net.http`

Manifest: `hosts` (exact or `*.suffix`), `max_bytes`, optional `min_interval`.

| Word | Effect | Note |
|---|---|---|
| ★ `http` | `( method url -- req ior )` | method: `GET` `POST` `PUT` `DELETE` constants. The host is checked against the allowlist here |
| `req-header` | `( v k req -- )` | |
| `req-secret` | `( sec k req -- )` | header value from a secret, e.g. `Authorization` |
| `req-secret-q` | `( sec k req -- )` | URL query parameter from a secret (`?apikey=`) |
| `req-body` | `( s req -- )` / `( b req -- )` | |
| `req-timeout` | `( ms req -- )` | |
| `req-paths` | `( pathset req -- )` | **Streaming extraction:** the host parses the body in streaming mode and keeps only these JSON paths. The full body never reaches pool memory. This is what makes 200 KB weather JSON workable on an ESP32 |
| ★ `send` | `( xt req -- ior )` | xt: `( resp status -- )`. E_BUSY if the in-flight limit is hit |
| ★ `resp-json` | `( resp -- j ior )` | |
| `resp-body` | `( resp -- b )` | |
| `resp-header` | `( k resp -- s ior )` | |

Host behaviour:
- TLS is native, with platform roots and optional pinning in the manifest.
- `ETag`/`If-None-Match` is handled automatically. A 304 replays the cached body to the callback, so Taps stay simple.
- Redirects are followed only if the target is also in the allowlist.

### 5.5 `json`: host-native parser

| Word | Effect | Note |
|---|---|---|
| ★ `jp"` | compile: `jp" a.b[0].c"` → `( -- path )` | path compiled at build time; zero runtime parse |
| `pathset{ … }` | compile → `( -- pathset )` | for `req-paths` |
| ★ `j@` | `( j path -- j' ior )` | |
| ★ `j>f` `j>n` `j>s` `j>?` | `( j -- ior ) F: ( -- r )` etc. | E_TYPE on mismatch; numbers in strings are coerced only with `j>f~` |
| `j-len` | `( j -- n )` | array/object length |
| `j-at` | `( j i -- j' ior )` | |
| `j-each` | `( j xt -- )` | xt: `( j' i -- flag )`, return false to stop. Fuel-accounted |
| `j-type` | `( j -- t )` | |
| `j-null?` | `( j -- flag )` | |
| `json{` … `}json` | building a request body | writer words `jk` `jv-s` `jv-f` … |

A convenience: `jf>field ( j path fid -- ior )` does `j@ j>f f>field` in one call. It is the most common line in any Tap.

### 5.6 `mqtt` (hub tier, or devices with a broker)

| Word | Effect |
|---|---|
| `mqtt-sub` | `( topic xt -- sid ior )`, where xt: `( payload-b topic-s -- )`; wildcards allowed if the manifest allows them |
| `mqtt-pub` | `( payload topic qos retain -- ior )` |
| `mqtt-unsub` | `( sid -- )` |

The broker connection is **host-owned**: one connection per device, shared by all Taps, with configuration from the binder. Manifest: `topics = ["zigbee2mqtt/#"]`, `publish = ["zigbee2mqtt/+/set"]`.

### 5.7 `ws`: WebSocket (needed for the HA WebSocket API, for example)

| Word | Effect |
|---|---|
| `ws-open` | `( url xt -- ws ior )`, where xt: `( msg-s|b ws -- )` |
| `ws-auth` | `( sec ws -- )`, sends a secret as the first frame using a manifest-declared template, e.g. `{"type":"auth","access_token":"$SECRET"}` |
| `ws-send` | `( s ws -- ior )` |
| `on-ws-close` | `( xt ws -- )` |
| `ws-close` | `( ws -- )` |

The host reconnects automatically with backoff. The Tap gets `on-ws-close`, then a fresh `open` callback.

### 5.8 `dev`, `wifi`, `power`: device state

| Word | Effect |
|---|---|
| `dev-id` `fw-ver` `board` | `( -- s )` |
| `uptime` | `( -- d )` |
| `heap-free` | `( -- n )` |
| ★ `wifi-state` | `( -- n )` (enum: off, scanning, connecting, connected, ap-mode) |
| ★ `wifi-rssi` | `( -- n )` dBm |
| `wifi-ssid` `wifi-ip` `wifi-mac` | `( -- s )` |
| `on-wifi` | `( xt -- )` state change |
| `wifi-scan` | `( xt -- ior )`, where xt: `( n -- )`, then `scan-ssid ( i -- s )`, `scan-rssi ( i -- n )`, `scan-sec ( i -- n )`. Gated by `wifi.scan` |
| `batt-pct` | `( -- n )` |
| `batt-mv` | `( -- n )` |
| `on-power` | `( xt -- )` |
| `charging?` | `( -- flag )` |

`wifi.join` (credentials) is deliberately **not** in the Tap ABI. Wi-Fi setup belongs to the firmware's set-up app (planned in `kobento-mcuApps`), not to third-party Taps.

### 5.9 `ble`

| Word | Effect | Note |
|---|---|---|
| `ble-scan` | `( ms filter xt -- ior )` | xt: `( adv -- )`. `filter` is a compiled filter, so matching happens in host C and not per advert in Forth: `bf{ svc 0xFE95 }` or `bf{ name-prefix "LYWSD" }` |
| `adv-addr` `adv-name` | `( adv -- s )` | |
| `adv-rssi` | `( adv -- n )` | |
| `adv-svc` | `( uuid adv -- b ior )` | service data |
| `adv-mfr` | `( id adv -- b ior )` | manufacturer data |
| `gatt-open` | `( addr-s xt -- g ior )` | xt: `( g ior -- )` on connect |
| `gatt-read` | `( svc chr g xt -- ior )` | xt: `( b ior -- )` |
| `gatt-write` | `( b svc chr g -- ior )` | |
| `gatt-notify` | `( svc chr g xt -- ior )` | |
| `gatt-close` | `( g -- )` | |

Manifest: `ble = { scan = true, connect = ["svc:FE95"] }`. The host owns the radio and time-slices it between Taps and Wi-Fi.

### 5.10 `hw`: GPIO, I²C, ADC (device tier only, by logical name, needs P10)

| Word | Effect |
|---|---|
| `pin` | compile: `pin" button.a"` → `( -- p )` (resolved from the board profile at link time; a missing name is a link error) |
| `pin@` | `( p -- flag )` |
| `pin!` | `( flag p -- )` |
| `on-edge` | `( p edge xt -- )` (debounced in host, `edge` = rise/fall/both) |
| `adc@` | `( p -- mv )` |
| `pwm!` | `( duty p -- )` |
| `bus` | compile: `bus" i2c.env"` → `( -- bus )` |
| `i2c-rd` | `( addr reg n bus -- b ior )` |
| `i2c-wr` | `( b addr reg bus -- ior )` |

Manifest: `hw = { pins = ["button.a"], buses = ["i2c.env"], i2c_addrs = [0x44] }`. A Tap can only touch the addresses it declares.

### 5.11 `store`: small persistent key-value

| Word | Effect | Note |
|---|---|---|
| `kv@` | `( key -- s ior )` | |
| `kv!` | `( s key -- ior )` | Writes are debounced (default 30 s) and coalesced to spare flash |
| `kvf@` / `kvf!` | float variants | |
| `kv-del` | `( key -- )` | |

The store is namespaced per Tap *instance*, and its quota comes from the manifest.

### 5.12 `secret`

| Word | Effect |
|---|---|
| `secret` | `( kid -- sec ior )` (config key marked `secret = true`) |

A secret handle can **only** be consumed by `req-secret`, `req-secret-q`, `ws-auth` and `mqtt` broker auth. There are no `sec>s`, `s+` or emit paths, and the VM type tag enforces it.

Secrets are stored by the binder, in the HA config entry or the device's encrypted NVS. They never appear in images, tapes, logs or `.rc` files. Tapes record `<secret:kid>` placeholders.

### 5.13 `blob`: images and other large values (needs P6, P7)

| Word | Effect | Note |
|---|---|---|
| `blob-fetch` | `( url fit xt -- ior )` | xt: `( blobh ior -- )`. The host downloads, decodes, scales to `fit` (a compiled `fit{ 120 120 cover rgb565 }`), hashes, caches and sends to the player |
| `blob-from` | `( b mime -- blobh )` | |
| `blob>field` | `( blobh fid -- )` | emits `blob:<sha256>` |

On a device, decoding and scaling are native (JPEG/PNG to the panel's format). The Tap only sees a handle.

### 5.14 `rc`: pure math with RC-identical semantics (VM opcodes, no gate)

The standard Forth float words, **plus** words that map 1:1 onto RC expression operators with bit-exact binary32 behaviour. Only words in this vocabulary may appear in a lowered word (§8).

| TapForth | RC op | TapForth | RC op |
|---|---|---|---|
| `f+ f- f* f/` | ADD SUB MUL DIV | `fmod` | MOD |
| `f**` | POW | `fsqrt` | SQRT |
| `fsin fcos ftan` | SIN COS TAN | `fasin facos fatan fatan2` | ASIN ACOS ATAN ATAN2 |
| `fabs fmin fmax` | ABS MIN MAX | `fclamp` | CLAMP |
| `f= f<> f> f>= f< f<=` | EQ NEQ GT GE LT LE | `fand for` | AND OR |
| `fifelse` | IFELSE | `fpingpong` | PINGPONG |
| `fsq` | SQUARE | `frand` | RAND *(not on the tape when lowered; player-side randomness)* |
| `flerp` | *(macro → MUL/ADD)* | `fsmooth` | *(macro)* |

---

## 6. Common idioms

### 6.1 Poll, map, commit

```forth
\ implements weather.current@1   caps: net.http json
pathset{ current.temperature_2m current.weather_code current.relative_humidity_2m }
  constant wanted

: wmo>cond ( n -- enum ) ... ;                     \ table lookup, pure

: got ( resp status -- )
  200 <> if drop s" http" err! commit exit then
  resp-json ?ior >r
  r@ jp" current.temperature_2m" j@ ?ior j>f ?ior
     fdup #temp f>field
     u:degC st:short fmt-unit #temp_text s>field
  r@ jp" current.weather_code" j@ ?ior j>n ?ior wmo>cond #condition n>field
  r> jp" current.relative_humidity_2m" #humidity jf>field drop   \ optional field
  commit ;

: poll ( -- )
  GET  s" https://api.open-meteo.com/v1/forecast?latitude=" cfg:lat f>s+ ...  http ?ior
  wanted over req-paths
  ['] got swap send drop ;

: vis ( flag -- ) if poll then ;                  \ refresh as soon as shown

: main
  ['] poll  cfg:poll 1000 *  every drop
  ['] poll  #refresh on-action
  ['] vis   on-visible
  poll ;
```

The `#name` and `cfg:name` words are generated from SHAPE and CONFIG, and `u:` / `st:` are unit and style constants.

### 6.2 BLE thermometer → `sensor.env@1`, on-device, no network

```forth
\ caps: ble(scan)   tier: device
bf{ svc 0x181A } constant atc                \ ATC/pvvx custom firmware advert

: adv ( adv -- )
  dup adv-addr cfg:mac s= 0= if drop exit then
  0x181A swap adv-svc ?ior >r
  r@ 6 i16le@ s>f 100e f/ #temp     f>field
  r@ 8 u16le@ s>f 100e f/ #humidity f>field
  r> 10 u16le@ #batt_mv n>field
  commit ;

: main  ['] adv  atc  0 ( continuous )  ble-scan drop ;
```

### 6.3 An HA bridge Tap (hub tier), sketch

- `ws-open` to `ws://ha.local:8123/api/websocket`, then `ws-auth` with a secret.
- Send `subscribe_entities` for the bound entity ids from config.
- On each message, `j-each` over the changed entities. Look up which instance and field each maps to with a config-built table, and emit with `n>item` / `f>item`, then `commit`.
- `on-action #toggle`: build `{"type":"call_service","domain":"light","service":"toggle",...}` and `ws-send` it.

This shows that a bridge can itself be a Tap. The HA custom integration (taps-design §7 A) remains the better user experience, but both speak the same Shapes.

---

## 7. Shape → image binding in detail

```toml
# weather.current@1 excerpt
[fields]
temp      = { type="float", unit="degC" }          # fid 0
temp_text = { type="string" }                       # fid 1
condition = { type="enum", values=[...] }           # fid 2
[inputs]
units     = { type="enum", values=["metric","imperial"], optional=true }  # iid 0  (doc → Tap)
[actions]
refresh   = {}                                      # aid 0
```

- **Build:** `tapc` reads the Shape and generates `#temp ( -- 0 )` and the others. A `f>field` against a `string` fid is a **compile error**, and the SHAPE section is written into the image.
- **Link:**
  - *on the device* (in-process, needs P1): fid → RC variable ID via `listNamedVariables()` (P3). Emitting is then a direct `setNamedFloat(id, …)` with no strings at all.
  - *remote* (kobento-net): fid → `"<instance>.<name>"` string, cached once.
- **Validate:** the binder checks that the document's NamedVariables under `<instance>.` are a subset of the Shape (P3). Extras are a warning, a type mismatch is an error.

---

## 8. Lowering: TapForth → RC expressions

```forth
rc: feels-like ( F: t h -- f )      \ apparent temperature, simplified
  fover 26.7e f> 
  fswap 0.1e f* f+               \ t + 0.1h
  fswap fifelse ;                \ (the real formula would be longer)
```

- `rc:` is a defining word. At compile time it checks that the body uses only the `rc` vocabulary, float-stack and stack-shuffle words, literals, and calls to other `rc:` words, which are inlined. There are **no loops and no syscalls**. `if … then` is rewritten to `fifelse`, which evaluates both branches; that's fine because the body is pure.
- It produces **two** artefacts:
  1. ordinary TapForth code, so the Tap can still call it, and
  2. an EXPORTS entry: the RC RPN byte sequence with input slots.

**Using an export: derived fields.** A Shape (or a Bento) can declare one:

```toml
[derived]
feels = { rc = "openmeteo:feels-like", inputs = ["temp", "humidity"] }
```

When the document is bound, the binder (or json2rc at build time) inserts an RC `FloatExpression` whose inputs are the named variables. The **player** computes it every time an input changes. The Tap never emits `feels`, so there is less traffic and it updates instantly.

**The bigger use is animation without traffic:**
- `media.player` emits `pos`, `pos_ts` and `rate`. A lowered `rc: progress ( F: pos ts rate now -- p )` runs in the player against `SYS_EPOCH`/`CONTINUOUS_SEC`, so the progress bar moves at 60 fps from **one** update per track.
- The same pattern covers countdown timers, transit "departs in", and sunrise arcs.

**Checking exactness:** `check_tap` runs every `rc:` word in TapForth and in an RC evaluator over random inputs, and asserts that the binary32 results are equal. This is why the float stack is binary32 and not double.

---

## 9. Tapes: record, replay, test

- **A tape** is one file per run. It holds every syscall result that isn't pure (time, rand, http responses, ws messages, adverts, pin edges, config, actions) in order, plus the emitted frames.
- `kobento tap record openmeteo --bind lat=..,lon=.. --for 1h` → `sunny.tape`
- `kobento tap test` replays each tape and diffs the emitted frames against the golden ones. It is deterministic because every input is a syscall (§1.4).
- **Fixtures for designers** are the *emitted-frames* half of a tape, which is what the Kobento `render` tool consumes. One recording yields both a regression test and design fixtures.
- **Fuzzing:** mutate the responses in a tape (truncated JSON, nulls, wrong types, 500s, timeouts) and assert the Tap never throws uncaught and always ends with a consistent `_ok`/`_err`.

---

## 10. Versioning

- **ABI:** `abi_major` must match and `abi_minor` must be ≤ the host's.
- **Syscalls:** each import is versioned (`net.http/send@1`), and the host may provide several versions. Deprecating one means it stops being linkable for new images, while old images keep running.
- **Shapes:** a major version can rename or remove fields, a minor version only adds optional ones. An image built against `weather.current@1.2` links against a host or doc expecting `@1.0`, and the extra fields are simply ignored.

---

## 11. Open questions

1. **Float stack in zForth:** stock zForth uses a single cell type, configurable as float *or* int. TapForth needs both plus a separate float stack. Do we fork zForth's inner interpreter or write a fresh one with zForth's syscall philosophy? Leaning: fresh. It's small, and handles, fuel and the import table touch everything anyway.
2. **Threaded code or bytecode:** token-threaded 1-byte bytecode is the most portable and compact, and makes fuel accounting trivial. Direct threading is faster but tied to the host. Leaning: bytecode, with an optional JIT-free superinstruction pass later.
3. **Input fields and P2:** if the androidx player can't expose `onNamedChanged` soon, a fallback is `HostAction` strings of the form `tap://inst/_input?units=1`. It's uglier but works today.
4. **Multi-instance Taps:** one VM per instance (simple, more RAM) or one VM with per-instance contexts (shared code, needs re-entrancy)? Leaning: shared code section, separate data/stacks/handles per instance.
5. **Who formats:** `fmt-unit` puts locale and unit choice on the host side, so a Tap can't override the user's °F preference. Is there a legitimate case for overriding it?
6. **Should `rc:` support RC loops** (`LOOP_GUIDE`, `VAR1`/`VAR2`) for lists, e.g. computing a sparkline path from a float list in the player?

---

## 12. Errata from the proof of concept (2026-11-13)

Building it ([BUILT.md](BUILT.md)) changed these points. The proof of concept follows the right-hand column.

| Spec said | Built | Why |
|---|---|---|
| `every` / `after` `( ms xt -- tid )` | `( xt ms -- tid )` | Every example in this spec already wrote `['] poll 1000 every`. The table was the odd one out. |
| `f>s ( prec -- s )` / `n>s` for formatting | `f>str` / `n>str`, with `str>n` / `str>f` for parsing | `s>f` and `f>s` are standard Forth number conversions, and the VM keeps them. |
| `net-rx` / `net-tx` totals | `net-delta ( F: -- rx tx )`, the bytes moved since this Tap's previous call | Lifetime counters reach tens of GB. A binary32 float has a 24-bit mantissa, so subtracting two totals in the VM gives noise. The host keeps the 64-bit counters. The general fix is a 64-bit `d` type (§2.1), not built yet. |
| `cfg-f` / `cfg-n` / `cfg-s` syscalls | `cfg:<name>` constants, resolved when the Tap is compiled | Simpler for the proof of concept. The cost is that an image is tied to one binding's config. Images meant for distribution need the syscall form back. |
| `arg-f` / `arg-n` / `arg-s` by key id | `arg-n` / `arg-s` take the key as a string | Shapes don't declare action argument schemas yet. |
| Separate `rc` vocabulary words (`fpingpong`, `flerp`…) | Only the RC float ops listed under `rc:` in [TAPFORTH_VM.md](TAPFORTH_VM.md) | Enough for the dashboard. The rest are mechanical to add. |
| Streaming JSON extraction (`req-paths`) | Not built: the response is parsed whole, up to 4 MB | Needed for MCU targets, not for the macOS host. |
| Secrets, `store`, `ble`, `hw`, `mqtt`, `ws`, `blob` groups | Not built | They aren't needed by a standalone Mac with no hub. |

These upstream items were found during the build, in addition to P1–P11:

| # | Where | Finding |
|---|---|---|
| P12 | rccore `RemoteContext::loadText` | It didn't bump `mLayoutEpoch`, so a host-set string that grew kept its first width. **Fixed** in kobento-libs `fix/tap-poc-findings`. |
| P13 | rccore `inflateLayout` | The inline `DATA_TEXT` inside click and touch containers was never loaded, so `HostActionMetadata` sent `""`. **Fixed** on the same branch, matching androidx `EventHandlerModifierOperation.apply`. |
| P14 | androidx `RowLayout` / `ColumnLayout` | Weights are shared out before `spacedBy` is taken off, so the row overflows. rccore matches the reference, so the fix belongs in androidx. Workaround: `spacer` gutters. |
