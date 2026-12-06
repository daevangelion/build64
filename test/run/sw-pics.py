#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Shadow Warrior picture fixtures against the host renderer
(docs/specs/sw-view.md 9): each set's poses drawn by BUILD/host/b64-host
from a pack cooked from the set's tick-0 snapshot, with the game's view of
each pose (overlap view, surface overrides, TV camera views) taken from the
fixture's .view files and snapshot, and compared with the oracle's 640x480
pictures reduced by two (the same view as our 320x240).

    test/run/sw-pics.py --build DIR [--set bullet --set tdtank --set shrine]
        [--map SET=NAME ...] [--fixtures DIR] [--out DIR] [--hold TICKS]

--build   a build whose build64.z64 binds a pack holding the sets' maps
          (tools/cook/shadow/cart.py -o PACK --maps ... --snapshot ...)
--map     the pack's map name of a set (defaults below)

Per pose it prints `sw-pic SET POSE off=N mean=M black_oracle=B`: N pixels
of 76,800 off by more than 24 in a band (R, G or B), M the mean absolute
difference per band, B the pixels the oracle left at colour 0 (never
drawn). Writes OUT/<set>-<pose>.png (host | oracle | difference x4) and
OUT/sheet.png. Pictures are derived from game data: they go under
$B64_WORK, never into the repository.
"""
import argparse
import os
import pathlib
import struct
import subprocess
import sys

import numpy
from PIL import Image, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.cook import build_map  # noqa: E402

B64_WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
MAPS = {"bullet": "$bullet", "tdtank": "$tank", "shrine": "$shrine"}
W, H = 320, 240
MARKER = 2307                       # sw-view.md 0
GAME_OVER = {"ceiling": 1, "floor": 2}
SURFACE_MAIN, SURFACE_ALL = 1, 2


def snapshot(path):
    """(sectors, sprites by pool index, maxstatus) of a B64S v1 snapshot."""
    data = path.read_bytes()
    head = struct.unpack_from("<4s17i", data, 0)
    if head[0] != b"B64S" or head[1] != 1:
        sys.exit(f"sw-pics: {path}: not a version 1 snapshot")
    numsectors, numwalls, pool, maxstatus = head[3], head[4], head[8], head[9]
    at = 80
    sectors = [build_map.SECTOR.unpack(data, at + 40 * i) for i in range(numsectors)]
    at += 40 * numsectors + 32 * numwalls
    sprites = [build_map.SPRITE.unpack(data, at + 44 * i) for i in range(pool)]
    return sectors, sprites, maxstatus


def poses(set_dir):
    out = []
    for line in (set_dir / "poses.txt").read_text().splitlines():
        f = line.split()
        if line.startswith("#") or not f or f[0] == "file" or not f[0].endswith("-640x480.png"):
            continue
        out.append(dict(name=f[0][:-len("-640x480.png")], x=int(f[4]), y=int(f[5]), z=int(f[6]), ang=int(f[7]),
                        horiz=int(f[8]), sect=int(f[9])))
    return out


def game_view(view_file, sprites, maxstatus):
    """Lines of the scene's game view file (engine/test/scene3d.c) for one pose."""
    lines, moved = [], []
    for line in view_file.read_text().splitlines():
        f = line.split()
        if f[:2] == ["overlap", "side"]:
            # overlap side S match m found f camera x y z sect s moved n
            moved_z = None
            lines.append(["over", GAME_OVER[f[2]], int(f[12]), int(f[8]), int(f[9])])
        elif f[:1] == ["moved"]:
            moved.append(int(f[1]))
            moved_z = int(f[5])
        elif f[:1] == ["override"]:
            # override sprite i sector s ceiling|floor pic p orbits b ...
            lines.append(["surf", int(f[4]), int(f[5] == "ceiling"), SURFACE_MAIN, int(f[7]), int(f[9]), 1])
        elif f[:1] == ["mirror"] and "tv" in f and f[f.index("tv") + 1] == "1" and f[f.index("camseen") + 1] == "1":
            k = {f[i]: f[i + 1] for i in range(0, len(f) - 1)}
            cam = sprites[int(k["camera"])]
            horiz = (cam.zvel >> 8) & 255          # sw-view.md 5.4: the high byte of zvel
            horiz = 100 if horiz == 0 else max(-99, min(299, horiz))
            x, y, z = (int(v) for v in f[f.index("cam_xyz") + 1:f.index("cam_xyz") + 4])
            lines.append(["tile", int(k["campic"]), x, y, z, int(k["cam_ang"]) << 16, horiz << 16, int(k["cam_sect"])])
    for line in lines:
        if line[0] == "over":
            line.append(moved_z)
    # sw-view.md 4.3: kind-99 markers draw their sector's floor flat in every view.
    for s in sprites:
        if 0 <= s.statnum < maxstatus and s.picnum == MARKER and s.hitag == 99:
            lines.append(["surf", s.sectnum, 0, SURFACE_ALL, -1, 0, 2])
    lines += [["moved", s] for s in moved]
    return [" ".join(str(v) for v in line) for line in lines]


def run(ns, name, set_dir, out):
    ps = poses(set_dir)
    hold = ns.hold
    snap = set_dir.parent.parent / "snap" / name / "pic-t0.snap"
    sectors, sprites, maxstatus = snapshot(snap)
    route = [f"scene sw-pic-{name}", "start boot", f"map {ns.maps[name]}", f"ticks {hold * len(ps)}", "seed 1",
             "observe m1-poses"]
    gv = []
    for i, p in enumerate(ps):
        route.append(f"at {i * hold} pose {p['x']} {p['y']} {p['z']} {p['ang'] << 16} {p['horiz'] << 16} {p['sect']} "
                     f"shot {p['name']}")
        gv.append(f"pose {i}")
        gv += game_view(set_dir / f"{p['name']}-640x480.view", sprites, maxstatus)
    work = out / "run" / name
    work.mkdir(parents=True, exist_ok=True)
    for stale in work.glob("boot-*.ppm"):
        stale.unlink()
    (work / "scene.route").write_text("\n".join(route) + "\n")
    (work / "gameview.txt").write_text("\n".join(gv) + "\n")
    subprocess.run([sys.executable, ROOT / "tools/routec/routec.py", work / "scene.route", "-o", work / "scene.rbc"],
                   check=True)
    env = dict(os.environ, B64_SCENE_GAMEVIEW=str(work / "gameview.txt"))
    with open(work / "engine.log", "w") as log:
        r = subprocess.run([ns.build / "host/b64-host", "--cart", ns.build / "build64.z64", "--route", work / "scene.rbc",
                            "--shot", work / "boot.ppm"], stdout=log, stderr=subprocess.STDOUT, env=env, timeout=600)
    if r.returncode:
        sys.exit(f"sw-pics: host failed ({r.returncode}), see {work / 'engine.log'}")
    shots = sorted(work.glob("boot-[0-9][0-9].ppm"))
    if len(shots) != len(ps):
        sys.exit(f"sw-pics: {len(shots)} pictures for {len(ps)} poses, see {work / 'engine.log'}")
    rows = []
    for p, shot in zip(ps, shots):
        host = numpy.asarray(Image.open(shot).convert("RGB"), numpy.int32)
        oracle_img = Image.open(set_dir / f"{p['name']}-640x480.png").convert("RGB")
        black = int((numpy.asarray(oracle_img).max(axis=2) == 0).sum()) // 4
        oracle = numpy.asarray(oracle_img.resize((W, H), Image.BOX), numpy.int32)
        diff = numpy.abs(host - oracle)
        off = int((diff.max(axis=2) > 24).sum())
        print(f"sw-pic {name} {p['name']} off={off} mean={diff.mean():.1f} black_oracle={black}", flush=True)
        sheet = Image.new("RGB", (3 * W + 16, H + 26), (24, 24, 24))
        draw = ImageDraw.Draw(sheet)
        for col, (label, img) in enumerate((("host", host), ("oracle", oracle), ("|diff| x4", numpy.minimum(diff * 4, 255)))):
            sheet.paste(Image.fromarray(img.astype(numpy.uint8)), (4 + col * (W + 4), 22))
            draw.text((6 + col * (W + 4), 4), f"{name} {p['name']}: {label}", fill=(230, 230, 230))
        sheet.save(out / f"{name}-{p['name']}.png")
        rows.append(sheet)
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build", required=True, type=pathlib.Path)
    ap.add_argument("--set", action="append", choices=sorted(MAPS))
    ap.add_argument("--map", action="append", default=[], metavar="SET=NAME")
    ap.add_argument("--fixtures", type=pathlib.Path, default=B64_WORK / "fixtures/sw")
    ap.add_argument("--out", type=pathlib.Path)
    ap.add_argument("--hold", type=int, default=20, help="ticks each pose is held (its picture on the last)")
    ns = ap.parse_args()
    ns.build = ns.build.resolve()
    ns.maps = dict(MAPS)
    for item in ns.map:
        key, _, value = item.partition("=")
        ns.maps[key] = value
    out = (ns.out or ns.build / "sw-pics").resolve()
    out.mkdir(parents=True, exist_ok=True)
    rows = []
    for name in ns.set or sorted(MAPS):
        rows += run(ns, name, ns.fixtures / "pic" / name, out)
    sheet = Image.new("RGB", (rows[0].width, sum(r.height for r in rows)))
    y = 0
    for r in rows:
        sheet.paste(r, (0, y))
        y += r.height
    sheet.save(out / "sheet.png")
    print(f"sw-pics: {len(rows)} poses, sheets in {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
