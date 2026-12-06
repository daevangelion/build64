#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Host check of the Expansion Pak screens' framing (architecture D27): a
circle and a square in front of the camera, projected as the cart's RSP
projects them (plat/n64/rsp_gpu.S: x = centre + scale side / depth, y =
horizon - scale up / depth, quarter pixels, floored; the scale and centre
of each screen read from its XSCALE and YSCALE tables, the horizon moved
as plat/n64/gpu.c b64_gpu_rows moves it), on each screen of
plat/n64/display.c, then shown as the VI shows it on a 4:3 television
(640x480 lines: a 320-wide screen's pixels 2 across, a 240-row screen's 2
lines, the 400-row screen's 1.2 lines).

    test/run/aspect-check.py [--y-scale INT:FRAC]

Each shape is drawn so that it is round (square) on the 320x240 screen of
square pixels; on every screen its width and height on the television
must agree within 0.5%, and its centre and size match the 320x240
screen's within one line. --y-scale replaces the 400-row screen's y scale
(the negative control: 9:39322, the 480-row scale, must fail).
Exit 0 only when every shape passes on every screen.
"""
import argparse
import math
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
TV_W, TV_H = 640, 480


def tables():
    text = (ROOT / "plat/n64/rsp_gpu.S").read_text()
    xs = [int(v) for v in re.search(r"^XSCALE:\s*\.half\s*([-\d, ]+)$", text, re.M)[1].split(",")]
    ys = [int(v) for v in re.search(r"^YSCALE:\s*\.half\s*([-\d, ]+)$", text, re.M)[1].split(",")]
    # XSCALE: (-scale/128, centre) per sx; YSCALE: scale/128 as 16.16 per sy
    x = [(-xs[2 * k] * 128, xs[2 * k + 1]) for k in range(2)]
    y = [(ys[2 * k] + ys[2 * k + 1] / 65536) * 128 for k in range(2)]
    return x, y


def screens():
    text = (ROOT / "plat/n64/display.c").read_text()
    return [(int(w), int(h)) for w, h in re.findall(r"\{\.width=(\d+),\.height=(\d+)", text)]


def rows(v, sy):
    """plat/n64/gpu.c b64_gpu_rows."""
    if not sy:
        return v
    n = v * 5 + (-1 if v < 0 else 1)
    return int(n / 3)


def project(points, screen, x_tab, y_tab, y_scale=None):
    w, h = screen
    sx, sy = int(w > 320), int(h == 400)
    scale_x, centre_x = x_tab[sx]
    scale_y = y_scale if (y_scale is not None and sy) else y_tab[sy]
    horizon_q2 = rows(120 * 4, sy)
    out = []
    for side, up, depth in points:
        qx = math.floor(centre_x + scale_x * side / depth)
        qy = math.floor(horizon_q2 - scale_y * up / depth)
        # quarter pixels to television lines
        out.append((qx / 4 * TV_W / w, qy / 4 * TV_H / h))
    return out


def extent(tv):
    xs, ys = [p[0] for p in tv], [p[1] for p in tv]
    return (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2, max(xs) - min(xs), max(ys) - min(ys)


def shapes():
    depth = 1 << 20
    # round on the 320x240 screen: 160 side / depth across, 153.6 up / depth down
    k = 160 / 153.6
    r = 0.35 * depth
    circle = [(r * math.cos(t), r * k * math.sin(t), depth) for t in (i * math.pi / 180 for i in range(360))]
    square = [(sx * r, sy * r * k, depth) for sx in (-1, 1) for sy in (-1, 1)]
    return {"circle": circle, "square": square}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--y-scale", help="the 400-row screen's y scale as INT:FRAC (16.16 of scale/128)")
    ns = ap.parse_args()
    x_tab, y_tab = tables()
    y_scale = None
    if ns.y_scale:
        i, f = ns.y_scale.split(":")
        y_scale = (int(i) + int(f) / 65536) * 128
    bad = 0
    for name, points in shapes().items():
        ref = extent(project(points, (320, 240), x_tab, y_tab))
        for screen in screens():
            cx, cy, w, h = extent(project(points, screen, x_tab, y_tab, y_scale))
            ratio = w / h
            ok = abs(ratio - 1) <= 0.005 and abs(cx - ref[0]) <= 1 and abs(cy - ref[1]) <= 1 and \
                abs(w - ref[2]) <= 1 and abs(h - ref[3]) <= 1
            bad += not ok
            print(f"aspect {name} {screen[0]}x{screen[1]}: on the television {w:.1f} x {h:.1f} lines, "
                  f"width/height {ratio:.4f}, centre ({cx:.1f}, {cy:.1f}) against 320x240's "
                  f"({ref[0]:.1f}, {ref[1]:.1f}) {'ok' if ok else 'FAIL'}")
    print(f"aspect-check: {'FAIL' if bad else 'PASS'} ({bad} failed)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
