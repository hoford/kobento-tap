# Services: what a Tap may ask the host for

A Tap reaches the world only through syscalls, and the syscalls come in five **service families**. A host (the macOS player, the Android Wall, an MCU board) provides some of them. A Tap declares the groups it uses, and **a Tap whose groups the host does not provide does not load**: it never starts and then fails halfway.

| Service | Groups | What it is | Desktop C++ host | Java host |
|---|---|---|---|---|
| **Web** | `web.http`, `web.json` | HTTP to hosts the manifest allows; a JSON parser | curl | HttpURLConnection |
| **Storage** | `storage.kv`, `storage.doc`, `storage.file` | A Tap's own key-value store, one shared by the Taps of a document, small files | `DirStorage` (a directory) or `MemoryStorage` | the same two |
| **Compute** | `compute.vec`, `compute.fft` | Statistics and bulk operations on float arrays; FFTs | built in | built in |
| **Google** | `google.account`, `google.chat`, `google.calendar`, `google.photos` | The signed-in account, Chat spaces and messages, Calendar events, a shared Photos album | none (a fixture in tests) | the host's (on Android: Identity Services plus the REST APIs) |
| **System** | `system.dev`, `.cpu`, `.mem`, `.power`, `.disk`, `.net`, `.wifi`, `.proc`, `.loc` | Device readings, and where the device is | macOS (sysctl, Mach, IOKit, CoreWLAN, libproc) | the host's (JVM or Android) |
| **Media** | `media.session` | What is playing in any app, and its transport controls | none (a fixture in tests) | the host's (on Android: the active media session) |
| **Notify** | `notify.feed` | The notifications showing now; dismiss or open one | none | the host's (on Android: a notification listener) |
| **Audio** | `audio.volume` | Media volume and mute, read and set | none | the host's |
| **Sensor** | `sensor.env` | Ambient light; whether the device is being worn | none | the host's |
| **Speech** | `speech.say`, `speech.listen` | Speak text aloud; hear one utterance as text | none | the host's (on Android: TextToSpeech, SpeechRecognizer) |
| **XR** | `xr.head`, `xr.hand`, `xr.room` | Head orientation; hands (seen, pinch, position); the floor and surfaces | none | the host's XR session |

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
| `MediaService` | `provides(group)`, `text(key)`, `number(key)`, `control(cmd, arg)` |
| `KeyedService` | one per family (notify, audio, sensor, speech, xr): `provides(group)`, `text(key)`, `number(key)`, `control(cmd, s, n)`. The keys are listed in `services.h`; the syscalls name them, so a provider only answers by key |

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
| `google.photos` | `gphotos-album ( url xt -- ior )`: a shared album's photos (its link, as Google Photos shares it), answered `[{id url w h}]`; `url` is the picture without a size, so the host chooses one. No sign-in: the album is public to whoever has the link |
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

### media.session

| Word | Stack | |
|---|---|---|
| `med-state` | `( -- n )` | 0 nothing, 1 paused, 2 playing, 3 buffering |
| `med-app` `med-title` `med-artist` `med-album` | `( -- s )` | empty if nothing is playing |
| `med-art` | `( -- s )` | the cover's URL, for an image field; empty if none |
| `med-pos` `med-dur` | `( F: -- sec )` | 0 if unknown; pos is carried forward while playing |
| `med-cmd` | `( s -- ior )` | `play` `pause` `toggle` `next` `prev`; E_NOTFOUND if nothing to control |
| `med-seek` | `( F: sec -- ior )` | |

### notify.feed

| Word | Stack | |
|---|---|---|
| `notif-count` | `( -- n )` | the notifications showing now: a snapshot the words below index |
| `notif-app` `notif-title` `notif-text` | `( i -- s )` | |
| `notif-time` | `( i -- n )` | epoch seconds, 0 if unknown |
| `notif-dismiss` `notif-open` | `( i -- ior )` | open does what tapping it on the phone would |

### audio.volume, sensor.env

| Word | Stack | |
|---|---|---|
| `vol` | `( -- n )` | media volume 0..100, -1 if unknown |
| `vol-muted` | `( -- flag )` | |
| `vol-set` | `( n -- ior )` | clamped to 0..100 |
| `vol-mute` | `( flag -- ior )` | |
| `light` | `( F: -- lux )` | 0 if unknown |
| `worn` | `( -- n )` | 1 on the head, 0 off, -1 unknown |

### speech.say, speech.listen

| Word | Stack | |
|---|---|---|
| `say` | `( s -- ior )` | queued after anything still being said |
| `hush` | `( -- ior )` | stop speaking |
| `listen` | `( -- ior )` | listen for one utterance |
| `heard-state` | `( -- n )` | 0 idle, 1 listening, 2 heard, 3 failed |
| `heard` | `( -- s )` | the last utterance heard |

### xr.head, xr.hand, xr.room

| Word | Stack | |
|---|---|---|
| `head-yaw` `head-pitch` `head-roll` | `( F: -- deg )` | left, up and left-tilt positive |
| `hand-seen` | `( side -- flag )` | side 0 left, 1 right |
| `hand-pinch` | `( side -- ) ( F: -- 0..1 )` | 1: thumb and index touching |
| `hand-pos` | `( side -- ) ( F: -- x y z )` | meters from the head, in its level frame: right, up, ahead |
| `room-floor` | `( F: -- m )` | the head's height above the floor, 0 if unknown |
| `room-planes` | `( -- n )` | surfaces known |
