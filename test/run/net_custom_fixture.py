# SPDX-License-Identifier: MIT
"""Custom-map fixtures for test/run/net-custom.py (docs/specs/net-custommaps.md
7): made in the run's scratch from the player's data, never committed.

    python3 test/run/net_custom_fixture.py OUT [--data DIR] [--big N]

OUT/bbcustom.map: BloodBath 1 with its most common wall picture and its most
common floor picture replaced by tiles of its own ART (OUT/art/TILES020.ART,
tiles 4040-4042: made-up patterns, one with transparent texels on the
one-way walls' overpicnum). --big N: OUT/bbbig.map, the same map with N
more made-up tiles of 256x256 in its ART (OUT/bigart), too large for a
small cart slot.
"""
import argparse
import collections
import pathlib
import sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.cook import DATA, blood_map, src_art  # noqa: E402
from tools.cook.blood.source import Extract  # noqa: E402

WALL, FLOOR, MASKED = 4040, 4041, 4042


def pattern(width, height, seed, holes=False):
    """Made-up texels: stripes and checks over palette indices 16-111."""
    y, x = np.mgrid[0:height, 0:width]
    rng = np.random.default_rng(seed)
    base = rng.integers(16, 96)
    pix = (base + ((x // 8 + y // 8) % 2) * 8 + (x * 3 + y) % 16).astype(np.uint8)
    if holes:
        pix[(x // 4 + y // 4) % 3 == 0] = 255
    return pix


def custom_map(extract):
    m = blood_map.load(extract, "bb1")
    walls = collections.Counter(w.picnum for w in m.map.walls)
    floors = collections.Counter(s.floorpicnum for s in m.map.sectors if not s.floorstat & 1)
    wall_pic, floor_pic = walls.most_common(1)[0][0], floors.most_common(1)[0][0]
    m.map.walls = [w._replace(picnum=WALL) if w.picnum == wall_pic else w for w in m.map.walls]
    m.map.sectors = [s._replace(floorpicnum=FLOOR) if s.floorpicnum == floor_pic else s for s in m.map.sectors]
    m.map.walls = [w._replace(overpicnum=MASKED) if w.nextsector >= 0 and w.cstat & 0x10 else w for w in m.map.walls]
    return m, {WALL: (pattern(64, 64, 1), 0), FLOOR: (pattern(64, 64, 2), 0), MASKED: (pattern(64, 64, 3, True), 0)}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out", type=pathlib.Path)
    ap.add_argument("--data", type=pathlib.Path, default=DATA)
    ap.add_argument("--big", type=int, default=0)
    ns = ap.parse_args(argv)
    extract = Extract(ns.data)
    m, tiles = custom_map(extract)
    (ns.out / "art").mkdir(parents=True, exist_ok=True)
    (ns.out / "bbcustom.map").write_bytes(blood_map.encode(m))
    (ns.out / "art" / "TILES020.ART").write_bytes(src_art.build(4040, tiles))
    if ns.big:
        (ns.out / "bigart").mkdir(exist_ok=True)
        big = dict(tiles)
        for k in range(ns.big):
            big[4043 + k] = (pattern(256, 256, 10 + k, True), 0)
        (ns.out / "bbbig.map").write_bytes(blood_map.encode(m))
        (ns.out / "bigart" / "TILES020.ART").write_bytes(src_art.build(4040, big))
    print(f"fixture: {ns.out}")


if __name__ == "__main__":
    sys.exit(main())
