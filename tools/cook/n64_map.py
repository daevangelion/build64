# SPDX-License-Identifier: MIT
"""Native map pack writer (docs/formats/n64-map.md).

One core section per map: the header, the world tables in the layout of
include/b64/build.h (big endian), the cooked render aids, and the map's
sprites last so the loader can extend the sprite table in place to the
pool size. A second section carries the game's extension records as the
file stores them behind a header of the source fields the game needs (the
engine reads the header and hands the records to the game).
"""
import struct

from . import blood_map, build_map, triangulate

VERSION = 4
VERSION_HORIZON = 5       # version 4's header and a horizon scale (n64-map.md 1; Shadow Warrior)
RECORDS_VERSION = 4       # the game records section (n64-map.md section 5)
RECORDS_HEADER = struct.Struct(">4s8IiII")
XSPRITE_GROWTH = 576      # extension records the game may add (M6Lead: in-tick peak 513 above the file on CPBB03)
SPRITE_POOL = 2048        # architecture D16
HEADER_BYTES = 144
HEADER_BYTES_HORIZON = 160
FLAG_WIDE = 1             # polygon entries are 16 bits
POLYGON_MOST = 10         # corners of a floor polygon: the view volume's 6 cuts keep it within B64_GPU_POLY_MAX
STAT_PARALLAX = 1
LINK = struct.Struct(">hhHHiii")
# Blood front end (docs/specs/build-render.md section 10): the picture of a
# stack opening, and the marker sprite types of the lower and the upper
# sector of each pair; a pair shares its xsprite param1.
STACK_PICNUM = 504
LOWER_MARKERS = (6, 10, 12, 14)
UPPER_MARKERS = (7, 9, 11, 13)
PAIRS = ((6, 7), (10, 9), (12, 11), (14, 13))
# Surface field of a linked-surface entry (n64-map.md 3): floor, ceiling, or
# a wall mirror (a wall whose picnum is the same picture, build-render.md 10).
SURFACE_MIRROR = 2
# A window (Shadow Warrior's magic mirror whose camera is not a TV camera):
# the view through the wall from a displaced camera, unflipped, its flood
# forced to start in the sector the entry's u16 names (n64-map.md 3).
SURFACE_WINDOW = 3

_BE = {r.name: struct.Struct(">" + r.struct.format[1:])
       for r in (build_map.SECTOR, build_map.WALL, build_map.SPRITE)}


def _pad(data):
    return bytes(data) + bytes(-len(data) % 16)


def stack_links(m):
    """Linked surfaces of a Blood map (build-render.md section 10): for every
    marker pair whose lower sector's ceiling or upper sector's floor shows
    the opening picture, (sector, ceiling, target sector, dx, dy, dz) with
    the camera displacement into the target; for every wall whose picnum is
    that picture (a mirror), (its sector, SURFACE_MIRROR, the wall, 0, 0,
    0). Taken from the map file: at run time the game gives these surfaces
    tile numbers beyond the tile set. Returns the list and the marker
    sprites that found no partner."""
    markers, lonely = {}, []
    for index, (sprite, x) in enumerate(zip(m.map.sprites, m.xsprites)):
        if sprite.lotag in LOWER_MARKERS + UPPER_MARKERS:
            if x is None:
                lonely.append(index)
                continue
            markers.setdefault((sprite.lotag, x.param1), []).append(index)
    links = []
    for lower_type, upper_type in PAIRS:
        for (kind, key), lows in sorted(markers.items()):
            if kind != lower_type:
                continue
            highs = markers.get((upper_type, key), [])
            if len(lows) != 1 or len(highs) != 1:
                lonely.extend(lows)
                continue
            lo, hi = m.map.sprites[lows[0]], m.map.sprites[highs[0]]
            if m.map.sectors[lo.sectnum].ceilingpicnum == STACK_PICNUM:
                links.append((lo.sectnum, 1, hi.sectnum, hi.x - lo.x, hi.y - lo.y, hi.z - lo.z))
            if m.map.sectors[hi.sectnum].floorpicnum == STACK_PICNUM:
                links.append((hi.sectnum, 0, lo.sectnum, lo.x - hi.x, lo.y - hi.y, lo.z - hi.z))
    for sect, s in enumerate(m.map.sectors):
        for wall in range(s.wallptr, s.wallptr + s.wallnum):
            if m.map.walls[wall].picnum == STACK_PICNUM:
                links.append((sect, SURFACE_MIRROR, wall, 0, 0, 0))
    return sorted(links), lonely


def snapshot_tables(data, label="snapshot"):
    """(sectors, walls, live sprites) of an oracle world snapshot
    (docs/specs/oracle-fixtures.md section 5), as build_map records. Live
    sprites keep their order; free slots are dropped."""
    head = struct.unpack_from("<4s17i", data, 0)
    if head[0] != b"B64S" or head[1] != 1:
        raise ValueError(f"{label}: not a version 1 world snapshot")
    numsectors, numwalls, pool, maxstatus = head[3], head[4], head[8], head[9]
    at = 80
    sectors = [build_map.SECTOR.unpack(data, at + 40 * i) for i in range(numsectors)]
    at += 40 * numsectors
    walls = [build_map.WALL.unpack(data, at + 32 * i) for i in range(numwalls)]
    at += 32 * numwalls
    sprites = [build_map.SPRITE.unpack(data, at + 44 * i) for i in range(pool)]
    return sectors, walls, [s for s in sprites if 0 <= s.statnum < maxstatus]


def with_tables(m, sectors, walls, sprites):
    """The map with its world tables replaced (a posed world for pictures):
    the extension records no longer belong to these tables and are dropped."""
    if len(sectors) != len(m.map.sectors) or len(walls) != len(m.map.walls):
        raise ValueError(f"{m.label}: snapshot tables do not match the map's counts")
    return blood_map.BloodMap(m.version, m.header, m.sky, build_map.BuildMap(sectors, walls, sprites, m.label),
                              [None] * len(sectors), [None] * len(walls), [None] * len(sprites),
                              m.header_obfuscated, m.notice, m.crc, m.label)


def animation_frames(tiles, num):
    """Tile numbers a picture can show: the tile and its animation frames."""
    tile = tiles.get(num)
    if tile is None or not tile.anim.num or not tile.anim.type:
        return (num,)
    if tile.anim.type == 3:
        return tuple(range(num - tile.anim.num, num + 1))
    return tuple(range(num, num + tile.anim.num + 1))


class Usage:
    """Which tiles a map draws, how, and with which palette swaps."""

    def __init__(self):
        self.pals = {}        # tile -> set of pal
        self.repeat = set()   # tiles on walls, floors, ceilings
        self.sprites = set()
        self.sky = set()

    def _add(self, tiles, num, pal, kind):
        for frame in animation_frames(tiles, num):
            if tiles.get(frame) is None:
                continue
            self.pals.setdefault(frame, set()).add(pal)
            kind.add(frame)

    def scan(self, m, tiles):
        bm = m.map
        for s in bm.sectors:
            for stat, pic, pal in ((s.ceilingstat, s.ceilingpicnum, s.ceilingpal),
                                   (s.floorstat, s.floorpicnum, s.floorpal)):
                if stat & STAT_PARALLAX:
                    for k in range(1 << m.header.pskybits):
                        self._add(tiles, pic + m.sky[k], pal, self.sky)
                else:
                    self._add(tiles, pic, pal, self.repeat)
        for w in bm.walls:
            self._add(tiles, w.picnum, w.pal, self.repeat)
            if w.nextsector >= 0 and w.cstat & (build_map.WALL_MASKED | build_map.WALL_ONE_WAY):
                self._add(tiles, w.overpicnum, w.pal, self.repeat)
        for p in bm.sprites:
            self._add(tiles, p.picnum, p.pal, self.sprites)
        return self

    def merge(self, other):
        for tile, pals in other.pals.items():
            self.pals.setdefault(tile, set()).update(pals)
        self.repeat |= other.repeat
        self.sprites |= other.sprites
        self.sky |= other.sky
        return self

    def tiles(self):
        return sorted(self.pals)


def core(m, usage, links=(), tileset=0, sprite_pool=SPRITE_POOL, horizon=None):
    """The map's core section and a dict of its sizes. links: from
    stack_links(), (sector, surface, target, dx, dy, dz[, u16 after the
    surface field]). horizon: None for version 4 (scale 1), else the
    horizon scale (16.16) of a version 5 header."""
    bm = m.map
    h = m.header
    if len(bm.sprites) > sprite_pool:
        raise ValueError(f"{m.label}: {len(bm.sprites)} sprites exceed the pool of {sprite_pool}")
    header_bytes = HEADER_BYTES if horizon is None else HEADER_BYTES_HORIZON
    first, entries, polygons, triangles = [0], [], 0, 0
    wide = any(s.wallnum > 256 for s in bm.sectors)
    for index in range(len(bm.sectors)):
        points, point2 = triangulate.outline(bm, index)
        tris = triangulate.triangulate(points, point2).triangles
        triangles += len(tris)
        for poly in triangulate.convex_polygons(points, tris, POLYGON_MOST):
            entries.append(len(poly))
            entries.extend(poly)
            polygons += 1
        first.append(len(entries))
    if len(entries) > 65535:
        raise ValueError(f"{m.label}: {len(entries)} polygon entries")
    poly_bytes = struct.pack(f">{len(entries)}H" if wide else f"{len(entries)}B", *entries)
    tile_list = usage.tiles()
    parts = [
        b"".join(_BE["Sector"].pack(*s) for s in bm.sectors),
        # one spare record after the last wall (build_bind_world keeps it zero)
        b"".join(_BE["Wall"].pack(*w) for w in bm.walls) + bytes(32),
        struct.pack(f">{len(first)}H", *first),
        poly_bytes,
        struct.pack(f">{len(tile_list)}H", *tile_list),
        b"".join(LINK.pack(link[0], link[2], link[1], link[6] if len(link) > 6 else 0, *link[3:6]) for link in links),
        b"".join(_BE["Sprite"].pack(*p) for p in bm.sprites),
    ]
    offsets, at = [], header_bytes
    for part in parts:
        offsets.append(at)
        at += len(_pad(part))
    sky = list(m.sky) + [0] * (16 - len(m.sky))
    head = struct.pack(
        ">4s11I5i8I16h3I", b"B64M", VERSION if horizon is None else VERSION_HORIZON, at, FLAG_WIDE if wide else 0,
        len(bm.sectors), len(bm.walls), len(bm.sprites), sprite_pool,
        h.visibility & 0xFFFFFFFF, h.parallaxtype, h.pskybits, tileset,   # visibility: i32 in the file, read as one
        h.posx, h.posy, h.posz, h.ang, h.cursectnum,
        offsets[0], offsets[1], offsets[6], offsets[2], offsets[3], len(entries), offsets[4], len(tile_list),
        *sky[:16], offsets[5], len(links), polygons)
    assert len(head) == HEADER_BYTES, len(head)
    if horizon is not None:
        head += struct.pack(">I12x", horizon)
    data = head + b"".join(_pad(p) for p in parts)
    assert len(data) == at
    sizes = {"sectors": len(bm.sectors), "walls": len(bm.walls), "sprites": len(bm.sprites),
             "triangles": triangles, "polygons": polygons, "polygon_entries": len(entries),
             "tiles": len(tile_list), "core_bytes": at,
             "sprite_pool": sprite_pool, "links": len(links)}
    return data, sizes


def extension(m, growth=XSPRITE_GROWTH):
    """The game section: the extension records in the file's bit layout
    (60, 24 and 56 bytes), each table in the order of its owner's index;
    a record's owner names it through its `extra` field. The header carries
    the source fields the core header has not: the version word, mark,
    revision and stored CRC of the map file, and the xsprite growth."""
    def table(record, items):
        present = [record.pack(x) for x in items if x is not None]
        return len(present), b"".join(present)
    if not 0 <= growth <= 65535:
        raise ValueError(f"{m.label}: xsprite growth {growth} outside 0..65535")
    ns, sectors = table(blood_map.XSECTOR, m.xsectors)
    nw, walls = table(blood_map.XWALL, m.xwalls)
    np_, sprites = table(blood_map.XSPRITE, m.xsprites)
    body = _pad(sectors) + _pad(walls) + _pad(sprites)
    return RECORDS_HEADER.pack(b"B64X", RECORDS_VERSION, RECORDS_HEADER.size + len(body), ns, nw, np_, growth,
                               m.version, m.header.mark, m.header.revision, m.crc, 0) + body
