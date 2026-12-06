# SPDX-License-Identifier: MIT
"""Generic Build map structures: the version-7 sector, wall and sprite
records, the structural rules every map obeys, and loop geometry.

Source: docs/formats/src-map.md sections 8 (records, flag bits, loops) and
12 (rules and irregular data). Nothing here knows a game: the file that
carries the records (signature, obfuscation, extension records) belongs to
the game front end (blood_map.py), except the plain version-7 file the
other Build games store (read_plain)."""
import struct
from collections import namedtuple
from dataclasses import dataclass

from .strict import SourceError

_CODES = {'i8': 'b', 'u8': 'B', 'i16': 'h', 'u16': 'H', 'i32': 'i', 'u32': 'I'}
_SIZES = {'i8': 1, 'u8': 1, 'i16': 2, 'u16': 2, 'i32': 4, 'u32': 4}


class Record:
    """A fixed little-endian record: (offset, type, field) rows as the spec
    prints them. The rows must tile the record exactly."""

    def __init__(self, name, size, rows):
        at = 0
        for offset, kind, _field in rows:
            if offset != at:
                raise AssertionError(f'{name}: field at {offset}, expected {at}')
            at += _SIZES[kind]
        if at != size:
            raise AssertionError(f'{name}: fields cover {at} of {size} bytes')
        self.name = name
        self.size = size
        self.rows = tuple(rows)
        self.fields = tuple(row[2] for row in rows)
        self.struct = struct.Struct('<' + ''.join(_CODES[row[1]] for row in rows))
        self.tuple = namedtuple(name, self.fields)

    def unpack(self, data, offset=0):
        return self.tuple._make(self.struct.unpack_from(data, offset))

    def pack(self, record):
        return self.struct.pack(*record)

    def make(self, **values):
        """A record with every unnamed field 0 (for tests and writers)."""
        return self.tuple(**{**dict.fromkeys(self.fields, 0), **values})


SECTOR = Record('Sector', 40, (
    (0, 'i16', 'wallptr'), (2, 'i16', 'wallnum'), (4, 'i32', 'ceilingz'), (8, 'i32', 'floorz'),
    (12, 'u16', 'ceilingstat'), (14, 'u16', 'floorstat'),
    (16, 'i16', 'ceilingpicnum'), (18, 'i16', 'ceilingheinum'), (20, 'i8', 'ceilingshade'),
    (21, 'u8', 'ceilingpal'), (22, 'u8', 'ceilingxpanning'), (23, 'u8', 'ceilingypanning'),
    (24, 'i16', 'floorpicnum'), (26, 'i16', 'floorheinum'), (28, 'i8', 'floorshade'),
    (29, 'u8', 'floorpal'), (30, 'u8', 'floorxpanning'), (31, 'u8', 'floorypanning'),
    (32, 'u8', 'visibility'), (33, 'u8', 'filler'),
    (34, 'i16', 'lotag'), (36, 'i16', 'hitag'), (38, 'i16', 'extra'),
))

WALL = Record('Wall', 32, (
    (0, 'i32', 'x'), (4, 'i32', 'y'), (8, 'i16', 'point2'), (10, 'i16', 'nextwall'),
    (12, 'i16', 'nextsector'), (14, 'u16', 'cstat'), (16, 'i16', 'picnum'), (18, 'i16', 'overpicnum'),
    (20, 'i8', 'shade'), (21, 'u8', 'pal'), (22, 'u8', 'xrepeat'), (23, 'u8', 'yrepeat'),
    (24, 'u8', 'xpanning'), (25, 'u8', 'ypanning'),
    (26, 'i16', 'lotag'), (28, 'i16', 'hitag'), (30, 'i16', 'extra'),
))

SPRITE = Record('Sprite', 44, (
    (0, 'i32', 'x'), (4, 'i32', 'y'), (8, 'i32', 'z'), (12, 'u16', 'cstat'), (14, 'i16', 'picnum'),
    (16, 'i8', 'shade'), (17, 'u8', 'pal'), (18, 'u8', 'clipdist'), (19, 'u8', 'filler'),
    (20, 'u8', 'xrepeat'), (21, 'u8', 'yrepeat'), (22, 'i8', 'xoffset'), (23, 'i8', 'yoffset'),
    (24, 'i16', 'sectnum'), (26, 'i16', 'statnum'), (28, 'i16', 'ang'), (30, 'i16', 'owner'),
    (32, 'i16', 'xvel'), (34, 'i16', 'yvel'), (36, 'i16', 'zvel'),
    (38, 'i16', 'lotag'), (40, 'i16', 'hitag'), (42, 'i16', 'extra'),
))

# Flag bits with a meaning (section 8.4). Bits 0..9 and sprite bit 15 are the
# Build ones; a game front end adds its own to the mask it accepts.
STAT_PARALLAX = 0x0001
STAT_SLOPED = 0x0002
STAT_BUILD_BITS = 0x007F
WALL_MASKED = 0x0010
WALL_ONE_WAY = 0x0020
WALL_BUILD_BITS = 0x03FF
SPRITE_ALIGN_SHIFT = 4          # bits 4..5: 0 face, 1 wall, 2 floor
SPRITE_BUILD_BITS = 0x83FF

# The plain map file (public Build format, version 7; checked on every map of
# Shadow Warrior, Twin Dragon and Wanton Destruction: the counts and records
# end exactly at the end of the file): i32 version, i32 posx, posy, posz,
# i16 ang, i16 cursectnum, then u16 numsectors and the sectors, u16 numwalls
# and the walls, u16 numsprites and the sprites. No sky offsets, visibility
# or parallax type: the game sets those.
PLAIN_HEAD = struct.Struct('<iiiihh')
PlainHeader = namedtuple('PlainHeader', 'version posx posy posz ang cursectnum')


@dataclass(frozen=True, eq=False)
class PlainMap:
    header: PlainHeader
    map: 'BuildMap'
    label: str
    irregular: list      # what validate() allows
    breach: str          # with strict=False: the first rule validate() refuses, else None


def read_plain(data, label='map', strict=True):
    """A plain version-7 map; every byte must belong to a field. With
    strict=False a breach of the structural rules (validate) is returned in
    `breach` instead of raised: three Shadow Warrior maps have one ($YAMATO:
    a wall whose point2 repeats another's; Wanton Destruction's $BATH and
    $AUTO: a nextwall whose end points are not the wall's reversed)."""
    data = bytes(data)
    if len(data) < PLAIN_HEAD.size + 6:
        raise SourceError(f'{label}: {len(data)} bytes is too short for a map')
    header = PlainHeader._make(PLAIN_HEAD.unpack_from(data))
    if header.version != 7:
        raise SourceError(f'{label}: version {header.version}, expected 7')
    pos = PLAIN_HEAD.size
    tables = []
    for record, what in ((SECTOR, 'sector'), (WALL, 'wall'), (SPRITE, 'sprite')):
        if pos + 2 > len(data):
            raise SourceError(f'{label}: {what} count past the end of the file')
        count = int.from_bytes(data[pos:pos + 2], 'little')
        pos += 2
        if pos + record.size * count > len(data):
            raise SourceError(f'{label}: {count} {what}s run past the end of the file')
        tables.append([record.unpack(data, pos + record.size * i) for i in range(count)])
        pos += record.size * count
    if pos != len(data):
        raise SourceError(f'{label}: {len(data) - pos} unexplained bytes after the last sprite')
    bmap = BuildMap(*tables, label)
    try:
        return PlainMap(header, bmap, label, bmap.validate(), None)
    except SourceError as e:
        if strict:
            raise
        return PlainMap(header, bmap, label, [], str(e))


def write_plain(header, sectors, walls, sprites):
    """The plain version-7 file of the tables (tests)."""
    out = bytearray(PLAIN_HEAD.pack(*header))
    for record, rows in ((SECTOR, sectors), (WALL, walls), (SPRITE, sprites)):
        out += len(rows).to_bytes(2, 'little') + b''.join(record.pack(r) for r in rows)
    return bytes(out)


class BuildMap:
    """Sector, wall and sprite tables as stored, plus derived geometry."""

    def __init__(self, sectors, walls, sprites, label='map'):
        self.sectors = list(sectors)
        self.walls = list(walls)
        self.sprites = list(sprites)
        self.label = label

    # -- section 12: rules that hold for every record ------------------------
    def validate(self):
        """Fail on any breach of the structural rules. Returns the list of
        irregularities the rules allow, as (kind, index) pairs."""
        sectors, walls = self.sectors, self.walls
        nsect, nwall = len(sectors), len(walls)

        def bad(what):
            raise SourceError(f'{self.label}: {what}')

        at = 0
        for i, sector in enumerate(sectors):
            if sector.wallptr != at:
                bad(f'sector {i}: wallptr {sector.wallptr}, expected {at} (wall ranges must be consecutive)')
            if sector.wallnum < 1:
                bad(f'sector {i}: wallnum {sector.wallnum}')
            at += sector.wallnum
            if at > nwall:
                bad(f'sector {i}: walls {sector.wallptr}..{at - 1} exceed the wall table ({nwall})')
            seen = bytearray(sector.wallnum)
            for w in range(sector.wallptr, at):
                p2 = walls[w].point2 - sector.wallptr
                if not 0 <= p2 < sector.wallnum:
                    bad(f'wall {w}: point2 {walls[w].point2} outside sector {i}')
                if seen[p2]:
                    bad(f'wall {w}: point2 {walls[w].point2} already used (not a permutation in sector {i})')
                seen[p2] = 1
        if at != nwall:
            bad(f'sectors cover {at} of {nwall} walls')
        owner = self.wall_sectors()
        irregular = []
        for w, wall in enumerate(walls):
            nw, ns = wall.nextwall, wall.nextsector
            if nw == -1 and ns == -1:
                continue
            if not (0 <= nw < nwall and 0 <= ns < nsect):
                bad(f'wall {w}: nextwall {nw}, nextsector {ns} (both -1 or both valid)')
            other = walls[nw]
            end, other_end = walls[wall.point2], walls[other.point2]
            if (wall.x, wall.y, end.x, end.y) != (other_end.x, other_end.y, other.x, other.y):
                bad(f'wall {w}: end points differ from those of nextwall {nw} reversed')
            if other.nextwall != w:
                irregular.append(('nextwall not reciprocal', w))
            if owner[nw] != ns:
                irregular.append(('nextsector does not own nextwall', w))
        for i, sprite in enumerate(self.sprites):
            if not 0 <= sprite.sectnum < nsect:
                bad(f'sprite {i}: sectnum {sprite.sectnum}')
        return irregular

    # -- derived tables -------------------------------------------------------
    def wall_defects(self):
        """The breaches of validate's wall rules, all of them, without
        raising: ('unreferenced', wall) for every wall of a sector that no
        point2 of the sector names (a stray wall beside the loop that does),
        ('nextwall end points', wall) for a wall whose nextwall's end points
        are not its own reversed."""
        out, walls = [], self.walls
        for sector in self.sectors:
            span = range(sector.wallptr, sector.wallptr + sector.wallnum)
            named = {walls[w].point2 for w in span if 0 <= w < len(walls)}
            out.extend(('unreferenced', w) for w in span if w not in named)
        for w, wall in enumerate(walls):
            nw = wall.nextwall
            if 0 <= nw < len(walls) and 0 <= wall.point2 < len(walls) and 0 <= walls[nw].point2 < len(walls):
                end, other_end = walls[wall.point2], walls[walls[nw].point2]
                if (wall.x, wall.y, end.x, end.y) != (other_end.x, other_end.y, walls[nw].x, walls[nw].y):
                    out.append(('nextwall end points', w))
        return out

    def wall_sectors(self):
        """Sector that owns each wall."""
        owner = []
        for i, sector in enumerate(self.sectors):
            owner.extend([i] * sector.wallnum)
        return owner

    def loops(self, sectnum):
        """The closed point2 loops of a sector as lists of wall indices. Each
        starts at its lowest wall; loops are ordered by that wall. A loop is
        not always a run of consecutive indices (section 12, item 1)."""
        sector = self.sectors[sectnum]
        walls = self.walls
        done = set()
        out = []
        for first in range(sector.wallptr, sector.wallptr + sector.wallnum):
            if first in done:
                continue
            loop = []
            w = first
            while w not in done:
                done.add(w)
                loop.append(w)
                w = walls[w].point2
            out.append(loop)
        return out

    def loop_area2(self, loop):
        """Section 8.6's A: twice the signed area. A > 0 is an outer loop
        (clockwise with y down), A < 0 a hole."""
        walls = self.walls
        total = 0
        for w in loop:
            a, b = walls[w], walls[walls[w].point2]
            total += a.x * b.y - b.x * a.y
        return total

    def loop_is_contiguous(self, loop):
        return all(b == a + 1 for a, b in zip(loop, loop[1:])) and self.walls[loop[-1]].point2 == loop[0]
