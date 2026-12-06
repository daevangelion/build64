# SPDX-License-Identifier: MIT
"""Observables of SCREEN EDGE X and Y (docs/design/render.md 6.3: the whole
picture sized on the television by the VI), loaded by test/run/scene.py
--checks: test/scenes/m8-screenedge-*.route, m8-hires-menu.route.

    observe vi-edge STEP...
        one STEP per `at T shot` of the scene, in order: X/Y (0..6 each),
        or one number for both: the cart's `vi:` log line of each picture
        (plat/n64/sys.c sys_shot: the VI's registers as it holds them)
        shows the output area the steps ask for on NTSC, 640 * X / 60 dots
        off the left and the right and 480 * Y / 60 half-lines off the top
        and the bottom of the preset's (108, 35)-(748, 515) (6/6: 512x384
        dots; at equal steps 4:3 to within 0.3%), its X and Y scales the
        picture's size (the shot's) into that area as the SDK sets them,
        and the VI's filter bilinear (AA mode 2) with borders, none (3)
        without. The host has no VI: nothing to check there.
    observe vi-edge-still A B
        pictures A and B (shot names), the same screen over a paused game
        at two steps: they differ, and only within one band of at most
        BAND rows (the selected row, whose value and pulse change): the
        frame buffer is the same at every step. The 2D inset that the
        option was before (titles, banners and the HUD moved 3 rows a
        step) fails it.
Write vi-edge.txt beside the scene's artifacts.
"""
import re

from PIL import Image, ImageChops

# NTSC preset display area (half-lines vertically) and the 4:3 aspect.
X0, WIDTH, Y0, HEIGHT = 108, 640, 35, 480
BAND = 24
LINE = re.compile(r"^vi: h_video=([0-9a-f]{8}) v_video=([0-9a-f]{8}) x_scale=([0-9a-f]{3}) y_scale=([0-9a-f]{3}) aa=(\d)$", re.M)


def scale(source, dots):
    return (1024 * source + dots // 2) // dots


def step_pair(arg):
    m = re.fullmatch(r"([0-6])(?:/([0-6]))?", arg)
    if not m:
        raise ValueError(f"vi-edge: step {arg!r} is not X/Y or one step, 0..6")
    return int(m[1]), int(m[2] if m[2] is not None else m[1])


def observe_vi_edge(ctx, args):
    steps = [step_pair(a) for a in args]
    if not steps:
        raise ValueError("vi-edge: one STEP per shot")
    names = list(ctx["meta"].get("shots", []))
    if len(steps) != len(names):
        raise ValueError(f"vi-edge: {len(steps)} steps for {len(names)} shots")
    if not ctx["cart"]:
        ctx["results"]["vi-edge"] = "host-no-vi"
        return
    lines = LINE.findall(ctx["log"])
    if len(lines) != len(names):
        raise ValueError(f"vi-edge: {len(lines)} vi: lines for {len(names)} shots")
    report, bad = [], []
    for name, (sx, sy), shot, line in zip(names, steps, ctx["shots"], lines):
        h, v, xs, ys, aa = int(line[0], 16), int(line[1], 16), int(line[2], 16), int(line[3], 16), int(line[4])
        x0, x1, y0, y1 = h >> 16 & 0x3FF, h & 0x3FF, v >> 16 & 0x3FF, v & 0x3FF
        fw, fh = Image.open(shot).size
        lr, ud = WIDTH * sx // 60, HEIGHT * sy // 60
        want = (X0 + lr, X0 + WIDTH - lr, Y0 + ud, Y0 + HEIGHT - ud)
        want_xs = scale(fw, want[1] - want[0])
        if not sx | sy and fw == 320:
            want_xs = 0x201                 # the SDK's NTSC 320-wide unfiltered workaround
        want_ys, want_aa = scale(fh, (want[3] - want[2]) // 2), 2 if sx | sy else 3
        aspect = (x1 - x0) / (y1 - y0) * 3 / 4
        report.append(f"{name}: step={sx}/{sy} area=({x0},{y0})-({x1},{y1}) {x1 - x0}x{y1 - y0} aspect/4:3={aspect:.4f} "
                      f"x_scale={xs:#x} y_scale={ys:#x} aa={aa} picture={fw}x{fh}")
        if (x0, x1, y0, y1) != want or xs != want_xs or ys != want_ys or aa != want_aa or \
           (sx == sy and abs(aspect - 1) > 0.003):
            bad.append(f"{name}: step {sx}/{sy} wants ({want[0]},{want[2]})-({want[1]},{want[3]}) x_scale={want_xs:#x} "
                       f"y_scale={want_ys:#x} aa={want_aa}")
    (ctx["artifacts"] / "vi-edge.txt").write_text("\n".join(report) + "\n")
    ctx["results"]["vi-edge"] = ",".join(f"{s[0]}/{s[1]}:{w}" for s, w in zip(steps, (r.split(" ")[3] for r in report)))
    if bad:
        raise ValueError("vi-edge: " + "; ".join(bad) + " | got: " + "; ".join(report))


def observe_vi_edge_still(ctx, args):
    if len(args) != 2:
        raise ValueError("vi-edge-still: A B")
    names = list(ctx["meta"].get("shots", []))
    shots = dict(zip(names, ctx["shots"]))
    if args[0] not in shots or args[1] not in shots:
        raise ValueError(f"vi-edge-still: pictures {sorted(shots)}")
    a, b = Image.open(shots[args[0]]).convert("RGB"), Image.open(shots[args[1]]).convert("RGB")
    box = ImageChops.difference(a, b).getbbox()
    if box is None:
        raise ValueError(f"vi-edge-still: {args[0]} and {args[1]} are the same picture")
    rows = box[3] - box[1]
    ctx["results"]["vi-edge-still"] = f"rows={box[1]}..{box[3] - 1}"
    with open(ctx["artifacts"] / "vi-edge.txt", "a") as out:
        out.write(f"still {args[0]} {args[1]}: differ in x {box[0]}..{box[2] - 1}, rows {box[1]}..{box[3] - 1}\n")
    if rows > BAND:
        raise ValueError(f"vi-edge-still: {args[0]} and {args[1]} differ over rows {box[1]}..{box[3] - 1} "
                         f"({rows} > {BAND}): the picture moved with the step")


CHECKS = {"vi-edge": observe_vi_edge, "vi-edge-still": observe_vi_edge_still}
