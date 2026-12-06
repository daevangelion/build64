# SPDX-License-Identifier: MIT
"""What the cook does to a Duke Nukem 3D map file (docs/specs/duke-cook.md
5, duke-data.md 4 and 5, DD below), on build_map's plain tables. The
geometry and sprites stay as stored (no group shift, no alignment-48
sprites, irregular walls unchanged); the cook adds:

    start      the start sector by the engine's updatesector from the file's
               start position and sector (DD 5.1; build-collision.md 5, 6)
    sky        pskybits 3, parallax type 0, the sky tile offsets and the
               horizon scale a session starting on the map has (DD 4)
    mirrors    a plain mirror link (surface 2) for each wall the game makes
               a mirror at map start (DD 5.2)

`cook(plain)` returns a Cooked map."""
import dataclasses

from ..strict import need

MIRROR = 560
WALL_MIRROR = 0x20          # wall cstat bit 5
STAT_PARALLAX = 1           # ceilingstat bit 0
PSKYBITS = 3
SKY_OFFSETS = 1 << PSKYBITS
MIRRORS_MOST = 64
SURFACE_MIRROR = 2          # link surface (n64-map.md 3)
SCALE_ONE, SCALE_HALF = 65536, 32768
# DD 4 step 3, by the parallaxed ceiling's tile: (horizon scale or None, {offset index: value}).
SKY_RULES = {78: (SCALE_ONE, {}),                                        # CLOUDYOCEAN
             80: (None, {6: 1, 1: 2, 4: 2, 2: 3}),                       # MOONSKY1
             84: (None, {5: 1, 6: 2, 7: 3, 2: 4}),                       # BIGORBIT1
             89: (17408, dict(enumerate((1, 2, 1, 3, 4, 0, 2, 3))))}     # LA


@dataclasses.dataclass
class Cooked:
    sectors: list
    walls: list
    sprites: list
    start: tuple          # (x, y, z, ang, sector)
    file_sector: int      # the file's start sector
    sky: list             # SKY_OFFSETS tile offsets
    horizon: int          # 16.16
    sky_tiles: list       # distinct parallaxed ceiling tiles, first seen first
    mirrors: list         # wall indices, ascending
    links: list           # (sector, surface, target, dx, dy, dz, extra)
    irregular: list       # build_map's (kind, wall) pairs, cooked unchanged


def _i32(v):
    return (v + 2 ** 31) % 2 ** 32 - 2 ** 31


def inside(sectors, walls, x, y, sect):
    """build-collision.md 5: 1 inside, 0 outside, -1 for no such sector."""
    if not 0 <= sect < len(sectors):
        return -1
    s, odd = sectors[sect], 0
    for w in range(s.wallptr, s.wallptr + s.wallnum):
        a, b = walls[w], walls[walls[w].point2]
        ax, ay, bx, by = _i32(a.x - x), _i32(a.y - y), _i32(b.x - x), _i32(b.y - y)
        if (ay < 0) == (by < 0):
            continue
        if (ax < 0) == (bx < 0):
            odd ^= ax < 0
        else:
            odd ^= (_i32(ax * by - bx * ay) < 0) != (by < 0)
    return int(odd)


def updatesector(sectors, walls, x, y, sect):
    """build-collision.md 6: the guess, its neighbours in wall order, then
    every sector from the highest down; -1 when none holds the point."""
    if sect >= 0 and inside(sectors, walls, x, y, sect) == 1:
        return sect
    if 0 <= sect < len(sectors):
        s = sectors[sect]
        for w in range(s.wallptr, s.wallptr + s.wallnum):
            n = walls[w].nextsector
            if n >= 0 and inside(sectors, walls, x, y, n) == 1:
                return n
    for n in range(len(sectors) - 1, -1, -1):
        if inside(sectors, walls, x, y, n) == 1:
            return n
    return -1


def sky(sectors):
    """(offsets, horizon scale, sky tiles) for a session that starts on the
    map (DD 4): each parallaxed ceiling in sector order resets the offsets,
    sets a scale other than 65,536 to 32,768 and applies its tile's rule; a
    map with none gets 32,768 and offsets 0 (duke-cook.md 5.1)."""
    offsets, scale, tiles = [0] * SKY_OFFSETS, 0, []
    for s in sectors:
        if not s.ceilingstat & STAT_PARALLAX:
            continue
        if s.ceilingpicnum not in tiles:
            tiles.append(s.ceilingpicnum)
        offsets = [0] * SKY_OFFSETS
        if scale != SCALE_ONE:
            scale = SCALE_HALF
        rule = SKY_RULES.get(s.ceilingpicnum)
        if rule is not None:
            if rule[0] is not None:
                scale = rule[0]
            for k, v in rule[1].items():
                offsets[k] = v
    return offsets, scale or SCALE_HALF, tiles


def wall_sectors(sectors, nw):
    owner = [-1] * nw
    for i, s in enumerate(sectors):
        for w in range(s.wallptr, s.wallptr + s.wallnum):
            if 0 <= w < nw:
                owner[w] = i
    return owner


def mirrors(sectors, walls, label="map"):
    """[wall] the game makes mirrors at map start (DD 5.2), ascending: over
    picture 560, cstat bit 5, a nextsector whose ceiling is not yet 560 (the
    game then sets that sector's ceiling and floor to 560)."""
    ceiling = [s.ceilingpicnum for s in sectors]
    out = []
    for w, wall in enumerate(walls):
        n = wall.nextsector
        if wall.overpicnum != MIRROR or not wall.cstat & WALL_MIRROR or n < 0 or ceiling[n] == MIRROR:
            continue
        ceiling[n] = MIRROR
        out.append(w)
    need(len(out) <= MIRRORS_MOST, f"{label}: {len(out)} mirrors, the game holds {MIRRORS_MOST}")
    return out


def cook(plain):
    """A Cooked map of a build_map.PlainMap."""
    bm, h, label = plain.map, plain.header, plain.label
    sect = updatesector(bm.sectors, bm.walls, h.posx, h.posy, h.cursectnum)
    need(sect >= 0, f"{label}: the start ({h.posx}, {h.posy}) is in no sector")
    offsets, horizon, tiles = sky(bm.sectors)
    found = mirrors(bm.sectors, bm.walls, label)
    owner = wall_sectors(bm.sectors, len(bm.walls))
    links = [(owner[w], SURFACE_MIRROR, w, 0, 0, 0, 0) for w in found]
    return Cooked(list(bm.sectors), list(bm.walls), list(bm.sprites), (h.posx, h.posy, h.posz, h.ang, sect),
                  h.cursectnum, offsets, horizon, tiles, found, links, list(plain.irregular))
