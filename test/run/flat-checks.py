# SPDX-License-Identifier: MIT
"""Observables of floor and ceiling scenes against oracle pictures, loaded
by test/run/scene.py --checks.

    observe oracle-bands POSE FIXTURE [POSE FIXTURE ...]
        the picture of each named shot pose against the oracle picture
        FIXTURE (relative to $B64_FIXTURES, default $B64_WORK/fixtures;
        320x200, the original's frame, scaled to ours): both are reduced to
        80x60 luminance by box averaging and compared in three bands, the
        top fifth (ceilings), the middle and the bottom quarter (floors).
        Each band's mean absolute difference must stay at most LIMIT.

LIMIT is set from test/scenes/flat-doors-e1m1.route on the host: with the
floors cut from the live points (flatlive.c) the worst band is 3.0; with
the cooked polygons over the closed doors 4.4 (pose b, floor) and 12.9
(pose c, floor). Writes oracle-bands.txt beside the scene's artifacts.
"""
import os
import pathlib

from PIL import Image

LIMIT = 3.5
BANDS = (("ceiling", 0, 12), ("middle", 12, 45), ("floor", 45, 60))


def luminance(path):
    image = Image.open(path).convert("L").resize((80, 60), Image.BOX)
    return image.load()


def observe_bands(ctx, args):
    if not args or len(args) % 2:
        raise ValueError("oracle-bands: POSE FIXTURE pairs")
    work = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
    fixtures = pathlib.Path(os.environ.get("B64_FIXTURES", work / "fixtures"))
    names = [pose["name"] for pose in ctx["meta"]["poses"] if pose["shot"]]
    shots = dict(zip(names, ctx["shots"]))
    lines, worst, failed = [], 0.0, []
    for pose, fixture in zip(args[0::2], args[1::2]):
        if pose not in shots:
            raise ValueError(f"oracle-bands: no picture of pose {pose}")
        ours, oracle = luminance(shots[pose]), luminance(fixtures / fixture)
        values = []
        for band, y0, y1 in BANDS:
            mean = sum(abs(ours[x, y] - oracle[x, y]) for y in range(y0, y1) for x in range(80)) / ((y1 - y0) * 80)
            values.append(f"{band}={mean:.1f}")
            worst = max(worst, mean)
            if mean > LIMIT:
                failed.append(f"{pose} {band} {mean:.1f}")
        lines.append(f"pose={pose} fixture={fixture} " + " ".join(values))
    (ctx["artifacts"] / "oracle-bands.txt").write_text("\n".join(lines) + "\n")
    ctx["results"]["oracle-bands-worst"] = f"{worst:.1f}"
    if failed:
        raise ValueError(f"oracle-bands: over {LIMIT}: " + ", ".join(failed))


CHECKS = {"oracle-bands": observe_bands}
