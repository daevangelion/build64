# SPDX-License-Identifier: MIT
"""Synthetic maps for the map tests: geometry and records made up here,
nothing taken from a game file."""
import pathlib

from tools.cook import blood_map
from tools.cook.blood import rff
from tools.cook.build_map import SECTOR, SPRITE, WALL, BuildMap

OUTER = [(0, 0), (1024, 0), (1024, 1024), (0, 1024)]            # A > 0: an outer loop
HOLE = [(384, 384), (384, 640), (640, 640), (640, 384)]         # A < 0: a hole
INNER = [(384, 384), (640, 384), (640, 640), (384, 640)]        # the room inside the hole


def ring(points, first, **fields):
    """A closed loop of walls at indices first, first + 1, ..."""
    count = len(points)
    return [WALL.make(x=x, y=y, point2=first + (i + 1) % count, nextwall=-1, nextsector=-1, extra=-1, **fields)
            for i, (x, y) in enumerate(points)]


def two_rooms():
    """Sector 0: a square with a square hole (walls 0..3, 4..7). Sector 1:
    the room in the hole (walls 8..11), joined to the hole's walls. Five
    sprites; sector 1, wall 9 and sprites 0 and 4 have extension records;
    sprites 2 and 3 are sector 1's two markers."""
    walls = ring(OUTER, 0, picnum=10) + ring(HOLE, 4, picnum=11) + ring(INNER, 8, picnum=12)
    for inner, hole in ((8, 7), (9, 6), (10, 5), (11, 4)):
        walls[inner] = walls[inner]._replace(nextwall=hole, nextsector=0)
        walls[hole] = walls[hole]._replace(nextwall=inner, nextsector=1)
    walls[9] = walls[9]._replace(extra=7, cstat=0x0010, overpicnum=40, lotag=20)
    sectors = [
        SECTOR.make(wallptr=0, wallnum=8, ceilingz=-16384, floorz=0, ceilingpicnum=20, floorpicnum=21,
                    ceilingstat=0x0001, extra=-1),
        SECTOR.make(wallptr=8, wallnum=4, ceilingz=-8192, floorz=1024, ceilingpicnum=22, floorpicnum=21,
                    floorstat=0x0002, floorheinum=512, lotag=600, extra=3),
    ]

    def sprite(x, y, sectnum, statnum, lotag, **fields):
        base = dict(x=x, y=y, z=0, sectnum=sectnum, statnum=statnum, lotag=lotag, owner=-1, extra=-1,
                    cstat=0x0080, clipdist=32, xrepeat=64, yrepeat=64, picnum=30)
        return SPRITE.make(**{**base, **fields})

    sprites = [
        sprite(100, 100, 0, 6, 201, extra=9, xvel=77, picnum=31),
        sprite(200, 100, 0, 0, 0, cstat=0x0090, picnum=32),
        sprite(500, 500, 1, 10, 3, owner=1, cstat=0x8080, picnum=0),
        sprite(510, 500, 1, 10, 4, owner=1, cstat=0x8080, picnum=0),
        sprite(520, 520, 1, 3, 100, extra=2, cstat=0x00A0, ang=-512),
    ]
    xsectors = [None, blood_map.XSECTOR.make(owner_index=5, state=1, progress=123, marker0=0xFFFF, marker1=0xFFFF,
                                             on_floor_z=-4096, light_amplitude=-128, bob_speed=-7)]
    xwalls = [None] * 12
    xwalls[9] = blood_map.XWALL.make(owner_index=3, pan_x_speed=-18, command=64, tx_channel=100)
    xsprites = [blood_map.XSPRITE.make(owner_index=4, param1=-3, absent_skill=31, absent_bloodbath=1), None, None,
                None, blood_map.XSPRITE.make(state=1, drop_item=144, param4=4546)]
    header = blood_map.HEADER.make(posx=100, posy=200, posz=-300, ang=512, cursectnum=0, pskybits=2,
                                   visibility=800, parallaxtype=2, revision=91)
    return blood_map.BloodMap(0x0700, header, [0, 1, 2, 3], BuildMap(sectors, walls, sprites, 'synthetic'),
                              xsectors, xwalls, xsprites, notice=b'synthetic notice', label='synthetic')


def square_room(side=1024, sprites=0):
    """One square sector and `sprites` plain sprites, no extension record."""
    walls = ring([(0, 0), (side, 0), (side, side), (0, side)], 0)
    sectors = [SECTOR.make(wallptr=0, wallnum=4, ceilingz=-1024, floorz=0, extra=-1)]
    rows = [SPRITE.make(x=8, y=8, sectnum=0, statnum=0, owner=-1, extra=-1) for _ in range(sprites)]
    header = blood_map.HEADER.make(pskybits=0, revision=1)
    return blood_map.BloodMap(0x0700, header, [0], BuildMap(sectors, walls, rows, 'square'),
                              [None], [None] * 4, [None] * sprites, label='square')


def write_extract(root):
    """A data extract directory with three synthetic maps: TWO and ONE in
    the archive, CPX as a loose file."""
    root = pathlib.Path(root)
    (root / 'BLOOD.RFF').write_bytes(rff.build([
        ('MAP', 'TWO', None, rff.FLAG_CRYPT, blood_map.encode(two_rooms())),
        ('MAP', 'ONE', None, rff.FLAG_CRYPT, blood_map.encode(square_room(sprites=3))),
    ]))
    (root / 'cryptic').mkdir()
    (root / 'cryptic' / 'CPX.MAP').write_bytes(blood_map.encode(two_rooms()))
