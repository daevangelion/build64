# SPDX-License-Identifier: MIT
"""Observables of SCREEN EDGE X and Y (docs/design/render.md 6.3: the HUD
and the text moved in from the screen's edges, the 3D view full), loaded
by test/run/scene.py --checks: test/scenes/m8-screenedge-*.route,
m8-hires-menu.route.

    observe hud-edge STEP...
        one STEP per `at T shot` of the scene, in order: X/Y (0..6 each),
        or one number for both. The engine's `hud:` line of each picture
        (engine/test/trace.c) shows that setting, and when message lines
        were drawn their leftmost screen column (msg_left, split views'
        lines at their place on the screen) is at least the inset across,
        max(B64_DRAW2D_MIN_X = 5, 320 * X / 60): clear of the columns the
        VI never shows (0-3) at 0/0 too.
    observe hud-moved A B [C D ...]
        pairs of pictures (shot names), the same screen at two settings:
        each pair differs (the HUD or text moved).
Writes hud-edge.txt beside the scene's artifacts.
"""
import re

from PIL import Image, ImageChops

MIN_X = 5
LINE = re.compile(r"^hud: shot (\d+) edge=(\d+),(\d+) msg_left=(-?\d+)$", re.M)


def step_pair(arg):
    m = re.fullmatch(r"([0-6])(?:/([0-6]))?", arg)
    if not m:
        raise ValueError(f"hud-edge: step {arg!r} is not X/Y or one step, 0..6")
    return int(m[1]), int(m[2] if m[2] is not None else m[1])


def observe_hud_edge(ctx, args):
    steps = [step_pair(a) for a in args]
    names = list(ctx["meta"].get("shots", []))
    if not steps or len(steps) != len(names):
        raise ValueError(f"hud-edge: {len(steps)} steps for {len(names)} shots")
    lines = LINE.findall(ctx["log"])
    if len(lines) != len(names):
        raise ValueError(f"hud-edge: {len(lines)} hud: lines for {len(names)} shots")
    report, bad = [], []
    for name, (sx, sy), line in zip(names, steps, lines):
        ex, ey, left = int(line[1]), int(line[2]), int(line[3])
        inset = max(MIN_X, 320 * sx // 60)
        report.append(f"{name}: step={sx}/{sy} edge={ex},{ey} msg_left={left} inset={inset}")
        if (ex, ey) != (sx, sy):
            bad.append(f"{name}: edge {ex},{ey}, the route set {sx}/{sy}")
        if 0 <= left < inset:
            bad.append(f"{name}: a message line begins at column {left}, inside the inset {inset}")
    (ctx["artifacts"] / "hud-edge.txt").write_text("\n".join(report) + "\n")
    ctx["results"]["hud-edge"] = ",".join(f"{s[0]}/{s[1]}:{line[3]}" for s, line in zip(steps, lines))
    if bad:
        raise ValueError("hud-edge: " + "; ".join(bad))


def observe_hud_moved(ctx, args):
    if not args or len(args) % 2:
        raise ValueError("hud-moved: A B [C D ...]")
    shots = dict(zip(ctx["meta"].get("shots", []), ctx["shots"]))
    got = []
    for a, b in zip(args[::2], args[1::2]):
        if a not in shots or b not in shots:
            raise ValueError(f"hud-moved: pictures {sorted(shots)}")
        box = ImageChops.difference(Image.open(shots[a]).convert("RGB"), Image.open(shots[b]).convert("RGB")).getbbox()
        if box is None:
            raise ValueError(f"hud-moved: {a} and {b} are the same picture")
        got.append(f"{a}/{b}:{','.join(map(str, box))}")
    ctx["results"]["hud-moved"] = ";".join(got)


CHECKS = {"hud-edge": observe_hud_edge, "hud-moved": observe_hud_moved}
