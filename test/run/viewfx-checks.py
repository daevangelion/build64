#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""View effects checks (test/scenes/viewfx-test-e1m1.route) for
test/run/scene.py --checks:

    observe viewfx    the scene's pictures (none, messages, water, sewer,
                      beast, tint, tilt, all, after) are copied to NAME.ppm;
                      their `play: shot` lines to shots.json; then:
                      - tint rectangles in the command stream: 1 for beast
                        (palette 2's fitted rectangle), tint and all, 0 for
                        the others;
                      - base palettes against none: water bluer (B/R up),
                        sewer yellower (B/R down), beast redder (R/G up);
                      - tint against none: red mean up, green and blue down;
                      - the message lines (x 0..159, y 5..42): messages and
                        all differ from after there; below the test game's
                        own text line (y 14..42, none draws it, the other
                        steps do not) after does not differ from none by
                        more than a tenth of that;
                      - tilt against none: most pixels differ.

As a program, the same checks on a scene's artifacts directory (exit 1 on
failure); `--swap A B` exchanges two pictures first, the negative control
(e.g. `--swap tint none` must fail):

    viewfx-checks.py DIR [--swap A B]
"""
import json
import pathlib
import re
import shutil
import sys

import numpy as np

SHOT = re.compile(r"^play: shot (\d+) tick (\d+) frame_us=(\d+) triangles=(\d+) uploads=(\d+) palettes=(\d+) tints=(\d+) "
                  r"command_bytes=(\d+)$", re.M)
NAMES = ("none", "messages", "water", "sewer", "beast", "tint", "tilt", "all", "after")
TINTS = {"beast": 1, "tint": 1, "all": 1}
MESSAGE_AREA = (slice(5, 43), slice(0, 160))
BELOW_TEXT = (slice(14, 43), slice(0, 160))


def ppm(path):
    """The picture in the engine's 320x240 pixels: an Expansion Pak screen
    (640x240 or 640x400; architecture D27) sampled at the screen pixel each
    engine pixel's top left falls in."""
    data = pathlib.Path(path).read_bytes()
    parts = data.split(maxsplit=4)
    if parts[0] != b"P6":
        raise ValueError(f"{path}: not a P6 picture")
    w, h = int(parts[1]), int(parts[2])
    if (w, h) not in ((320, 240), (640, 240), (640, 400)):
        raise ValueError(f"{path}: a {w}x{h} picture")
    picture = np.frombuffer(parts[4][:w * h * 3], np.uint8).reshape(h, w, 3)
    return picture[np.arange(240) * h // 240][:, np.arange(320) * w // 320].astype(np.float64)


def judge(pictures, shots):
    """A list of failures (empty: pass) and the numbers measured."""
    bad, numbers = [], {}
    for name in NAMES:
        if name not in pictures:
            bad.append(f"picture {name} missing")
    if bad:
        return bad, numbers
    for name, line in shots.items():
        want = TINTS.get(name, 0)
        if line["tints"] != want:
            bad.append(f"{name}: {line['tints']} tint rectangles, expected {want}")
    mean = {n: p.reshape(-1, 3).mean(axis=0) for n, p in pictures.items()}
    numbers["mean"] = {n: [round(float(v), 1) for v in m] for n, m in mean.items()}
    r, g, b = mean["none"]
    ratio = lambda m, i, j: m[i] / max(m[j], 1.0)
    if not ratio(mean["water"], 2, 0) > 1.1 * ratio(mean["none"], 2, 0):
        bad.append("water: not bluer than none")
    if not ratio(mean["sewer"], 2, 0) < 0.7 * ratio(mean["none"], 2, 0):
        bad.append("sewer: not yellower than none")
    if not ratio(mean["beast"], 0, 1) > 1.1 * ratio(mean["none"], 0, 1):
        bad.append("beast: not redder than none")
    t = mean["tint"]
    if not (t[0] > r + 20 and t[1] < g and t[2] < b):
        bad.append(f"tint: mean {t.round(1).tolist()} against none {mean['none'].round(1).tolist()}")
    area = lambda n, a=MESSAGE_AREA: pictures[n][a]
    shown = np.abs(area("messages") - area("after")).sum(axis=2) > 24
    shown_all = np.abs(area("all") - area("after")).sum(axis=2) > 24
    left = np.abs(area("after", BELOW_TEXT) - area("none", BELOW_TEXT)).sum(axis=2) > 24
    numbers["message_pixels"] = int(shown.sum())
    numbers["after_pixels"] = int(left.sum())
    if shown.sum() < 200 or shown_all.sum() < 200:
        bad.append(f"messages: {int(shown.sum())} / {int(shown_all.sum())} pixels of message lines")
    if left.sum() * 10 > shown.sum():
        bad.append(f"after: {int(left.sum())} pixels still differ from none in the message area")
    moved = (np.abs(pictures["tilt"] - pictures["none"]).sum(axis=2) > 24).mean()
    numbers["tilt_moved"] = round(float(moved), 3)
    if moved < 0.5:
        bad.append(f"tilt: only {moved:.0%} of the pixels differ from none")
    return bad, numbers


def shot_lines(log, names):
    out = {}
    for m in SHOT.finditer(log):
        index = int(m[1])
        if index < len(names):
            keys = ("tick", "frame_us", "triangles", "uploads", "palettes", "tints", "command_bytes")
            out[names[index]] = dict(zip(keys, (int(v) for v in m.groups()[1:])))
    return out


def observe_viewfx(ctx, args):
    if args:
        raise ValueError("viewfx takes no operands")
    names = ctx["meta"].get("shots", [])
    if list(names) != list(NAMES) or len(ctx["shots"]) != len(names):
        raise ValueError(f"viewfx: pictures {names} ({len(ctx['shots'])} taken), expected {list(NAMES)}")
    pictures = {}
    for name, picture in zip(names, ctx["shots"]):
        shutil.copyfile(picture, ctx["artifacts"] / f"{name}.ppm")
        pictures[name] = ppm(picture)
    shots = shot_lines(ctx["log"], names)
    (ctx["artifacts"] / "shots.json").write_text(json.dumps(shots, indent=1) + "\n")
    if len(shots) != len(names):
        raise ValueError(f"viewfx: {len(shots)} `play: shot` lines for {len(names)} pictures")
    bad, numbers = judge(pictures, shots)
    for name in names:
        ctx["results"][f"viewfx-{name}-frame-us"] = shots[name]["frame_us"]
        ctx["results"][f"viewfx-{name}-palettes"] = shots[name]["palettes"]
    ctx["results"]["viewfx-message-pixels"] = numbers.get("message_pixels", 0)
    if bad:
        raise ValueError("viewfx: " + "; ".join(bad))


CHECKS = {"viewfx": observe_viewfx}


def main(argv):
    if len(argv) not in (1, 4) or (len(argv) == 4 and argv[1] != "--swap"):
        print(__doc__, file=sys.stderr)
        return 2
    root = pathlib.Path(argv[0])
    pictures = {n: ppm(root / f"{n}.ppm") for n in NAMES if (root / f"{n}.ppm").is_file()}
    shots = json.loads((root / "shots.json").read_text())
    if len(argv) == 4:
        a, b = argv[2], argv[3]
        pictures[a], pictures[b] = pictures[b], pictures[a]
        shots[a], shots[b] = shots[b], shots[a]
    bad, numbers = judge(pictures, shots)
    print(numbers)
    for line in bad:
        print("viewfx FAIL:", line)
    if not bad:
        print("viewfx PASS")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
