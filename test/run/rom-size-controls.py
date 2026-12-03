#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Negative control of the cart limit (docs/architecture.md 4.3, 9.7): a
pack that would end 16 bytes past the 64 MiB cart at its ROM offset
(tools/cook/n64_pack.py --break oversize) must stop `make rom` with the
cart limit named; the same cook without the filler must build.

    rom-size-controls.py --build DIR [--map e1m1]
"""
import argparse
import os
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
CART_BYTES, PACK_OFFSET = 64 * 1024 * 1024, 2 * 1024 * 1024


def run(args, **kwargs):
    return subprocess.run(list(map(str, args)), cwd=ROOT, capture_output=True, text=True, **kwargs)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build", required=True, type=pathlib.Path)
    ap.add_argument("--map", default="e1m1")
    ns = ap.parse_args()
    route = ROOT / f"test/scenes/m1-{ns.map}.route"
    for name, extra in (("fits", []), ("oversize", ["--break", "oversize"])):
        build = ns.build / f"rom-size-{name}"
        build.mkdir(parents=True, exist_ok=True)
        pack = build / "control.pack"
        result = run(["python3", "-m", "tools.cook.n64_pack", "--maps", ns.map, "-o", pack] + extra)
        if result.returncode:
            raise SystemExit(f"rom-size-controls: cook for {name} failed: {result.stderr}")
        size = pack.stat().st_size
        result = run(["make", "--no-print-directory", f"BUILD_DIR={build}", f"SCENE={route}", "rom"],
                     env=dict(os.environ, B64_PACK=str(pack)))
        output = result.stdout + result.stderr
        if name == "fits":
            rom = build / "build64.z64"
            if result.returncode or "rom-size: " not in output or rom.stat().st_size < PACK_OFFSET + size:
                raise SystemExit(f"rom-size-controls FAIL: the fitting ROM did not build: {output[-1500:]}")
            print(f"rom-size-controls fits: ROM {rom.stat().st_size} bytes (pack {size} at 2 MiB)")
        else:
            if PACK_OFFSET + size != CART_BYTES + 16:
                raise SystemExit(f"rom-size-controls FAIL: the oversize pack is {size} bytes")
            if result.returncode == 0 or "pack ends beyond the 64 MiB cart" not in output:
                raise SystemExit(f"rom-size-controls FAIL: a ROM 16 bytes past the cart was not refused: {output[-1500:]}")
            line = next(l for l in output.splitlines() if "64 MiB cart" in l)
            print(f"rom-size-controls oversize: refused as expected ({line.strip()})")
    print("rom-size-controls PASS (a pack ending 16 bytes past the cart stops the ROM build)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
