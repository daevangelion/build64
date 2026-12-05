#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The PC build against the host's software back end (plat/sdl, docs/BUILDING.md 7).

Runs one play scene (default test/scenes/pc-e1m1.route) through
BUILD/host/b64-host and BUILD/pc/b64-pc (SDL_VIDEODRIVER=offscreen unless
set) on BUILD/build64.z64, checks that both logged the same game state
hashes, compares the pictures taken at the scene's shots at 320x240 (mean
absolute difference per band R, G, B in 0..255, and the share of pixels
off by more than 24 in a band), writes a contact sheet (host row over PC
row, then the PC at --big) and times the PC's frames at each --res
(`pc-frames:` lines, the GPU waited for at every frame).

  test/run/pc-compare.py --build DIR [--route FILE] [--out DIR] [--res 640x480 --res 1280x960]
"""
import argparse
import os
import pathlib
import re
import subprocess
import sys

import numpy
from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parents[2]


def run(command, log, env=None):
    with open(log, "w") as f:
        result = subprocess.run([str(c) for c in command], stdout=f, stderr=subprocess.STDOUT, env=env, timeout=3600)
    if result.returncode:
        sys.exit(f"pc-compare: {command[0]} failed ({result.returncode}), see {log}")
    return pathlib.Path(log).read_text(errors="replace")


def hashes(text):
    return re.findall(r"^tick (\d+) ([0-9a-f]+)$", text, re.M)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", required=True, type=pathlib.Path)
    ap.add_argument("--route", default=ROOT / "test/scenes/pc-e1m1.route", type=pathlib.Path)
    ap.add_argument("--out", type=pathlib.Path)
    ap.add_argument("--res", action="append", default=[])
    ap.add_argument("--big", default="1280x960")
    ap.add_argument("--keep-host", action="store_true", help="reuse OUT's host pictures and log (same build and route)")
    ns = ap.parse_args()
    out = ns.out or ns.build / "pc-compare"
    for d in ("host", "pc", "big"):
        (out / d).mkdir(parents=True, exist_ok=True)
    rbc = out / "scene.rbc"
    subprocess.run([sys.executable, ROOT / "tools/routec/routec.py", ns.route, "-o", rbc], check=True)
    rom, host, pc = ns.build / "build64.z64", ns.build / "host/b64-host", ns.build / "pc/b64-pc"
    env = dict(os.environ)
    env.setdefault("SDL_VIDEODRIVER", "offscreen")
    pc_args = [pc, "--cart", rom, "--route", rbc, "--nosound", "--finish"]
    if ns.keep_host and (out / "host.log").is_file():
        host_log = (out / "host.log").read_text(errors="replace")
    else:
        host_log = run([host, "--cart", rom, "--route", rbc, "--shot", out / "host/shot.ppm"], out / "host.log")
    pc_log = run(pc_args + ["--res", "320x240", "--shot", out / "pc/shot.ppm"], out / "pc.log", env)
    big_log = run(pc_args + ["--res", ns.big, "--shot", out / "big/shot.ppm"], out / "big.log", env)
    for name, text in (("pc", pc_log), ("big", big_log)):
        if hashes(text) != hashes(host_log) or not hashes(text):
            sys.exit(f"pc-compare: {name} state hashes differ from the host's")
    print(f"state hashes: {len(hashes(host_log))} equal (host = pc = pc {ns.big})")
    shots = sorted((out / "host").glob("shot-*.ppm"))
    if not shots:
        sys.exit("pc-compare: no pictures")
    total = numpy.zeros(3)
    print("shot   meanR  meanG  meanB  >24")
    for s in shots:
        a = numpy.asarray(Image.open(s).convert("RGB"), dtype=numpy.int32)
        b = numpy.asarray(Image.open(out / "pc" / s.name).convert("RGB"), dtype=numpy.int32)
        d = numpy.abs(a - b)
        mean = d.reshape(-1, 3).mean(axis=0)
        total += mean
        far = (d.max(axis=2) > 24).mean() * 100
        print(f"{s.stem[5:]:5s} {mean[0]:6.2f} {mean[1]:6.2f} {mean[2]:6.2f} {far:5.1f}%")
    total /= len(shots)
    print(f"all   {total[0]:6.2f} {total[1]:6.2f} {total[2]:6.2f}")
    half = len(shots) // 2 or 1
    rows = [shots[:half], [out / "pc" / s.name for s in shots[:half]],
            shots[half:], [out / "pc" / s.name for s in shots[half:]]]
    tiles = [str(p) for row in rows for p in row]
    subprocess.run(["magick", "montage", *tiles, "-tile", f"{half}x{len(rows)}", "-geometry", "320x240+2+2",
                    out / "sheet.png"], check=True)
    bigs = sorted((out / "big").glob("shot-*.ppm"))
    subprocess.run(["magick", "montage", *map(str, bigs[::max(1, len(bigs) // 4)][:4]), "-tile", "2x2", "-geometry", "+2+2",
                    out / "sheet-big.png"], check=True)
    print(f"sheets: {out / 'sheet.png'} {out / 'sheet-big.png'}")
    for res in ns.res:
        text = run(pc_args + ["--res", res], out / f"time-{res}.log", env)
        line = re.search(r"^pc-frames: .*$", text, re.M)
        print(line.group(0) if line else f"pc-compare: no pc-frames line at {res}")


if __name__ == "__main__":
    main()
