#!/usr/bin/env python3
"""Builds tests/rc/gauge.rc: a RemoteCompose document bound to the rc-gauge Tap (instance t).

It declares t.f, t.g and t.s (what the Tap sends) and three derived floats, sweep, shape and
trig, whose values are the Tap's rc: words lowered to RC expressions over @t.f and @t.g. The
RC tests (tests/rc_tests.cpp, java RcTest) set t.f and t.g from the Tap's frames and compare
the document's sweep/shape/trig with the Tap's vm_sweep/vm_shape/vm_trig.

Needs build-core/tapc, node, and ../kobento-tools/json2rc.
"""
import json
import os
import shutil
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
TAPC = os.path.join(ROOT, "build-core", "tapc")
JSON2RC = os.path.abspath(os.path.join(ROOT, "..", "kobento-tools", "json2rc", "build", "cli.js"))
NODE = os.environ.get("KOBENTO_NODE") or shutil.which("node")


def lower(word, **inputs):
    args = [TAPC, "lower", os.path.join(HERE, "gauge", "words.fs"), word] + [f"{k}={v}" for k, v in inputs.items()]
    return subprocess.check_output(args, text=True).strip()


derived = {
    "sweep": lower("sweep", pct="@t.f"),
    "shape": lower("shape", a="@t.f", b="@t.g"),
    "trig": lower("trig", x="@t.f", y="@t.g"),
}
variables = [
    {"name": "t.f", "value": 0, "export": True},
    {"name": "t.g", "value": 0, "export": True},
    {"name": "t.s", "type": "string", "value": "-", "export": True},
] + [{"name": k, "value": v, "export": True} for k, v in derived.items()]

doc = {"header": {"apiLevel": 7, "width": 320, "height": 120, "profiles": 513,
                  "contentDescription": "Tap RC parity test"},
       "root": [{"global": [{"resources": {"variables": variables}}]},
                {"column": {"modifiers": ["fillMaxSize", {"padding": 8}], "children": [
                    {"text": {"text": "@t.s", "fontSize": 16, "color": "#FF000000"}},
                    {"text": {"text": {"type": "textFromFloat", "value": "@sweep", "before": 3, "after": 2},
                              "fontSize": 16, "color": "#FF000000"}},
                ]}}]}

out_json = os.path.join(HERE, "gauge.json")
with open(out_json, "w") as f:
    json.dump(doc, f, indent=1)
subprocess.check_call([NODE, JSON2RC, out_json, os.path.join(HERE, "gauge.rc")])
for k, v in derived.items():
    print(f"{k} = {v}")
