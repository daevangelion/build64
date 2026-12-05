# SPDX-License-Identifier: MIT
"""Observable of test/scenes/m8-doorslab-e1m1.route (docs/specs/
build-render.md 9.4), loaded by test/run/scene.py --checks.

    observe doorslab   the first 12 poses come in pairs (a door sector as
                       the view's, then corridor 55 from the same camera):
                       every pose drew polygons, the door pose's 3D view is
                       at most 20% black (55's ceiling hole leaves a black
                       band of about 11%), and each pair's pictures are equal
                       below row 90 (the oracle's pairs are equal in every
                       pixel; above row 90 corridor 55's ceiling still has
                       the hole its cooked polygons leave where the doors
                       stood open, build-render.md 1.1, which the door
                       pose's ceiling covers). A view sector with no height
                       drew nothing before the rule: a black view.
"""
import re

FIELDS = re.compile(r"(\w+)=(\d+)")
PAIRS = 6
VIEW_ROWS = 200     # the 3D view above the status bar
FROM_ROW = 90       # below the ceilings
BLACK = 0.20


def pixels(path):
    data = path.read_bytes()
    parts, at = [], 0
    while len(parts) < 4:   # P6, width, height, maxval
        while data[at:at + 1].isspace():
            at += 1
        end = at
        while not data[end:end + 1].isspace():
            end += 1
        parts.append(data[at:end])
        at = end
    width, height = int(parts[1]), int(parts[2])
    return width, height, data[at + 1:]


def observe_doorslab(ctx, args):
    poses = {}
    for line in ctx["log"].splitlines():
        if line.startswith("pose: "):
            values = {k: int(v) for k, v in FIELDS.findall(line)}
            poses[values["index"]] = values
    shots = ctx["shots"]
    if len(shots) < 2 * PAIRS:
        raise ValueError(f"{len(shots)} pictures, expected at least {2 * PAIRS}")
    report = []
    for index in range(2 * PAIRS):
        if poses.get(index, {}).get("polygons", 0) == 0:
            raise ValueError(f"pose {index}: no polygon drawn (sectors={poses.get(index, {}).get('sectors')}): a black view")
    for pair in range(PAIRS):
        a, b = shots[2 * pair], shots[2 * pair + 1]
        wa, ha, pa = pixels(a)
        wb, hb, pb = pixels(b)
        if (wa, ha) != (wb, hb):
            raise ValueError(f"pair {pair}: picture sizes differ")
        rows = min(VIEW_ROWS, ha)
        black = sum(1 for i in range(0, wa * rows * 3, 3) if pa[i:i + 3] == b"\0\0\0") / (wa * rows)
        differ = sum(1 for i in range(wa * FROM_ROW * 3, wa * rows * 3, 3) if pa[i:i + 3] != pb[i:i + 3])
        report.append(f"pair {pair}: door view black {black:.4f}; {differ} pixels differ below row {FROM_ROW}")
        if black > BLACK:
            raise ValueError(f"pair {pair} ({a.name}): {black:.4f} of the door view is black")
        if differ:
            raise ValueError(f"pair {pair} ({a.name} against {b.name}): {differ} pixels differ below row {FROM_ROW}")
    (ctx["artifacts"] / "doorslab.txt").write_text("\n".join(report) + "\n")
    ctx["results"]["doorslab"] = "pairs-ok"


CHECKS = {"doorslab": observe_doorslab}
