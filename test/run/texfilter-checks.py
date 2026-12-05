# SPDX-License-Identifier: MIT
"""Observable of test/scenes/m8-texfilter-e1m1.route (docs/design/render.md
5, Filtering; the TEXTURES option), loaded by test/run/scene.py --checks.

    observe texfilter SMOOTH SHARP FIXTURE
        the pictures of the shot poses SMOOTH and SHARP against the oracle
        picture FIXTURE (relative to $B64_FIXTURES, default
        $B64_WORK/fixtures; 320x200, the original's frame), ours
        scaled to 320x200 by box averaging, in luminance:
        - bands: as test/run/flat-checks.py's oracle-bands (80x60 box
          averages; top fifth, middle, bottom quarter; mean absolute
          difference): each at most LIMIT for both settings (the setting
          does not move the picture);
        - detail: the mean absolute difference of horizontally and
          vertically neighbouring pixels (the texels' hard edges), ours
          against the oracle's: SHARP's must be nearer the oracle's than
          SMOOTH's, and SHARP's must be the larger of the two.
        Writes texfilter.txt beside the scene's artifacts.
"""
import os
import pathlib

from PIL import Image

LIMIT = 12.0
BANDS = (("ceiling", 0, 12), ("middle", 12, 45), ("floor", 45, 60))


def grey(path):
    return Image.open(path).convert("L").resize((320, 200), Image.BOX)


def bands(ours, oracle):
    a, b = ours.resize((80, 60), Image.BOX).load(), oracle.resize((80, 60), Image.BOX).load()
    return [sum(abs(a[x, y] - b[x, y]) for y in range(y0, y1) for x in range(80)) / ((y1 - y0) * 80)
            for _, y0, y1 in BANDS]


def detail(image):
    p, (w, h) = image.load(), image.size
    total = sum(abs(p[x, y] - p[x + 1, y]) + abs(p[x, y] - p[x, y + 1]) for y in range(h - 1) for x in range(w - 1))
    return total / (2 * (w - 1) * (h - 1))


def observe_texfilter(ctx, args):
    if len(args) != 3:
        raise ValueError("texfilter: SMOOTH SHARP FIXTURE")
    work = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
    fixtures = pathlib.Path(os.environ.get("B64_FIXTURES", work / "fixtures"))
    names = [pose["name"] for pose in ctx["meta"]["poses"] if pose["shot"]]
    shots = dict(zip(names, ctx["shots"]))
    if args[0] not in shots or args[1] not in shots:
        raise ValueError(f"texfilter: pictures {sorted(shots)}")
    oracle = grey(fixtures / args[2])
    want = detail(oracle)
    lines, got = [f"oracle detail={want:.2f}"], {}
    for name in args[:2]:
        ours = grey(shots[name])
        b, d = bands(ours, oracle), detail(ours)
        got[name] = (b, d)
        lines.append(f"{name}: detail={d:.2f} off={abs(d - want):.2f} bands=" + ",".join(f"{v:.1f}" for v in b))
    (ctx["artifacts"] / "texfilter.txt").write_text("\n".join(lines) + "\n")
    smooth, sharp = got[args[0]], got[args[1]]
    ctx["results"]["detail"] = f"oracle={want:.2f},smooth={smooth[1]:.2f},sharp={sharp[1]:.2f}"
    ctx["results"]["bands-worst"] = f"{max(smooth[0] + sharp[0]):.1f}"
    if max(smooth[0] + sharp[0]) > LIMIT:
        raise ValueError(f"texfilter: a band over {LIMIT}: " + "; ".join(lines))
    if not sharp[1] > smooth[1] or not abs(sharp[1] - want) < abs(smooth[1] - want):
        raise ValueError("texfilter: SHARP is not nearer the oracle's texel detail than SMOOTH: " + "; ".join(lines))


CHECKS = {"texfilter": observe_texfilter}
