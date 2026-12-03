#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Comparison sheets for the M1 gate: host, cart and oracle pictures of one
pose side by side (docs/architecture.md 9.6: pictures are judged by eye).

    m1-sheet.py --route test/scenes/m1-e1m1.route --out DIR
        [--host DIR] [--cart DIR] [--fixtures DIR] [--scale 2]

--host: directory with the host run's pose-NN.ppm (boot-NN.ppm);
--cart: directory with the cart run's ares-test-NNNN.ppm, in pose order.
The oracle picture is the 640x480 capture (square pixels, the same view as
the cart's 320x240) reduced by two. A missing column is drawn grey. The
sheets are derived from game data: they go under $B64_WORK/evidence,
never into the repository.
"""
import argparse
import importlib.util
import os
import pathlib
import sys

from PIL import Image, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parents[2]
B64_WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
W, H = 320, 240


def load(path):
    if path is None or not path.is_file():
        return None
    return Image.open(path).convert("RGB")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--route", required=True, type=pathlib.Path)
    ap.add_argument("--host", type=pathlib.Path)
    ap.add_argument("--cart", type=pathlib.Path)
    ap.add_argument("--fixtures", type=pathlib.Path, default=B64_WORK / "fixtures")
    ap.add_argument("--out", required=True, type=pathlib.Path)
    ap.add_argument("--scale", type=int, default=2)
    ns = ap.parse_args()
    spec = importlib.util.spec_from_file_location("routec", ROOT / "tools/routec/routec.py")
    routec = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(routec)
    meta, _ = routec.parse(ns.route)
    shots = [p for p in meta["poses"] if p["shot"]]
    host = sorted(ns.host.glob("*-[0-9][0-9].ppm")) if ns.host else []
    cart = sorted(ns.cart.glob("ares-test-*.ppm")) if ns.cart else []
    ns.out.mkdir(parents=True, exist_ok=True)
    made = 0
    for index, pose in enumerate(shots):
        oracle = load(ns.fixtures / "pic" / meta["map"] / f"{pose['name']}-640x480.png")
        columns = [("host", load(host[index]) if index < len(host) else None),
                   ("cart (ares, 4 MiB)", load(cart[index]) if index < len(cart) else None),
                   ("oracle", oracle.resize((W, H), Image.BOX) if oracle else None)]
        sheet = Image.new("RGB", (3 * W + 4 * 4, H + 22 + 4), (24, 24, 24))
        draw = ImageDraw.Draw(sheet)
        for column, (label, picture) in enumerate(columns):
            x = 4 + column * (W + 4)
            draw.text((x + 2, 4), f"{meta['scene']} {pose['name']}: {label}", fill=(230, 230, 230))
            if picture is None:
                draw.rectangle((x, 22, x + W - 1, 22 + H - 1), fill=(64, 64, 64))
            else:
                sheet.paste(picture.resize((W, H)) if picture.size != (W, H) else picture, (x, 22))
        if ns.scale > 1:
            sheet = sheet.resize((sheet.width * ns.scale, sheet.height * ns.scale), Image.NEAREST)
        sheet.save(ns.out / f"{meta['scene']}-{pose['name']}.png")
        made += 1
    print(f"m1-sheet: {made} sheets in {ns.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
