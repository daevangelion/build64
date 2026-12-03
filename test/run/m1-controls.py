#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Negative controls of the M1 gate (docs/architecture.md 9.7): the
production path, given a wrong pack, fails for the stated reason.

    m1-controls.py --build DIR [--map e1m1] [--snapshot SNAP]

Each control cooks a pack that is wrong in one way (tools/cook/n64_pack.py
--break), builds the host engine with it and runs the map scene; the run
must end in a fatal error naming the reason:
  map-version     the map section has another format version
  missing-tile    the tile store lacks a tile the map names
  no-map          the pack has no such map
  no-pack         the ROM carries no pack at all
  lz-stored       a stored byte of the compressed map core flipped: its
                  check word refuses it before decoding
  lz-stream       the core's stream names a match before its first byte
                  (check words recomputed): the decoder refuses it
  lz-raw          a literal of the core's stream flipped (check words
                  recomputed): the decoded bytes' check word refuses it

With --ares the three lz controls also run on the cart (ares at 4 MiB) in
a test build (B64_TEST=1), which checks the decoded bytes as the host does;
a shipping cart checks the stored bytes only (docs/formats/n64-pack.md 4).
"""
import argparse
import os
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]


def run(args, **kwargs):
    return subprocess.run(list(map(str, args)), cwd=ROOT, capture_output=True, text=True, **kwargs)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build", required=True, type=pathlib.Path)
    ap.add_argument("--map", default="e1m1")
    ap.add_argument("--snapshot")
    ap.add_argument("--tile", default="110", help="a tile the map draws (missing-tile control)")
    ap.add_argument("--ares", action="store_true", help="also run the lz controls on ares in a test build")
    ns = ap.parse_args()
    route = ROOT / f"test/scenes/m1-{ns.map}.route"
    controls = (("map-version", ["--break", "map-version"], f"map: {ns.map} has format version"),
                ("missing-tile", ["--break", f"missing-tile={ns.tile}"], f"needs tile {ns.tile}, which the tile store does not hold"),
                ("no-map", ["--break", f"no-map={ns.map}"], f"the pack has no map {ns.map}"),
                ("no-pack", None, f"map {ns.map} needs a pack and this ROM has none"),
                ("lz-stored", ["--break", "lz-stored"], "pack: section 256 check word"),
                ("lz-stream", ["--break", "lz-stream"], "pack: section 256 compressed stream refused (-5)"),
                ("lz-raw", ["--break", "lz-raw"], "pack: section 256 decoded check word"))
    failed = 0
    for name, extra, reason in controls:
        build = ns.build / f"control-{name}"
        build.mkdir(parents=True, exist_ok=True)
        pack = ""
        if extra is not None:
            pack = build / "control.pack"
            cook = ["python3", "-m", "tools.cook.n64_pack", "--maps", ns.map, "-o", pack] + extra
            if ns.snapshot:
                cook += ["--snapshot", f"{ns.map}={ns.snapshot}"]
            result = run(cook)
            if result.returncode:
                raise SystemExit(f"m1-controls: cook for {name} failed: {result.stderr}")
        env = dict(os.environ, B64_PACK=str(pack))
        result = run(["make", "--no-print-directory", f"BUILD_DIR={build}", f"SCENE={route}", "host"], env=env)
        if result.returncode:
            raise SystemExit(f"m1-controls: build for {name} failed: {result.stdout[-2000:]}{result.stderr[-2000:]}")
        rbc = build / "scene.rbc"
        run(["python3", "tools/routec/routec.py", route, "-o", rbc]).check_returncode()
        result = run([build / "host/b64-host", "--cart", build / "build64.z64", "--route", rbc], timeout=60)
        if result.returncode != 1 or reason not in result.stderr:
            print(f"m1-controls FAIL {name}: exit {result.returncode}, stderr {result.stderr.strip()[-300:]!r}")
            failed += 1
        else:
            print(f"m1-controls {name}: refused as expected ({result.stderr.strip().splitlines()[-1]})")
        if ns.ares and name.startswith("lz-"):
            cart = ns.build / f"control-{name}-cart"
            result = run(["make", "--no-print-directory", f"BUILD_DIR={cart}", f"SCENE={route}", "B64_TEST=1", "rom"],
                         env=env)
            if result.returncode:
                raise SystemExit(f"m1-controls: cart build for {name} failed: {result.stdout[-2000:]}{result.stderr[-2000:]}")
            out = cart / "ares"
            log = out / "engine.log"
            log.unlink(missing_ok=True)
            result = run([ROOT / "test/run/ares.sh", out, cart / "build64.z64", log, "120"], timeout=900)
            text = log.read_text(errors="replace") if log.is_file() else ""
            if result.returncode in (0, 124, 75, 2) or reason not in text:
                print(f"m1-controls FAIL {name} (cart, test build): exit {result.returncode}, log {text.strip()[-300:]!r}")
                failed += 1
            else:
                line = next(l for l in text.splitlines() if reason in l)
                print(f"m1-controls {name} (cart, test build): refused as expected ({line.strip()})")
    if failed:
        return 1
    print(f"m1-controls PASS ({len(controls)} wrong packs refused for the stated reason"
          f"{', the lz controls also on the cart' if ns.ares else ''})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
