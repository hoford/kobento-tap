# Services: what a Tap may ask the host for

A Tap reaches the world only through syscalls, and the syscalls come in five **service families**. A host (the macOS player, the Android Wall, an MCU board) provides some of them. A Tap declares the groups it uses, and **a Tap whose groups the host does not provide does not load**: it never starts and then fails halfway.

| Service | Groups | What it is | Desktop C++ host | Java host |
|---|---|---|---|---|
| **Web** | `web.http`, `web.json` | HTTP to hosts the manifest allows; a JSON parser | curl | HttpURLConnection |
| **Storage** | `storage.kv`, `storage.doc`, `storage.file` | A Tap's own key-value store, one shared by the Taps of a document, small files | `DirStorage` (a directory) or `MemoryStorage` | the same two |
| **Compute** | `compute.vec`, `compute.fft` | Statistics and bulk operations on float arrays; FFTs | built in | built in |
| **Google** | `google.account`, `google.chat`, `google.calendar` | The signed-in account, Chat spaces and messages, Calendar events | none (a fixture in tests) | the host's (on Android: Identity Services plus the REST APIs) |
| **System** | `system.dev`, `.cpu`, `.mem`, `.power`, `.disk`, `.net`, `.wifi`, `.proc`, `.loc` | Device readings, and where the device is | macOS (sysctl, Mach, IOKit, CoreWLAN, libproc) | the host's (JVM or Android) |

`core` and `str` (fields, commit, timers, actions, logging, strings, formatting) are not a service: every Tap has them. Action arguments (`arg-s`, `arg-n`) are form-decoded: `+` is a space, `%XX` a byte, so a text field's UTF-8 text arrives whole. `s-line ( s n -- s )` gives a string's n-th line.

## Declaring what a Tap needs

```json
{"tap": "chat-unread", "version": "1", "implements": "chat.unread@1",
 "caps": {"google.chat": {}, "web.json": {}},
 "limits": {"googlePerMin": 6}}
```

The host checks, in this order, when it loads the Tap:

1. Every group in `caps` is a known group. Otherwise: `unknown capability group "bogus.thing"`.
2. The host provides every group. Otherwise: `needs service "google" (google.chat), which this host does not provide`.
3. While compiling, every syscall the source uses belongs to a granted group. Otherwise: `'http' needs capability "web.http", which x/tap.json does not grant`.

Older manifests use the proof of concept's names (`net.http`, `json`, `cpu`, `net.if` and so on); they are mapped to the new ones.

`web.json` and `compute.vec` are pure and always provided. `google.account` comes with any other Google group.

## The bridge: what a host implements

[`src/host/services.h`](../src/host/services.h) has the interfaces, and the Java port has the same ones. The syscalls themselves are shared code: quotas, deltas, ranking and formatting are computed the same way on every host, so a provider only answers raw questions.

| Interface | A provider answers |
|---|---|
| `Clock` | monotonic ms, epoch seconds, UTC offset |
| `WebService` | `request(HttpReq, done)`: one request, answered once, from any thread |
| `StorageService` | `get/put/del/keys/bytes` for a scope, and `readFile/writeFile/deleteFile/files/fileBytes` |
| `ComputeService` | `fft(re, im, inverse)` |
| `GoogleService` | `provides(group)`, `account()`, `call(op, args, done)` answering JSON |
| `SystemService` | `provides(group)`, `text(key)`, `number(key)`, `cpu()` ticks, `netCounters()`, `procs()`, `wallSec()` |

Asynchronous answers (web, Google) may come back on any thread. The host queues them and runs the Tap's continuation on its own thread at the next `tick()`, so Taps never run concurrently.

Google operations and their JSON:

| Op | Arguments | Answer |
|---|---|---|
| `chat.spaces` | none | `[{"id", "name", "type", "last", "unread"}]` |
| `chat.messages` | `space`, `n` | `[{"id", "text", "sender", "mine", "time"}]` |
| `chat.send` | `space`, `text` | `{"id", "time"}` |
| `calendar.events` | `from`, `to` (epoch seconds) | `[{"id", "title", "start", "end", "where"}]`, the instances overlapping the range by start time. A host may add `"allday"` (0 or 1; an all-day event's start and end are then local midnights) and `"color"` (0xRRGGBB); a Tap reading them should accept their absence. |

A Google answer is JSON, so a Tap that reads it also declares `web.json`.

## The syscalls

`build-core/tapc syscalls` prints the live table. The service groups:

| Group | Words |
|---|---|
| `web.http` | `http ( method url -- req ior )`, `req-header ( v k req -- )`, `req-body ( s req -- )`, `send ( xt req -- ior )` with xt `( resp status -- )`, `resp-json ( resp -- j ior )`, `resp-body ( resp -- s )` |
| `web.json` | `json-parse ( s -- j ior )`, `j@ ( j path -- j' ior )`, `j>f`, `j>n`, `j>s`, `j-len`, `j-at ( j i -- j' ior )`, `jf>field ( j path fid -- ior )` |
| `storage.kv` | `kv@ ( key -- s ior )`, `kv! ( s key -- ior )`, `kvf@ ( key -- ior ) F: ( -- r )`, `kvf! ( key -- ior ) F: ( r -- )`, `kv-del`, `kv-count ( -- n )`, `kv-key ( i -- s ior )` |
| `storage.doc` | the same words with `doc` for `kv`: one store shared by the Taps bound to the same document (Bento) |
| `storage.file` | `file@ ( name -- s ior )`, `file! ( s name -- ior )`, `file+` (append), `file-del`, `file-count`, `file-name ( i -- s ior )` |
| `compute.vec` | `vsum vmean vmin vmax vrms vstd ( addr n -- ) F: ( -- r )`, `vscale vfill ( addr n -- ) F: ( x -- )`, `vcopy ( src dst n -- )` |
| `compute.fft` | `fft ( re im n -- ior )`, `ifft`, `fft-mag ( src dst n -- ior )`: n a power of two, at most `fftMax` |
| `google.account` | `g-account ( -- s ior )`: `E_DENIED` when nobody is signed in |
| `google.chat` | `gchat-spaces ( xt -- ior )`, `gchat-messages ( space n xt -- ior )`, `gchat-send ( text space xt -- ior )`, xt `( j ior -- )` |
| `google.calendar` | `gcal-events ( from to xt -- ior )` |
| `system.loc` | `loc-ok ( -- flag )`, `loc-lat loc-lon ( F: -- deg )`, `loc-acc ( F: -- m )`, `loc-age ( -- s )` (-1 unknown), `loc-place ( -- s )`: the platform's last known position and its place name; unknown numbers are 0 |
| `system.*` | `dev-host dev-os dev-model dev-chip uptime loadavg thermal`, `cpu-sample cpu-load cpu-core`, `mem-total mem-used swap-used`, `batt-pct batt-charging on-ac batt-mins`, `disk-total disk-free`, `net-ip net-if net-delta`, `wifi-rssi wifi-ssid wifi-on`, `proc-top proc-name proc-cpu proc-mem` |

**Errors are iors where a Tap can do something about them:** a full store (`E_NOMEM`), a rate limit (`E_BUSY`), a missing key (`E_NOTFOUND`), a bad name (`E_RANGE`), a failed call (`E_NET`, `E_DENIED`). Misuse of the machine (an array outside the arena, a stale handle, a string over `strBytes`) is a fault.

Keys and file names are 1 to 64 characters from `[A-Za-z0-9._-]`, not starting with `.`. So a name can never be a path.

## Writing a provider

- **A new platform's system readings:** implement `SystemService` and say which groups it covers in `provides`. Unknown numbers are NaN; the syscalls turn them into the documented "unknown" values (`-1` for battery, `0` for RSSI).
- **Google on Android:** implement `GoogleService` on top of the account the app signed in with. `provides` should answer only the groups whose scopes the user granted, so a Tap needing an ungranted one refuses to load rather than failing every call.
- **A faster FFT:** replace `BuiltinCompute`. The conformance cases compare FFT output to nine digits, so a different algorithm may need its own tolerance.

`tapc check` (C++ and Java) loads a Tap against the desktop's services with stand-in Google and System services that answer nothing, so a Tap needing a group the machine lacks (google.calendar, system.loc) can still be compiled and linked.

Every provider gets the deterministic fixture treatment in [`src/host/fixtures.h`](../src/host/fixtures.h): the conformance cases run against canned answers, never the network.
