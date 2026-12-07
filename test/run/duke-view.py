#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Duke Nukem 3D's view fields of b64/game.h (docs/specs/duke-view.md 13) on
the host renderer, checked from the spec's own numbers: posed map scenes of
a cooked Duke cart pack without a game, the game's view of each pose given
through the scene's game-view file (engine/test/scene3d.c), the game's
writes to the map by the scene-test source engine/render/test/dukeview.c.

    test/run/duke-view.py --build DIR [--data DIR] [--out DIR]

--build  a host build linking no game over a Duke pack holding E1L1 and E4L1:
           make host B64_GAME= B64_TEST=1 B64_PACK=<tools/cook/duke/cart.py pack>
             B64_SCENE_TEST_SOURCES=engine/render/test/dukeview.c BUILD_DIR=DIR
--data   the Duke data directory (DUKE3D.GRP; default $B64_WORK/data/duke):
         the cases' poses come from the maps (the cook's own reading)

Cases (each line `duke-view CASE: PASS|FAIL ...`; any FAIL exits 1):
  mirror   E1L1's first mirror (3.1) faced from its room: `mirror` 0 draws
           it (the picture differs from -1 there); 1 (it) draws it brighter,
           at 3/4 of the visibility (3.2), and nowhere else differs; 2 (the
           other) and -1 draw none, the same picture; broken as the game
           breaks it (3.4), the wall shows its new picture
  fov      E1L1's start: fov 65536 ((1 << 22) / (36 + 28), 5.4) is the
           picture of 0; r = 8 gives 116,508, every column j of 90 degrees'
           picture at 160 + j * 65536 / 116,508, the rows unchanged
  sky      E1L1's start (6.1: tile 89, offsets 1 2 1 3 4 0 2 3, scale
           17,408): the live values equal to the pack's draw the same
           picture, offsets 0 another; from horiz 100 to 200 the sky moves
           down 120 x scale / 65536 rows (6.2: 26.6 at 320 x 200, 31.9 at
           320 x 240; 120 at scale 65,536), within 3 rows
  clouds   E4L1 under a cloud sector (6.3: ceiling 79, parallaxed): the
           panning override 0, 255 on every cloud ceiling draws exactly the
           picture of the same panning written into the map, and differs
           from no override
  palette  E1L1's start: base palette 5 (slime, 9.2) greener than 0, 1
           (water) bluer, 3 (no Duke variant) the picture of 0 (9.1's means:
           base 126.8, 99.4, 79.6; water 125.8, 97.4, 101.9; slime 126.8,
           117.6, 77.6)
Pictures go under --out (default DIR/duke-view), never into the repository."""
import argparse
import math
import os
import pathlib
import subprocess
import sys

import numpy

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.cook import build_map, src_grp  # noqa: E402
from tools.cook.duke import maps as dmaps  # noqa: E402

B64_WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
HOLD = 24                # ticks a pose is held, its picture on the last (the tile cache settles)
CLOUDS = 79              # duke-view.md 6.3
EYE = 40 << 8            # eye height above the floor, z units
failed = []


def report(case, ok, detail):
    print(f"duke-view {case}: {'PASS' if ok else 'FAIL'} {detail}", flush=True)
    if not ok:
        failed.append(case)


def load(data, name):
    grp = src_grp.open_layer(data / "DUKE3D.GRP")
    return dmaps.cook(build_map.read_plain(grp.file(name.upper() + ".MAP"), name))


def angle(dx, dy):
    return round(math.atan2(dy, dx) * 1024 / math.pi) & 2047


def ppm(path):
    data = path.read_bytes()
    head, _, rest = data.partition(b"\n")
    parts = []
    while len(parts) < 3:
        line, _, rest = rest.partition(b"\n")
        if not line.startswith(b"#"):
            parts += line.split()
    w, h = int(parts[0]), int(parts[1])
    return numpy.frombuffer(rest[:w * h * 3], numpy.uint8).reshape(h, w, 3).astype(numpy.int32)


def run(ns, label, mapname, poses, env=None):
    """Pictures of `poses`: [(x, y, z, ang, horiz, sect, [game-view lines])]. A first, unshot
    copy of the first pose warms the tile cache, so every picture is drawn from resident tiles."""
    work = ns.out / label
    work.mkdir(parents=True, exist_ok=True)
    for stale in work.glob("boot-*.ppm"):
        stale.unlink()
    poses = [poses[0]] + list(poses)
    route = [f"scene duke-view-{label}", "start boot", f"map {mapname}", f"ticks {HOLD * len(poses)}", "seed 1",
             "observe m1-poses"]
    gv = []
    for i, (x, y, z, ang, horiz, sect, lines) in enumerate(poses):
        route.append(f"at {i * HOLD} pose {x} {y} {z} {ang << 16} {horiz << 16} {sect}" + (f" shot p{i}" if i else ""))
        gv += [f"pose {i}"] + lines
    (work / "scene.route").write_text("\n".join(route) + "\n")
    (work / "gameview.txt").write_text("\n".join(gv) + "\n")
    subprocess.run([sys.executable, ROOT / "tools/routec/routec.py", work / "scene.route", "-o", work / "scene.rbc"],
                   check=True)
    e = dict(os.environ, B64_SCENE_GAMEVIEW=str(work / "gameview.txt"), **(env or {}))
    with open(work / "engine.log", "w") as log:
        r = subprocess.run([ns.build / "host/b64-host", "--cart", ns.build / "build64.z64", "--route", work / "scene.rbc",
                            "--shot", work / "boot.ppm"], stdout=log, stderr=subprocess.STDOUT, env=e, timeout=600)
    shots = sorted(work.glob("boot-[0-9][0-9].ppm"))
    if r.returncode or len(shots) != len(poses) - 1:
        sys.exit(f"duke-view: {label}: host exit {r.returncode}, {len(shots)} pictures, see {work / 'engine.log'}")
    return [ppm(s) for s in shots]


def facing(c, w):
    """A camera in front of wall w's middle (on its own sector's side), as far as a sector holds it, facing it."""
    a, b = c.walls[w], c.walls[c.walls[w].point2]
    mx, my, dx, dy = (a.x + b.x) // 2, (a.y + b.y) // 2, b.x - a.x, b.y - a.y
    length = math.hypot(dx, dy)
    owner = dmaps.wall_sectors(c.sectors, len(c.walls))[w]
    nx, ny = next((nx, ny) for nx, ny in ((-dy, dx), (dy, -dx))
                  if dmaps.inside(c.sectors, c.walls, mx + round(nx * 16 / length), my + round(ny * 16 / length), owner) == 1)
    for distance in (1024, 768, 512, 256):
        x, y = mx + round(nx * distance / length), my + round(ny * distance / length)
        sect = dmaps.updatesector(c.sectors, c.walls, x, y, owner)
        if sect >= 0:
            return x, y, c.sectors[sect].floorz - EYE, angle(mx - x, my - y), sect
    sys.exit(f"duke-view: no camera in front of wall {w}")


def start_pose(c):
    x, y, z, ang, sect = c.start
    return x, y, c.sectors[sect].floorz - EYE, ang & 2047, sect


def case_mirror(ns):
    c = load(ns.data, "e1l1")
    w = c.mirrors[0]
    x, y, z, ang, sect = facing(c, w)
    poses = [(x, y, z, ang, 100, sect, [f"mirror {m}"]) for m in (0, 1, 2, -1)]
    p0, p1, p2, none = run(ns, "mirror", "e1l1", poses)
    broken = run(ns, "mirror-broken", "e1l1", [poses[3]], {"DUKEVIEW_BREAK": str(w)})[0]
    # the reflection's pixels: where either picture with a reflection differs from none's
    region = (p0 != none).any(axis=2) | (p1 != none).any(axis=2)
    n = int(region.sum())
    named_drawn = int(((p1 != none).any(axis=2) & region).sum())
    outside_same = not (p1 != p0).any(axis=2)[~region].any()
    brighter = p1[region].mean() > p0[region].mean()
    report("mirror", n > 500 and named_drawn > 0.9 * n and outside_same and brighter,
           f"wall {w}: {n} pixels reflected with every mirror (0); named (1) draws {named_drawn} of them, "
           f"mean {p1[region].mean():.1f} against {p0[region].mean():.1f} at full visibility, the rest "
           f"{'equal' if outside_same else 'DIFFERENT'}")
    other = not (p2 != none).any()
    report("mirror-none", other, "the other mirror named (2) draws the picture of none (-1)" if other else
           f"2 and -1 differ in {int((p2 != none).any(axis=2).sum())} pixels")
    changed = int((broken != none).any(axis=2).sum())
    report("mirror-broken", changed > 100, f"wall {w} broken (over-picture 70): {changed} pixels changed against intact")


def case_fov(ns):
    c = load(ns.data, "e1l1")
    x, y, z, ang, sect = start_pose(c)
    wide = (1 << 22) // (8 + 28)
    p0, p1, p2 = run(ns, "fov", "e1l1", [(x, y, z, ang, 100, sect, lines) for lines in
                                       ([], [f"fov {(1 << 22) // (36 + 28)}"], [f"fov {wide}"])])
    same = not (p1 != p0).any()
    k = 65536 / wide
    js = range(-80, 81)
    rows = slice(20, 220)
    matched = numpy.mean([numpy.abs(p2[rows, 160 + j] - p0[rows, 160 + round(j / k)]).mean() for j in js])
    control = numpy.mean([numpy.abs(p2[rows, 160 + j] - p0[rows, 160 + j]).mean() for j in js])
    report("fov", same and matched < 0.5 * control,
           f"65536 = 0: {'equal' if same else 'DIFFERENT'}; {wide}: columns at 160 + j x {k:.4f} "
           f"differ by {matched:.1f} on average, unscaled {control:.1f}")


def sky_shift(low, high, sky_low, sky_high):
    """The rows the sky moved down from `low` to `high`: the shift whose sky pixels agree best."""
    best = None
    for s in range(0, 160):
        mask = sky_high[s:] & sky_low[:low.shape[0] - s]
        if mask.sum() < 2000:
            continue
        err = numpy.abs(high[s:][mask] - low[:low.shape[0] - s][mask]).mean()
        if best is None or err < best[1]:
            best = (s, err)
    return best


def case_sky(ns):
    c = load(ns.data, "e1l1")
    x, y, z, ang, sect = start_pose(c)
    live = " ".join(str(v) for v in c.sky)
    zero = " ".join("0" for _ in c.sky)
    lines = [[], [f"sky 3 {c.horizon} {live}"], [f"sky 3 {c.horizon} {zero}"]]
    pics = run(ns, "sky", "e1l1", [(x, y, z, ang, h, sect, l) for h in (100, 200) for l in lines] +
               [(x, y, z, ang, h, sect, l) for h in (100, 200) for l in ([f"sky 3 65536 {live}"], [f"sky 3 65536 {zero}"])])
    (a100, l100, z100, a200, l200, z200, s100, t100, s200, t200) = pics
    same = not (l100 != a100).any() and not (l200 != a200).any()
    sky100, sky200 = (a100 != z100).any(axis=2), (a200 != z200).any(axis=2)
    moved = sky_shift(a100, a200, sky100, sky200)
    want = 120 * c.horizon / 65536
    full = sky_shift(s100, s200, (s100 != t100).any(axis=2), (s200 != t200).any(axis=2))
    ok = same and sky100.sum() > 2000 and moved and abs(moved[0] - want) <= 3 and full and abs(full[0] - 120) <= 3
    report("sky", ok, f"live = pack: {'equal' if same else 'DIFFERENT'}; offsets 0 change {int(sky100.sum())} pixels; "
                      f"horiz 100 -> 200 the sky moves {moved[0] if moved else None} rows at scale {c.horizon} "
                      f"(spec {want:.1f}), {full[0] if full else None} at 65536 (spec 120)")


def case_clouds(ns):
    c = load(ns.data, "e4l1")
    clouds = [i for i, s in enumerate(c.sectors) if s.ceilingstat & 1 and s.ceilingpicnum == CLOUDS]
    best = None
    for s in clouds:
        sec = c.sectors[s]
        pts = [c.walls[w] for w in range(sec.wallptr, sec.wallptr + sec.wallnum)]
        x, y = sum(p.x for p in pts) // len(pts), sum(p.y for p in pts) // len(pts)
        if dmaps.inside(c.sectors, c.walls, x, y, s) == 1:
            area = (max(p.x for p in pts) - min(p.x for p in pts)) * (max(p.y for p in pts) - min(p.y for p in pts))
            if best is None or area > best[0]:
                best = (area, s, x, y)
    _, s, x, y = best
    pose = (x, y, c.sectors[s].floorz - EYE, 0, 299, s)
    pan = [f"pan {k} 1 2 0 255" for k in clouds]
    plain, panned = run(ns, "clouds", "e4l1", [pose + ([],), pose + (pan,)])
    written = run(ns, "clouds-written", "e4l1", [pose + ([],)],
                  {"DUKEVIEW_PAN": "0,255," + ",".join(str(k) for k in clouds)})[0]
    same = not (panned != written).any()
    moved = int((panned != plain).any(axis=2).sum())
    report("clouds", len(clouds) == 35 and same and moved > 1000,
           f"{len(clouds)} cloud sectors, camera in sector {s}: override 0, 255 = written: "
           f"{'equal' if same else 'DIFFERENT'}; {moved} pixels changed against no override")


def case_palette(ns):
    c = load(ns.data, "e1l1")
    x, y, z, ang, sect = start_pose(c)
    p0, p5, p1, p3 = run(ns, "palette", "e1l1", [(x, y, z, ang, 100, sect, [f"palette {p}"]) for p in (0, 5, 1, 3)])
    m0, m5, m1 = (p.reshape(-1, 3).mean(axis=0) for p in (p0, p5, p1))
    same = not (p3 != p0).any()
    report("palette", m5[1] - m5[0] > m0[1] - m0[0] and m1[2] - m1[0] > m0[2] - m0[0] and same,
           f"means r g b: 0 {m0.round(1).tolist()}, 5 {m5.round(1).tolist()}, 1 {m1.round(1).tolist()}; "
           f"3 = 0: {'equal' if same else 'DIFFERENT'}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build", required=True, type=pathlib.Path)
    ap.add_argument("--data", type=pathlib.Path, default=B64_WORK / "data/duke")
    ap.add_argument("--out", type=pathlib.Path)
    ns = ap.parse_args()
    ns.build = ns.build.resolve()
    ns.out = (ns.out or ns.build / "duke-view").resolve()
    for case in (case_mirror, case_fov, case_sky, case_clouds, case_palette):
        case(ns)
    print(f"duke-view: {'FAIL ' + ', '.join(failed) if failed else 'PASS'}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
