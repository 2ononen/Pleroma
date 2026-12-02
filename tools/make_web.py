#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""PLEROMA: build the browser version. Compiles core/ (through web/web.c) to WebAssembly with clang, then writes
docs/index.html: one self-contained page (GitHub Pages serves it from main /docs).

    python3 -I tools/make_web.py          # needs clang with the wasm32 target, and wasm-ld (lld)
"""
import base64
import os
import subprocess
import sys

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.makedirs(os.path.join(root, "build", "web"), exist_ok=True)
wasm = os.path.join(root, "build", "web", "pleroma.wasm")
cmd = ["clang", "--target=wasm32", "-O2", "-ffreestanding", "-nostdlib", "-Wl,--no-entry", "-Wl,--export-dynamic",
       "-Wl,--initial-memory=1048576", "-Wl,-z,stack-size=65536", "-Wdouble-promotion", "-Werror=double-promotion",
       "-I" + os.path.join(root, "web", "include"), "-I" + os.path.join(root, "core"),
       "-o", wasm, os.path.join(root, "web", "web.c")]
r = subprocess.run(cmd)
if r.returncode:
    sys.exit("clang failed: it needs the wasm32 target and wasm-ld (apt install clang lld)")
data = open(wasm, "rb").read()
page = open(os.path.join(root, "web", "template.html"), encoding="utf-8").read()
assert "%%WASM%%" in page
page = page.replace("%%WASM%%", base64.b64encode(data).decode())
out = os.path.join(root, "docs", "index.html")
open(out, "w", encoding="utf-8").write(page)
print("docs/index.html: %d KB (wasm %d KB)" % (len(page) // 1024, len(data) // 1024))
