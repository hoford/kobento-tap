# Taps: real-world data providers for RemoteCompose

Design exploration. Nothing here is implemented. Status: draft 0.1 (2026-11-13).

---

## 1. What exists today (ground truth)

### RemoteCompose (androidx `compose/remote`)
- **Format:** a flat binary stream of ops (1-byte opcode + fixed fields), with `ComponentStart`/`ContainerEnd` grouping. It has ~141–163 ops, and versions are tracked per op (v6, v7…). It can be zlib-compressed after the header.
- **Dynamic values are IDs.** Every float, int, string and color is an ID in `RemoteContext`. `NamedVariable` (op 137) binds a **string name → ID + type**. That is how outside data gets in.
- **Expressions are RPN** (`[A, B, ADD, 2, MUL]`). Dependencies are tracked, so a variable change marks the dependent expressions dirty and only those re/Users/john/code/github/kobento-tap/docs/taps-design.md-evaluate.
- **System variables** the player supplies: `WINDOW_WIDTH/HEIGHT`, `ANIMATION_TIME`, `CONTINUOUS_SEC`, `TOUCH_X/Y/PRESSED` and `ACCELEROMETER_X/Y/Z`. That list is all of them. Anything else (weather, Wi-Fi, HA state…) has to come from the host.
- **Lists/maps:** `DataMapLookup`, `DataMapIds`, `IdListData` and `DataDynamicListFloat`/`UpdateDynamicFloatList` (v7).
- **Outbound:** click actions are `ValueChange` (local variable) or `HostAction`, which sends a metadata string back to the host app.
- **Gap:** the spec says nothing about *where* named values come from, what they are called, or what shape they have. This design fills that gap.

### Kobento
- An independent, Apache-2.0 open-source implementation: a C++ engine (ThorVG fork), a TS engine, players for Android, iOS, web, desktop and ESP32/STM32/Pi, a JSON→`.rc` authoring path, and an MCP server with 14 tools (build_kit, find, convert, render *with data*, audit, inspect, publish…).
- **kobento-mcu:** "does no networking and ships no integrations." Documents are compiled into the firmware. Receiving documents over the network is planned.
- **kobento-net (protocol v1):** plain HTTP on port 8937 with mDNS `_kobento._tcp`.
  - `POST /send` takes a raw `.rc` file.
  - `POST /named` takes `text/plain` lines of `name=value`. You send only the values that changed, and the device may ignore unchanged ones (good for e-paper).
  - There is no auth and no TLS.
- **Home Assistant:** listed as part of the planned, not-yet-public `kobento-mcuApps`. No HA binding is documented anywhere public.

**What follows:** the cheap transport already exists (`name=value` into `NamedVariable`). What's missing is:
1. agreed **names and shapes**,
2. a way to **package, distribute and run** the code that produces them,
3. a **return path** for actions.

That is the ecosystem play.

---

## 2. Naming

"RCCP" sounds like a protocol stack, and the point is that there isn't one. Candidates:

| Name | Feel | Notes |
|---|---|---|
| **Tap** (recommended) | small, physical, "tap into the world" | A Tap feeds a document. *Tap Shape* = contract. *Tap line* = wire format. Short in CLIs: `kobento tap add weather` |
| Feed | familiar | Overloaded (RSS, social feeds) |
| Okazu | on-brand (the dishes that fill a bento) | Charming but opaque to non-Japanese speakers. Good as a registry name ("the Okazu shelf") |
| Wire / Probe / Spring | — | "Wire" clashes with wire format. "Probe" sounds read-only |

Vocabulary used below:
- **Tap:** a small program that turns some source (internet, hardware, compute) into named values, and handles actions.
- **Shape:** the typed contract a Tap implements (for example `weather.current@1`). This is the real standard.
- **Bento:** a deployable bundle made of an `.rc` document, the Shapes it needs, and the bindings to Taps.
- **Tap line:** the wire format, i.e. the existing kobento-net `name=value`, plus a few conventions.

---

## 3. The core idea: Shapes are the standard, Taps are the plugins

```
internet / hardware / compute
          │
     ┌────▼────┐   implements    ┌───────────┐
     │   Tap   │ ───────────────▶│   Shape   │◀──── designed against ────┐
     └────┬────┘                 └───────────┘                            │
          │ tap lines (name=value, changed-only)                    ┌─────┴─────┐
          ▼                                                          │  RC doc   │
     ┌─────────┐   NamedVariable binding                             │ (.rc UI)  │
     │ player  │◀────────────────────────────────────────────────────┴───────────┘
     └────┬────┘
          │ HostAction "tap://hvac/set?t=21"
          ▼
        Tap (action handler)
```

MCP standardizes **verbs** (tools). This design standardizes **nouns** (shapes of state), because a UI binds to state, not to calls. That is the main difference from MCP, and it is why the stack can stay this thin.

- **Designers** build a UI against a Shape, never against a vendor. A "weather card" works with any Tap that implements `weather.current@1`: Open-Meteo, a backyard station or HA's weather entity.
- **Vendors and third parties** ship Taps that implement existing Shapes, and may propose new ones.
- **Device makers** ship on-device Taps (Wi-Fi, BLE, battery, buttons, IMU) with the board support package.
- **Home Assistant** is not one Tap. It is a **bridge** that exposes many Shapes at once, because HA's domains already map well (§7).

### 3.1 A Shape definition

```toml
# shapes/weather.current/1.toml
shape   = "weather.current"
version = 1                       # semver major; minor additions are additive-only
rate    = { max_hz = 0.1 }        # hint: producers MUST NOT exceed this

[fields]
temp        = { type = "float",  unit = "degC" }
temp_text   = { type = "string", note = "locale-formatted, e.g. '19°'" }
condition   = { type = "enum",   values = ["clear","cloudy","rain","snow","storm","fog"] }
icon        = { type = "string", note = "Material Symbols name" }
humidity    = { type = "float",  unit = "%",  optional = true }
hi          = { type = "float",  unit = "degC", optional = true }
lo          = { type = "float",  unit = "degC", optional = true }

[lists.hourly]                    # bounded lists only: fixed capacity, MCU-safe
capacity = 12
fields   = { t = "int:epoch", temp = "float:degC", icon = "string" }

[actions]
refresh = {}
```

Rules that keep this cheap:
- **Fixed, bounded structure.** Lists have a declared capacity, so a player can preallocate IDs. No arbitrary JSON reaches the device.
- **Numeric values plus display strings.** Numbers drive RC expressions (gauges, arcs, colors). Pre-formatted `*_text` strings save MCUs from locale and number formatting.
- **Every Shape inherits a status block:** `_ok` (bool), `_ts` (epoch of last good data) and `_err` (short string). With these the UI can show stale or offline states without custom logic.
- **Enums travel as ints** on the wire, and the Shape fixes their order. RC can then use them in `IFELSE` and lookups.

### 3.2 Starter Shape catalogue

| Domain | Shapes |
|---|---|
| Device (on-board) | `net.wifi` (ssid, rssi, ip, state), `net.bt.devices` (list), `power.battery`, `device.info`, `input.buttons`, `sensor.env` (temp/hum/pressure), `sensor.imu` (beyond RC's accelerometer) |
| Time | `time.clock` (tz-aware; RC has continuous seconds but not local time or DST), `alarm.list`, `timer.countdown` |
| Personal | `calendar.agenda` (list), `tasks.list`, `notify.inbox` |
| Info | `weather.current`, `weather.forecast`, `ticker.quote` (symbol, price, change, spark list), `sports.scoreboard`, `news.headlines`, `transit.departures` |
| Home / IoT | `iot.switch`, `iot.light`, `iot.climate`, `iot.sensor`, `iot.cover`, `iot.lock`, `media.player`, `energy.flow` |

The first 10–12 Shapes are what start the ecosystem. Pick them carefully, ship a reference UI component for each in Kobento's component library, and make them testable with fixtures.

---

## 4. Wire format: tap lines

Keep kobento-net `/named` as is, and add conventions on top. A new protocol is not needed.

```
# instance prefix . field            (instance chosen at bind time, see §5)
wx.temp=19.4
wx.temp_text=19°
wx.condition=2
wx.hourly.n=12
wx.hourly.0.t=1763049600
wx.hourly.0.temp=18.9
wx._ok=1
wx._ts=1763049733
```

- **Changed-only**, as kobento-net already specifies. This matters for e-paper refresh, battery and radio use.
- **Indexed list fields** (`name.i.field`) plus `name.n` for the live count. The player maps them onto preallocated IDs or `IdListData`.
- **Atomic frames:** one optional `@commit` line at the end, so the player applies a batch together and doesn't repaint half-updated. The same rule as RC's own `PaintBundle.commit()`.
- **The same text format on every transport:** HTTP POST (LAN), UART/USB serial (tethered dev boards), MQTT payload (HA users already run Mosquitto), BLE GATT characteristic (phone → wearable), and an in-process function call (on-device Tap). Text lines are trivial to parse on an MCU and easy to debug with `curl`.
- **Later:** a binary variant for chatty sources, using RC's own primitive encoding with an ID instead of a name after a one-time handshake. Only do this if profiling shows the text format is too slow.

### 4.1 Return path (actions)

RC's `HostAction` already emits a metadata string. Standardize its contents as a URL:

```
tap://<instance>/<action>?k=v
tap://hvac/set_target?t=21.5
tap://wx/refresh
```

The player, or the bridge it talks to, routes it to the Tap that owns `<instance>`. On kobento-net this needs one addition, which is the reverse direction. Either:
- the hub polls `GET /events`, or
- the device POSTs to a callback URL registered with `/info`.

**Recommendation:** use a long-poll `GET /events`. It keeps devices as servers only, with no outbound configuration.

Optimistic UI: the document uses `ValueChange` on a local variable to update instantly, and the Tap's next tap line confirms or reverts it.

---

## 5. Binding: documents ask for Shapes, not sources

A document should never hard-code "Open-Meteo for Berlin." It declares what it needs:

```toml
# bento.toml  (ships next to screen.rc)
doc = "screen.rc"

[needs.wx]        # 'wx' = the instance prefix used inside the doc's NamedVariables
shape = "weather.current@1"

[needs.lights]
shape = "iot.light@1"
count = 4         # a doc can ask for N instances: lights.0.*, lights.1.*

[needs.net]
shape = "net.wifi@1"
where = "device"  # must be satisfied on-device
```

At install time a **binder** satisfies each need with a concrete Tap instance plus its config:

```toml
# bindings (lives on hub/device, not in the doc)
wx     = { tap = "openmeteo", lat = 52.52, lon = 13.40 }
lights = { tap = "ha", entities = ["light.kitchen","light.desk","light.hall","light.porch"] }
net    = { tap = "builtin:wifi" }
```

This is the same idea as HA's entity pickers on a dashboard card. The `.rc` stays portable and shareable, and the bindings stay local and private.

**Embedding:** the `needs` table can also live inside the `.rc` as a metadata/properties entry, so a single-file document is self-describing. The player warns about any `NamedVariable` whose prefix no need covers.

---

## 6. Where Taps run, and why zForth

A Tap can run in three places with the **same contract**:

| Tier | Example | Runtime |
|---|---|---|
| **On-device** | Wi-Fi RSSI, BLE scan, battery, buttons, alarms, local sensors | Tap VM inside the kobento-mcu firmware |
| **Hub** | HA bridge, Pi, phone companion, desktop | Tap VM, or native code speaking tap lines |
| **Cloud** | Stocks, sports, news (API keys and heavy parsing) | Anything that can POST tap lines |

On-device and hub Taps need a **portable, sandboxed, tiny** runtime so that third parties can ship one Tap that runs on an ESP32 *and* on a Pi without per-board builds. That is where Forth fits.

### 6.1 Why Forth fits unusually well

1. **RC is already RPN.** RC expressions are stack programs (`A B ADD 2 MUL`). Forth is the same mental model, so one way of thinking covers the Tap and the document.
2. **Size.** zForth is roughly a thousand lines of C and a few KB of RAM. It fits next to the renderer on an ESP32 or STM32U5.
3. **Interactive.** You can drive a Tap live over serial or Telnet from the Kobento IDE or an AI agent: `wx.temp 19.4 emit`. Bring-up on hardware becomes conversational.
4. **Extensible by syscalls.** zForth delegates I/O to host-defined syscalls, so capabilities are exactly the syscalls you expose. That is a natural sandbox boundary.
5. **The killer feature, *lowering*:** a pure Forth word (no syscalls, numeric only) can be compiled directly to an RC `FloatExpression` RPN sequence. A Tap author writes `: feels-like ( t h -- f ) ... ;` once, and the toolchain decides whether it runs in the Tap or ships inside the document to run per-frame in the player. No other choice of language gets you that.

### 6.2 Why reimplement rather than embed stock zForth

Call the reimplementation **TapForth** (working name). Changes it needs:

| Need | Stock zForth | TapForth |
|---|---|---|
| Sandbox | Raw memory access (`@ !` anywhere in dict) | Bounded arena per Tap; address checks; no host pointers |
| Fairness | Runs until done | **Fuel budget** per tick (N instructions), so a hung Tap can't freeze the display |
| Types | Cells only | Cells + **string handles** + float as first-class (RC needs float/int/string/color) |
| Distribution | Source text | **Portable bytecode image** + manifest; source optional; signed |
| Concurrency | Single interpreter | Many Taps, each its own small VM instance; cooperative scheduling on the player's task |
| Determinism | — | Same image + same input fixtures = same tap lines → golden tests in CI |
| Lowering | — | Pure-word → RC RPN compiler (§6.1) |

### 6.3 Capability syscalls (the standard library)

> Full ABI, VM model and the upstream API asks are in [tapforth-syscalls.md](tapforth-syscalls.md). The list below is the overview.

Group the syscalls so a manifest can grant them one group at a time:

```
core     emit ( val name -- )   commit   now   every ( ms xt -- )   on-action ( name xt -- )
net.http http-get ( url -- handle status )    # host-allowlist from manifest
json     json-path ( handle path -- val )     # parsing done natively, not in Forth
mqtt     sub ( topic xt -- )  pub ( payload topic -- )
ble      scan ( ms -- )  adv@ ( i field -- val )
wifi     rssi  ssid  ip
gpio/i2c pin@ pin! i2c-read                   # device tier only
store    kv@ kv!                              # small persistent state per Tap
secret   secret ( name -- handle )            # opaque; can be passed to http headers, never emitted
```

JSON parsing and TLS stay native, in C. Forth glues them together and doesn't reimplement them. That keeps Taps tiny and fast.

### 6.4 Example Tap

```forth
\ tap: openmeteo   implements weather.current@1
\ caps: core net.http json   hosts: api.open-meteo.com

: url  ( -- s ) s" https://api.open-meteo.com/v1/forecast?latitude=" cfg.lat s+
                s" &longitude=" s+ cfg.lon s+ s" &current=temperature_2m,weather_code" s+ ;

: wmo>cond ( code -- enum )   \ pure → lowerable, but used here in-Tap
  dup 0 = if drop 0 exit then  dup 3 <= if drop 1 exit then
  dup 67 <= if drop 2 exit then  dup 77 <= if drop 3 exit then  drop 4 ;

: poll
  url http-get 200 = if
    dup s" current.temperature_2m" json-path dup  "temp" emit
                                    fmt-deg        "temp_text" emit
        s" current.weather_code"   json-path wmo>cond "condition" emit
    ok!
  else drop s" http" err! then commit ;

' poll 600000 every       \ every 10 min (shape max_hz = 0.1 is respected)
' poll s" refresh" on-action
```

`emit` writes `<instance>.<field>`, because the runtime adds the instance prefix. A Tap never knows or cares what the binding named it.

### 6.5 Not everyone wants to write Forth

Most Taps are "GET a URL every N minutes and map JSON paths to fields." Offer **recipe Taps**, which are declarative, compile to TapForth, and are what AI agents generate by default:

```toml
tap = "openmeteo"
implements = "weather.current@1"
every = "10m"
get = "https://api.open-meteo.com/v1/forecast?latitude={lat}&longitude={lon}&current=temperature_2m,weather_code"
[map]
temp      = "current.temperature_2m"
temp_text = { from = "current.temperature_2m", fmt = "deg" }
condition = { from = "current.weather_code", via = "wmo>cond" }   # a TapForth word
```

The result is three levels of authoring that share one runtime:
1. recipe (TOML),
2. TapForth,
3. native code that emits tap lines (for vendors with existing SDKs).

---

## 7. Home Assistant mapping

HA is the largest existing pool of real-world state, so make it a first-class **bridge Tap**.

| HA domain | Shape | Notes |
|---|---|---|
| `light` | `iot.light` | on, brightness 0–1, color (RC color int), action `toggle`, `set?b=` |
| `switch`, `input_boolean` | `iot.switch` | |
| `climate` | `iot.climate` | current, target, mode enum, actions |
| `sensor`, `binary_sensor` | `iot.sensor` | value, unit, `value_text`, device_class → icon |
| `cover`, `lock` | `iot.cover`, `iot.lock` | |
| `media_player` | `media.player` | title, artist, art URL → bitmap via `/send` side channel, position (RC animates from ts + rate) |
| `weather` | `weather.current/forecast` | |
| `calendar` | `calendar.agenda` | |
| `todo` | `tasks.list` | |
| Energy dashboard | `energy.flow` | |

**Two deployment options:**
- **A. HA custom integration** (`kobento`, Python). It discovers displays via mDNS `_kobento._tcp`, lets the user pick a Bento and bind its needs to entities in the HA UI, subscribes to the HA state bus, pushes tap lines, and maps `tap://` actions to HA service calls.
  - This is the best user experience and fits HA norms (config flow, entity pickers).
  - It makes HA the hub tier, so ESP32 displays run no Wi-Fi-heavy Taps of their own.
- **B. On-device HA Tap.** The display talks to HA's WebSocket API directly with a long-lived token stored via `secret`. Use it for stand-alone panels, at the cost of more firmware and a token on the device.

**Recommendation:** do A first. It is also the obvious content for the planned `kobento-mcuApps` HA app.

Bonus: HA's `device_class` and unit metadata are a free source for auto-generating Shape bindings and picking icons.

---

## 8. Developer workflow (kobento-mcu + MCP)

```
kobento tap search weather              # registry: Shapes + Taps implementing them
kobento tap add weather.current@1       # pulls Shape + fixtures + reference component
kobento tap add openmeteo               # a concrete Tap (optional at design time)
```

1. **Design against fixtures.** Each Shape ships fixture sets (`sunny.tap`, `storm.tap`, `offline.tap`, `empty-list.tap`) that are just tap-line files. Kobento's `render` MCP tool already takes data, so render a document × every fixture × themes × sizes and `audit` for overflow.
   - This is the biggest quality win, because designers see the offline and long-string states before shipping.
2. **Or start from a reference component** for the Shape, then restyle it.
3. **Bind locally:** `kobento run --bind wx=openmeteo:lat=..,lon=..` runs the Tap on the desktop or Pi and pushes to a dev board over kobento-net or serial.
4. **Ship a Bento:** `.rc` + `bento.toml` (+ any on-device Tap images). Taps marked `where="device"` are embedded in the firmware image or installed via `/send`-style upload.

**New MCP tools** for Kobento (so an AI assistant can do all of this):
- `find_shapes`, `get_shape`, `get_fixtures`
- `check_tap` (lint, plus run against recorded HTTP and diff the tap lines)
- `lower_word` (TapForth → RC RPN)
- `bind` and `simulate` (render a document with live or fixture Taps)

---

## 9. Security and trust

kobento-net is "trusted LAN, no auth." That is fine for display, but Taps add **egress** and **actuation**, so they need:

- **A manifest declaring capabilities and hosts.** The runtime enforces both through the syscall table, which makes it impossible to bypass from TapForth.
- **Secrets are opaque handles.** They are never emitted into tap lines and never stored in `.rc`. A design rule: documents can be shared publicly, bindings and secrets never.
- **Actions are allow-listed per Shape**, and the Shape declares them. A weather Tap cannot declare `unlock`.
- **Signed images in the registry.** Separately, kobento-net v2 should add an optional pairing token (show a code on screen, then accept POSTs only with that token). Otherwise anyone on the LAN can push UI or values.
- **Per-Tap fuel and memory budgets** (§6.2), so a buggy third-party Tap degrades only itself.

---

## 10. Open questions

1. **Shape governance:** who approves `weather.current@2`? Options are a small Kobento-run registry with a public RFC repository, or deferring to HA domain semantics where they exist. Leaning: borrow HA semantics, own the registry.
2. **Bitmaps and art:** album art and weather maps don't fit `name=value`. One option is a `name=@blob:<hash>` reference plus a `/blob` endpoint, with the player caching by hash.
3. **Time:** RC has `CONTINUOUS_SEC` but no wall clock or timezone. Is `time.clock` a Tap, or should players natively provide `sys.epoch` and `sys.tz_offset`? Leaning: native, because every document needs it.
4. **Lowering scope:** only float math to start (RC's float RPN), or also integer and color expressions?
5. **Android/iOS hosts:** the androidx player's host-side named-variable setter API was not verified in this pass. Confirm that a host can push values by name, at runtime, at high rate, before committing to `NamedVariable` as the only binding path.
6. **Multi-document devices:** if a display rotates Bentos, do Taps keep running in the background (warm) or stop (save battery)? Shapes could carry a `keep_warm` hint.
7. **Name clash:** check "Tap" against existing developer tools (Test Anything Protocol, Singer "taps" in data engineering). Inside the Kobento namespace it's probably fine, but worth a look.

---

## 11. Suggested first slice (when you get to building)

1. Spec `tap lines` v1 (kobento-net `/named` + indexed lists + `@commit` + `_ok/_ts/_err`) and `GET /events`.
2. Five Shapes: `time.clock`, `net.wifi`, `weather.current`, `iot.light`, `iot.sensor`, each with fixtures and a reference component.
3. A recipe-Tap runner on desktop (no Forth yet) to prove binding and the workflow end to end.
4. An HA bridge (option A) for `iot.*`.
5. Then TapForth on ESP32, with `net.wifi` as the first on-device Tap and `lower_word` as the showcase.

---

### Sources
- androidx `compose/remote`: `Documentation/RemoteComposeWireFormat.md.html`, `remote-core/doc/{PROTOCOL_SPEC,EXPRESSION_ENGINE,DATA_FLOW}.md`. The wire-format doc is marked WIP, and PROTOCOL_SPEC is non-authoritative. The two disagree on some opcode numbers.
- Kobento: mcp.kobento.dev (home, tools, about, status), github.com/kobento/kobento-mcu, github.com/kobento/kobento-net (`PROTOCOL.md`).
- zForth: github.com/zevv/zForth. Its characteristics are described from general knowledge; it was not re-checked in this pass.
