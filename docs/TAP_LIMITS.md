# Tap Limits

A Tap is somebody else's code running next to the renderer. Tap Limits make sure that no Tap can use more than it was given: CPU, memory, timers, network, storage or Google calls. Every limit is enforced in shared code, the same way in C++ and Java, and every one has a conformance case that runs past it (`conformance/cases/limit-*`, `web-inflight`, `web-rate`, `storage-quota`, `storage-big-read`, `google-limits`, `compute-fft`, `vm-overflow`, `ce-code-full`, `ce-data-full`).

## How a Tap gets its limits

```json
{"tap": "spectrum", "limits": {"fuel": 50000, "fftMax": 1024, "heapBytes": 65536}}
```

- A Tap asks under `"limits"` in tap.json. Anything it does not ask for gets the default.
- The host has a **ceiling** for each limit. **The Tap gets min(asked, ceiling).** A manifest cannot raise anything above what the host allows.
- `minIntervalMs` is a floor rather than a ceiling, so the Tap gets max(asked, host floor).
- An unknown limit name, or a negative or non-numeric value, stops the Tap from loading.
- The proof of concept's `"budget"` keys still work: `fuel`, `data`, `code`, and `inflight` (now `httpInflight`).

`tapc limits` prints this table from the code:

| Limit | Default | Host ceiling | What happens at the limit |
|---|---:|---:|---|
| `fuel` | 200,000 | 5,000,000 | Instructions plus syscall work per callback. Fault `E_FUEL` (not catchable); the Tap's timers back off ×2, up to ×8 |
| `fuelPerSec` | 2,000,000 | 20,000,000 | Fuel per Tap per second of host time. Callbacks wait: timers move to the next second (`throttle` event, `throttled` count); actions and completions stay queued in order |
| `data` | 16,384 | 262,144 | Data arena bytes. Compile error `data space full`; `E_ADDR` at run time |
| `code` | 65,536 | 262,144 | Bytecode bytes. Compile error `code space full` |
| `dstack`, `rstack`, `fstack` | 256, 128, 64 | 1,024, 256, 64 | Stack cells. `E_STACK`, `E_RSTACK`, `E_FSTACK` |
| `handles` | 1,024 | 4,096 | Live host objects (strings, JSON, requests). `E_NOMEM` |
| `strBytes` | 4,096 | 65,536 | Longest string. `E_NOMEM`; `resp-body` cuts to it; `file@` returns `E_NOMEM` |
| `heapBytes` | 1 MB | 4 MB | Bytes held by live strings and JSON documents. `E_NOMEM` |
| `timers` | 16 | 64 | Timers at once. `E_BUSY` from `every`/`after` |
| `minIntervalMs` | 10 | 10 (floor) | Shortest timer period; shorter ones are raised to it |
| `logPerSec` | 20 | 100 | Log lines per second; more are dropped and counted |
| `faults` | 20 | 20 | Faults before the Tap is disabled for good |
| `httpInflight` | 2 | 8 | Requests at once. `send` returns `E_BUSY` |
| `httpPerMin` | 60 | 600 | Requests per minute (sliding). `send` returns `E_BUSY` and logs it |
| `httpBytes` | 1 MB | 4 MB | Response body. The request fails: status `E_NET` |
| `httpTimeoutMs` | 10,000 | 30,000 | Per request |
| `kvKeys` | 64 | 1,024 | Keys per scope. `E_NOMEM` |
| `kvBytes` | 16 KB | 1 MB | Keys plus values per scope. `E_NOMEM` |
| `files` | 16 | 256 | Files per Tap. `E_NOMEM` |
| `fileBytes` | 64 KB | 4 MB | All files per Tap. `E_NOMEM` |
| `writesPerMin` | 60 | 600 | Storage writes and deletes per minute. `E_BUSY` |
| `googleInflight` | 2 | 4 | Google calls at once. `E_BUSY` |
| `googlePerMin` | 30 | 120 | Google calls per minute. `E_BUSY` and a log line |
| `fftMax` | 4,096 | 65,536 | Largest FFT. `E_RANGE` |

## Fuel covers syscalls too

One instruction is one unit of fuel. A syscall costs its instruction, plus a charge for the work it does, so a Tap cannot hide a long computation inside a syscall:

| Work | Charge |
|---|---|
| `s+` | 1 per 64 bytes of the result |
| Parsing JSON (`json-parse`, `resp-json`, a Google answer) | 1 per 32 bytes |
| `send`, any Google call | 100 |
| Storage operation | 10, plus 1 per 64 bytes moved |
| `compute.vec` words | 1 per 4 elements |
| `fft`, `ifft`, `fft-mag` | n·log₂n / 2 |
| `proc-top` | 1 per process read |

When a charge is more than what is left, the callback stops with `E_FUEL`, as if the instructions had run out.

## Other guards that are not limits

- **Code is unreachable to the program.** Data addresses are checked on every access, and `execute`, `catch`, timers and handlers accept only word starts.
- **A Tap can cancel only its own timers.**
- **Handles are generation-checked**, so a freed or reused handle is `E_STALE`. Handles made in a callback are freed when it returns unless the Tap `keep`s them.
- **HTTP redirects are not followed**, because a redirect could leave the manifest's allowlist.
- **Keys and file names can't be paths.**
- **An error handler that faults is not called again for its own fault.**
