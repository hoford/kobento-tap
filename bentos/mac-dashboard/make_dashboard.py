#!/usr/bin/env python3
"""Generate the mac-dashboard RemoteCompose document.

    python3 bentos/mac-dashboard/make_dashboard.py      (from the kobento-tap root)

1. Reads bento.json and the Shapes it binds, so every named variable the document
   declares has the Shape's type (string fields are named strings, numbers are floats).
2. Lowers the pure words in rc.fs with `tapc lower` into json2rc expressions: the derived
   values (memory %, gauge sweep, bar lengths) are computed by the player.
3. Writes dashboard.json and compiles it with kobento-tools' json2rc to dashboard.rc.

Needs build/tapc, node (or $KOBENTO_NODE), and ../kobento-tools next to this checkout.
"""
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
TAPC = os.path.join(ROOT, "build", "tapc")
JSON2RC = os.path.abspath(os.path.join(ROOT, "..", "kobento-tools", "json2rc", "build", "cli.js"))
NODE = os.environ.get("KOBENTO_NODE") or shutil.which("node") or os.path.expanduser(
    "~/.local/node-v22.20.0-darwin-arm64/bin/node")

W, H = 1000, 640
BG, CARD, LINE = "#FF0E1116", "#FF171C24", "#FF262D38"
FG, DIM, FAINT = "#FFE8ECF1", "#FF8B95A5", "#FF5A6475"
ACCENT = {"cpu": "#FF4FC3F7", "mem": "#FFB388FF", "batt": "#FF69F0AE", "disk": "#FFFFD54F",
          "net": "#FF4DD0E1", "top": "#FFFF8A65", "wx": "#FFFFF176", "dev": "#FF90A4AE"}
ERR = "#FFFF5252"

used = {}   # variable name -> "string" | "float"
ACTIONS = []  # tap:// URLs the document's clicks send


def lower(word, **inputs):
    args = [TAPC, "lower", os.path.join(HERE, "rc.fs"), word] + [f"{k}={v}" for k, v in inputs.items()]
    return subprocess.check_output(args, text=True).strip()


def var(name):
    """Reference a bound variable; its type comes from the Shape."""
    used.setdefault(name, None)
    return "@" + name


# ── Shapes → declared types ────────────────────────────────────────────────
bento = json.load(open(os.path.join(HERE, "bento.json")))
types = {}
for inst, need in bento["needs"].items():
    shape_id = need["shape"].split("@")[0]
    shape = json.load(open(os.path.join(HERE, bento["shapes"], shape_id + ".json")))

    def kind(d):
        t = d if isinstance(d, str) else d.get("type", "float")
        return "string" if t in ("string", "text") else "float"

    for f, d in shape.get("fields", {}).items():
        types[f"{inst}.{f}"] = kind(d)
    for l, ld in shape.get("lists", {}).items():
        types[f"{inst}.{l}.n"] = "float"
        for i in range(ld["capacity"]):
            for f, d in ld["fields"].items():
                types[f"{inst}.{l}.{i}.{f}"] = kind(d)
    types[f"{inst}._ok"] = "float"
    types[f"{inst}._ts"] = "float"
    types[f"{inst}._err"] = "string"


# ── Components ─────────────────────────────────────────────────────────────
def text(value, size=14, color=FG, weight=None, mods=None, **kw):
    t = {"text": value, "fontSize": size, "color": color}
    if weight:
        t["fontWeight"] = weight
    if mods:
        t["modifiers"] = mods
    t.update(kw)
    return {"text": t}


def row(children, mods=None, v="center", spaced=None):
    m = list(mods or [])
    if spaced is not None:
        m.append({"spacedBy": spaced})
    return {"row": {"modifiers": m, "verticalAlignment": v, "children": children}}


def col(children, mods=None, spaced=None):
    m = list(mods or [])
    if spaced is not None:
        m.append({"spacedBy": spaced})
    return {"column": {"modifiers": m, "children": children}}


def canvas(commands, h, w=None):
    mods = [{"width": w} if w else "fillMaxWidth", {"height": h}]
    return {"canvas": {"modifiers": mods, "commands": commands}}


def paint(color, style="fill", width=None, cap=None):
    ops = [{"color": color}, {"style": style}]
    if width is not None:
        ops.append({"strokeWidth": width})
    if cap:
        ops.append({"strokeCap": cap})
    return {"paint": {"ops": ops}}


def card(inst, title, body, weight=1, extra=None):
    head = row([text(title.upper(), 12, ACCENT[inst], 700, mods=[{"weight": 1}]),
                text(var(f"{inst}._err"), 11, ERR)] + (extra or []))
    return col([head] + body,
               mods=[{"weight": weight}, "fillMaxHeight", {"clip": 14}, {"background": CARD}, {"padding": 16}],
               spaced=6)


def hbar(inst, pct_expr, h=8):
    full = "componentWidth()"
    return canvas([paint(LINE),
                   {"drawRoundRect": {"left": 0, "top": 0, "right": full, "bottom": h, "rx": h / 2, "ry": h / 2}},
                   paint(ACCENT[inst]),
                   {"drawRoundRect": {"left": 0, "top": 0, "right": lower("bar", pct=pct_expr, width=full),
                                      "bottom": h, "rx": h / 2, "ry": h / 2}}], h)


# ── Cards ──────────────────────────────────────────────────────────────────
def cpu_card():
    g = 92   # gauge box
    sweep = lower("gauge-sweep", pct=var("cpu.load"))
    gauge = canvas([paint(LINE, "stroke", 10, "round"),
                    {"drawArc": {"left": 6, "top": 6, "right": g - 6, "bottom": g - 6, "startAngle": 135, "sweepAngle": 270}},
                    paint(ACCENT["cpu"], "stroke", 10, "round"),
                    {"drawArc": {"left": 6, "top": 6, "right": g - 6, "bottom": g - 6, "startAngle": 135, "sweepAngle": sweep}}],
                   g, g)
    sh, n = 46, 30
    bars = [paint(ACCENT["cpu"])]
    for i in range(n):
        x0 = f"componentWidth() * {i} / {n}"
        x1 = f"componentWidth() * {i + 1} / {n} - 2"
        hgt = lower("spark", pct=var(f"cpu.hist.{i}.v"), height=float(sh))
        bars.append({"drawRect": {"left": x0, "top": f"{sh} - {hgt}", "right": x1, "bottom": sh}})
    return card("cpu", "Processor", [
        row([gauge, col([text(var("cpu.load_text"), 40, FG, 700), text("busy, all cores", 12, DIM)])], spaced=14),
        text("last 30 s", 11, FAINT),
        canvas(bars, sh),
    ])


def mem_card():
    pct = lower("pct-of", part=var("mem.used"), whole=var("mem.total"))
    return card("mem", "Memory", [
        text(var("mem.used_text"), 32, FG, 700),
        row([text("of ", 13, DIM), text(var("mem.total_text"), 13, DIM)]),
        hbar("mem", pct),
        text(var("mem.swap_text"), 12, FAINT),
        text("% is derived in the player: rc: pct-of", 10, FAINT),
    ])


def batt_card():
    bw, bh = 86, 38
    fill = lower("bar", pct=var("batt.pct"), width=float(bw - 8))
    icon = canvas([paint(DIM, "stroke", 2),
                   {"drawRoundRect": {"left": 1, "top": 1, "right": bw, "bottom": bh, "rx": 7, "ry": 7}},
                   paint(DIM),
                   {"drawRoundRect": {"left": bw + 3, "top": 12, "right": bw + 8, "bottom": bh - 11, "rx": 2, "ry": 2}},
                   paint(ACCENT["batt"]),
                   {"drawRoundRect": {"left": 5, "top": 5, "right": f"5 + {fill}", "bottom": bh - 4, "rx": 4, "ry": 4}}],
                  bh + 2, bw + 10)
    return card("batt", "Power", [
        row([icon, text(var("batt.pct_text"), 32, FG, 700)], spaced=14),
        text(var("batt.source_text"), 14, DIM),
        text(var("batt.remain_text"), 12, FAINT),
    ])


def disk_card():
    return card("disk", "Storage", [
        text(var("disk.free_text"), 26, FG, 700),
        text(var("disk.total_text"), 13, DIM),
        hbar("disk", var("disk.used_pct")),
    ])


def net_card():
    return card("net", "Network", [
        row([text("↓", 22, ACCENT["net"], 700), text(var("net.rx_text"), 22, FG, 700)], spaced=8),
        row([text("↑", 22, ACCENT["net"], 700), text(var("net.tx_text"), 22, FG, 700)], spaced=8),
        text(var("net.wifi_text"), 12, DIM),
        hbar("net", var("net.wifi_quality"), 6),
        row([text(var("net.ifname"), 12, FAINT), text("  ", 12), text(var("net.ip"), 12, FAINT)]),
    ])


def dev_card():
    return card("dev", "This Mac", [
        text(var("dev.host"), 22, FG, 700, maxLines=1, overflow="ellipsis"),
        text(var("dev.chip"), 13, DIM),
        text(var("dev.os"), 13, DIM),
        row([text("up ", 12, FAINT), text(var("dev.uptime_text"), 12, FG),
             text("   load ", 12, FAINT), text(var("dev.load_text"), 12, FG)]),
        row([text("thermal ", 12, FAINT), text(var("dev.thermal_text"), 12, FG)]),
    ])


def action(url):
    ACTIONS.append(url)
    return {"onClick": [{"type": "hostAction", "actionId": 0, "metadata": url}]}


def procs_card():
    sort_btn = {"box": {"modifiers": [{"clip": 8}, {"background": LINE}, {"padding": [10, 4, 10, 4]},
                                      action("tap://top/sort")],
                        "children": [row([text(var("top.sort_text"), 12, FG), text("  ⇅", 12, ACCENT["top"])])]}}
    rows = []
    for i in range(5):
        rows.append(row([text(var(f"top.top.{i}.name"), 13, FG, mods=[{"weight": 1}], maxLines=1, overflow="ellipsis"),
                         text(var(f"top.top.{i}.cpu_text"), 13, ACCENT["top"], mods=[{"width": 64}], textAlign="right"),
                         text(var(f"top.top.{i}.mem_text"), 13, DIM, mods=[{"width": 76}], textAlign="right")]))
    return card("top", "Processes", rows, weight=1.6, extra=[sort_btn])


def wx_card():
    refresh = {"box": {"modifiers": [{"clip": 8}, {"background": LINE}, {"padding": [10, 4, 10, 4]},
                                     action("tap://wx/refresh")],
                       "children": [text("refresh", 12, FG)]}}
    return card("wx", "Weather", [
        text(var("wx.place"), 14, DIM),
        row([text(var("wx.temp_text"), 44, FG, 700), col([text(var("wx.condition_text"), 16, FG),
                                                           row([text(var("wx.hi_text"), 12, DIM), text("  ", 12),
                                                                text(var("wx.lo_text"), 12, DIM)])])], spaced=14),
        text(var("wx.wind_text"), 12, DIM),
        text(var("wx.updated_text"), 11, FAINT),
    ], extra=[refresh])


def gap(cards, w=12):
    """Cards with fixed gutters. (spacedBy with weighted children overflowed the row in this
    engine build: the weights were shared out before the spacing was taken off.)"""
    out = []
    for i, c in enumerate(cards):
        if i:
            out.append({"spacer": {"modifiers": [{"width": w}]}})
        out.append(c)
    return out


header = row([text("Kobento Taps", 20, FG, 700, mods=[{"weight": 1}]),
              text("RemoteCompose document · values from TapForth Taps over named variables", 12, FAINT)])

root = col([
    header,
    row(gap([cpu_card(), mem_card(), batt_card()]), mods=["fillMaxWidth", {"height": 196}], v="top"),
    row(gap([dev_card(), disk_card(), net_card()]), mods=["fillMaxWidth", {"height": 176}], v="top"),
    row(gap([procs_card(), wx_card()]), mods=["fillMaxWidth", {"weight": 1}], v="top"),
], mods=["fillMaxSize", {"background": BG}, {"padding": 16}], spaced=12)

# Declare every referenced variable, typed by its Shape.
variables = []
for name in sorted(used):
    if name not in types:
        sys.exit(f"{name}: not a field of any bound Shape")
    if types[name] == "string":
        variables.append({"name": name, "type": "string", "value": "…" if not name.endswith("_err") else "",
                          "export": True})
    else:
        variables.append({"name": name, "value": 0, "export": True})

doc = {"header": {"apiLevel": 7, "width": W, "height": H, "profiles": 513,
                  "contentDescription": "Kobento Taps: Mac system dashboard"},
       "root": [{"global": [{"resources": {"variables": variables}}]}, root]}

out_json = os.path.join(HERE, "dashboard.json")
out_rc = os.path.join(HERE, "dashboard.rc")
with open(out_json, "w") as f:
    json.dump(doc, f, indent=1, ensure_ascii=False)
subprocess.check_call([NODE, JSON2RC, out_json, out_rc])
print(f"{out_rc}: {len(variables)} named variables, {os.path.getsize(out_rc)} bytes")
