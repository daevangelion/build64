# SPDX-License-Identifier: MIT
"""What the cook does to a Shadow Warrior map file (docs/specs/sw-cook.md),
on build_map's plain tables:

    shift      the marked sector groups moved at map load (2)
    unslab     sprites with alignment 48 become face sprites (3)
    sky        pskybits and the horizon scale from the sky marker (7)
    mirrors    plain mirrors, windows and TV cameras, and the link entries (6)
    run-time tiles a map needs in its tile list (4)

`cook(plain)` applies them in the spec's order and returns a Cooked map:
the shifted tables (markers kept, status 0, at their shifted positions:
the game deletes them), the start, the sky fields and the links."""
import dataclasses
from collections import deque

from .. import build_map
from ..strict import need

MARKER = 2307               # the marker sprites' tile
BASE, OFFSET = 202, 203     # hitag of a group shift's base and offset markers
SLOTS = 32
SKY = 46                    # hitag of the sky marker
SKY_SCALE = 8192            # horizon scale, 65536 = 1
MIRROR = 340                # the mirror picture, empty in every tile set
LABELS = 6000               # mirror k shows tile 6000 + k at run time
LABEL_TILES = 8             # 6000..6007: the game holds 8 mirrors
MAGIC = 306                 # wall lotag of a magic mirror (window or TV camera)
CAMERA = 1000               # hitag of a magic mirror's camera sprite
TV_BIT = 0x40               # camera `extra` bit 6: a TV camera, else a window
OPENINGS = {341: 2356, 342: 2357}
EMPTY_TILES = (MIRROR, *OPENINGS.values(), *range(LABELS, LABELS + LABEL_TILES))
WALL_TWO_SIDED_MIRROR = 0x20          # wall cstat bit 5
SLAB = 0x30                           # sprite cstat alignment bits both set
SURFACE_MIRROR, SURFACE_WINDOW = 2, 3   # link surfaces (n64-map.md 3)


@dataclasses.dataclass
class Group:
    slot: int
    marker: int           # the offset marker's sprite index
    base_slot: int
    d: tuple              # (dx, dy)
    sectors: list         # breadth-first order
    walls: int
    sprites: int
    start: bool           # the start moved


@dataclasses.dataclass
class Mirror:
    k: int
    wall: int
    sector: int           # the wall's own sector
    behind: int           # nextsector
    kind: str             # plain, window, tv
    camera: int = -1      # magic: the camera sprite
    link: tuple = None    # (sector, surface, target, dx, dy, dz, extra) or None (tv)


@dataclasses.dataclass
class Cooked:
    sectors: list
    walls: list
    sprites: list
    start: tuple          # (x, y, z, ang, sector)
    groups: list
    slab_cleared: list    # sprite indices
    pskybits: int
    horizon: int
    sky_markers: int
    mirrors: list
    links: list


def marker_slots(sprites):
    """{slot: sprite index} of the shift markers; the lower index wins a slot."""
    slots = {}
    for i, s in enumerate(sprites):
        if s.picnum == MARKER and s.statnum == 0 and s.hitag in (BASE, OFFSET) and 0 <= s.lotag < SLOTS:
            slots.setdefault(s.lotag, i)
    return slots


def group_of(sectors, walls, first):
    """Every sector reached from `first` through its walls' nextsector,
    breadth first, each once."""
    seen, order, queue = {first}, [], deque([first])
    while queue:
        sect = queue.popleft()
        order.append(sect)
        s = sectors[sect]
        for w in range(s.wallptr, s.wallptr + s.wallnum):
            n = walls[w].nextsector
            if n >= 0 and n not in seen:
                seen.add(n)
                queue.append(n)
    return order


def shift(sectors, walls, sprites, start, label="map"):
    """(walls, sprites, start, [Group]) with the marked groups moved (sw-cook.md 2)."""
    walls, sprites = list(walls), list(sprites)
    sx, sy, sz, sang, ssect = start
    slots = marker_slots(sprites)
    groups, current = [], 0
    for slot in range(SLOTS):
        index = slots.get(slot)
        if index is None:
            continue
        if sprites[index].hitag == BASE:
            current = slot
            continue
        base = slots.get(current)
        need(base is not None, f"{label}: offset marker in slot {slot} with no marker in base slot {current}")
        dx, dy = sprites[base].x - sprites[index].x, sprites[base].y - sprites[index].y
        order = group_of(sectors, walls, sprites[index].sectnum)
        members = set(order)
        moved_walls = moved_sprites = 0
        for sect in order:
            s = sectors[sect]
            for w in range(s.wallptr, s.wallptr + s.wallnum):
                walls[w] = walls[w]._replace(x=walls[w].x + dx, y=walls[w].y + dy)
                moved_walls += 1
        for i, s in enumerate(sprites):
            if s.sectnum in members:
                sprites[i] = s._replace(x=s.x + dx, y=s.y + dy)
                moved_sprites += 1
        moved_start = ssect in members
        if moved_start:
            sx, sy = sx + dx, sy + dy
        groups.append(Group(slot, index, current, (dx, dy), order, moved_walls, moved_sprites, moved_start))
    return walls, sprites, (sx, sy, sz, sang, ssect), groups


def unslab(sprites):
    """Sprites with alignment 48 lose cstat bits 4 and 5 (sw-cook.md 3)."""
    out, cleared = list(sprites), []
    for i, s in enumerate(out):
        if s.cstat & SLAB == SLAB:
            out[i] = s._replace(cstat=s.cstat & ~SLAB)
            cleared.append(i)
    return out, cleared


def sky(sprites, label="map"):
    """(pskybits, horizon scale, markers) from the sky marker (sw-cook.md 7)."""
    found = {(s.lotag, s.ang) for s in sprites if s.picnum == MARKER and s.hitag == SKY}
    values = {(lotag, ang if ang > 2048 else SKY_SCALE) for lotag, ang in found}
    need(len(values) <= 1, f"{label}: sky markers disagree", sorted(found))
    count = sum(1 for s in sprites if s.picnum == MARKER and s.hitag == SKY)
    if not values:
        return 0, SKY_SCALE, 0
    pskybits, scale = values.pop()
    need(0 <= pskybits <= 4, f"{label}: sky marker lotag {pskybits}")
    return pskybits, scale, count


def mirrors(sectors, walls, sprites, label="map"):
    """[Mirror] in ascending wall order, each with its link (sw-cook.md 6)."""
    owner = []
    for i, s in enumerate(sectors):
        owner.extend([i] * s.wallnum)
    out = []
    for w, wall in enumerate(walls):
        if wall.overpicnum != MIRROR or not wall.cstat & WALL_TWO_SIDED_MIRROR or wall.nextsector < 0:
            continue
        if sectors[wall.nextsector].floorstat & build_map.STAT_PARALLAX:
            continue
        k, sect = len(out), owner[w]
        if wall.lotag != MAGIC:
            out.append(Mirror(k, w, sect, wall.nextsector, "plain", link=(sect, SURFACE_MIRROR, w, 0, 0, 0, 0)))
            continue
        cams = [i for i, s in enumerate(sprites) if s.hitag == CAMERA and s.lotag == wall.hitag]
        need(len(cams) == 1, f"{label}: magic mirror wall {w} has cameras {cams}")
        cam = sprites[cams[0]]
        if cam.extra & TV_BIT:
            out.append(Mirror(k, w, sect, wall.nextsector, "tv", cams[0]))
            continue
        end = walls[wall.point2]
        mx, my = int((wall.x + end.x) / 2), int((wall.y + end.y) / 2)     # toward zero
        link = (sect, SURFACE_WINDOW, w, cam.x - mx, cam.y - my, 0, cam.sectnum)
        out.append(Mirror(k, w, sect, wall.nextsector, "window", cams[0], link))
    need(len(out) <= LABEL_TILES, f"{label}: {len(out)} mirrors, the game holds {LABEL_TILES}")
    return out


def run_time_tiles(sectors, walls, sprites, mirror_list):
    """Tiles the game puts on the map's surfaces at map start that the file
    does not name: the openings' 2356 and 2357 when it names 341 or 342, and
    6000 + k for each mirror (sw-cook.md 4)."""
    named = {w.picnum for w in walls} | {w.overpicnum for w in walls} | \
        {p for s in sectors for p in (s.ceilingpicnum, s.floorpicnum)} | {s.picnum for s in sprites}
    out = set()
    if named & set(OPENINGS):
        out.update(OPENINGS.values())
    out.update(LABELS + m.k for m in mirror_list)
    return sorted(out)


def cook(plain):
    """A Cooked map of a build_map.PlainMap."""
    bm, h, label = plain.map, plain.header, plain.label
    start = (h.posx, h.posy, h.posz, h.ang, h.cursectnum)
    walls, sprites, start, groups = shift(bm.sectors, bm.walls, bm.sprites, start, label)
    sprites, cleared = unslab(sprites)
    pskybits, horizon, count = sky(sprites, label)
    found = mirrors(bm.sectors, walls, sprites, label)
    return Cooked(list(bm.sectors), walls, sprites, start, groups, cleared, pskybits, horizon, count, found,
                  sorted(m.link for m in found if m.link is not None))
