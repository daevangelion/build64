# SPDX-License-Identifier: MIT
"""Custom maps served by an online server (docs/specs/net-custommaps.md,
docs/formats/n64-custom.md): a Build MAP of Blood's format and optionally
its own ART files, cooked against a cart's pack into an overlay the engine
mounts over it (engine/res/init_overlay.c).

    python3 -m tools.cook.n64_custom check --map FILE.MAP [--art DIR] [--blob OUT]
    python3 -m tools.cook.n64_custom cook --rom ROM --map FILE.MAP [--art DIR | --art-blob BLOB]
            --target pc|n64 [--slot BYTES] [--host B64HOST] [--name NAME] -o OUT [--report JSON]

`check` is the server's validation: both files through the readers the
clients use (blood_map, src_art and this module's limits), and, with
--blob, the art blob the server serves (section 2 of the format document).
`cook` writes the slot image: a 128-byte header (magic, version, overlay
bytes, the base pack's content id, the SHA-256 of the overlay, of the map
file and of the art blob, the map's name) and the overlay pack.

Target pc: the full map. Target n64: the same cook, then the fit proof
against the cart (overlay within --slot, tile directory and metadata within
the rooms the cart carved for its own tile sets, and with --host the
engine's own map load with the cart's pools); a map that fails it is cooked
again with its own tiles at 1/2, then 1/4 (artbudget.reduced), and refused
(exit 3, the proof on stderr and in the report) when that still fails.

Exit codes: 0 cooked, 2 refused (bad input), 3 too large for the N64.
Every byte of the map and the art is hostile: each count, index, offset and
size is bounded before use, nothing recurses on file data, and nothing is
allocated from a size the file states before that size is checked.
"""
import argparse
import dataclasses
import hashlib
import importlib.util
import json
import os
import pathlib
import re
import struct
import subprocess
import sys
import tempfile
import zlib

import numpy as np

from . import CONTENT, DATA, artbudget, blood_map, n64_map, n64_masks, n64_tiles, src_art, tilefmt
from .strict import SourceError

ROOT = pathlib.Path(__file__).resolve().parents[2]
MAP_MAX = 4 * 1024 * 1024          # spec 1: the map file
ART_MAX = 16 * 1024 * 1024         # spec 1: the art, all files
ART_FILES_MAX = 256
TILE_SIDE_MAX = 2048               # a custom tile's width and height
SECTORS_MAX, WALLS_MAX = 4096, 16384   # build-world.md Limits
ROM_PACK_OFFSET = 2 * 1024 * 1024
SLOT_HEADER = 128
SLOT_MAGIC, SLOT_VERSION = b"B64C", 1
BLOB_MAGIC, BLOB_VERSION = b"B64A", 1
BLOB_ENTRY = struct.Struct(">16sII")   # name, bytes, CRC-32
ID_PALETTES, ID_TEXELS, ID_MAPS, ID_TEXELS_EXT, ID_MASKS_EXT = 1, 3, 4, 9, 10
ID_TILEDIR, ID_TILEMETA, ID_MASKDIR, ID_MASKBITS, ID_MAP = 16, 17, 20, 21, 256
TILESET = 0                        # custom maps draw with Blood's tile set
NAME = re.compile(r"^[a-z0-9_-]{1,12}$")
# Spec 6.3: the stock maps' names, which a custom map may not take.
STOCK_NAMES = frozenset([f"e{e}m{m}" for e in range(1, 7) for m in range(1, 10)] +
                        [f"bb{k}" for k in range(1, 9)] + [f"dm{k}" for k in range(1, 4)] +
                        [f"cp{k:02d}" for k in range(1, 10)] + ["cpsl"] + [f"cpbb{k:02d}" for k in range(1, 5)])
EXIT_REFUSED, EXIT_TOO_LARGE = 2, 3

# Spec 6.6: what the game's tables take from a map file.
SPRITES_MAX, XRECORDS_MAX = 1472, 1471   # the pool of 2,048 less the 576 the game grows into; record 0 is the game's
PSKYBITS_MAX = 4                   # the core holds 16 sky offsets (n64-map.md 1); the spec allows 8, the format 4
COMMAND_MAX, LOCK_MSG_MAX = 95, 31


def _ranges(*spans):
    out = set()
    for s in spans:
        out.update(range(s[0], s[1] + 1) if isinstance(s, tuple) else (s,))
    return frozenset(out)


ENEMY_TYPES = _ranges((201, 230), (239, 242), (244, 253))
ITEM_TYPES = _ranges((41, 50), (60, 79), (100, 146))
# status -> (types allowed, needs an extension record)
STATUS_TYPES = {
    0: (_ranges((0, 2), 6, 7, (9, 14), (18, 23), 30, 32, (700, 709), 711), False),
    3: (ITEM_TYPES, True),
    4: (_ranges((400, 435)), True),
    6: (ENEMY_TYPES, True),
    10: (_ranges(3, 4, 5, 8), False),
    11: (_ranges((452, 459)), True),
    12: (_ranges(710), False),
    16: (_ranges(15), True),
}
MARKER_STATUS, PATH_STATUS = 10, 16
START_TYPE, SPAWN_TYPE, PATH_TYPE = 2, 18, 15
# sector type -> the markers (type: count) it owns
SECTOR_MARKERS = {604: {8: 1}, 613: {5: 1}, 615: {5: 1}, 617: {5: 1}, 614: {3: 1, 4: 1}, 616: {3: 1, 4: 1}}
PATH_SECTOR = 612
# Extension fields the game keeps at run time: zero in every stock record (src-map.md 9.5-9.7).
RUNTIME = {
    "xsector": ("latched", "light_scratch", "stop_flag_on", "stop_flag_off"),
    "xwall": ("latched",),
    "xsprite": ("respawn_pending", "latched", "goal_angle", "dodge_dir", "medium", "health", "target", "target_x",
                "target_y", "target_z", "burn_time", "burn_source", "height", "state_timer", "runtime_slot"),
}


class Refused(ValueError):
    """The input breaks a rule: the server does not start, a client refuses the map."""


class TooLarge(ValueError):
    """The cooked map does not fit the cart (the fit proof's failing line)."""


def _restab():
    spec = importlib.util.spec_from_file_location("restab", ROOT / "tools/restab/restab.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def pad16(n):
    return (n + 15) & ~15


def map_name(path):
    """The pack's name of a custom map: its file name, lower case, without
    the extension (letters, digits, '_' and '-', at most 12; not a stock
    map's name)."""
    stem = pathlib.Path(path).name.rsplit(".", 1)[0].lower()
    return check_name(stem)


def check_name(stem):
    if not NAME.match(stem):
        raise Refused(f"map name {stem!r}: 1..12 of a-z, 0-9, '_', '-'")
    if stem in STOCK_NAMES:
        raise Refused(f"map name {stem!r} is a stock map's")
    return stem


# ---- readers ----------------------------------------------------------------------------------------------------

def game_rules(m, label="map"):
    """Spec 6.6 on the map as stored: what the game's tables take."""
    bm, h = m.map, m.header
    nsect, nwall, nspr = len(bm.sectors), len(bm.walls), len(bm.sprites)

    def bad(what):
        raise Refused(f"{label}: {what}")

    if not 0 <= h.pskybits <= PSKYBITS_MAX:
        bad(f"pskybits {h.pskybits} (this engine draws skies of 0..{PSKYBITS_MAX})")
    if nspr > SPRITES_MAX:
        bad(f"{nspr} sprites (at most {SPRITES_MAX})")
    nx = sum(x is not None for x in m.xsprites)
    if nx > XRECORDS_MAX:
        bad(f"{nx} sprite extension records (at most {XRECORDS_MAX})")
    for i, s in enumerate(bm.sectors):
        if s.wallptr < 0 or s.wallnum < 0 or s.wallptr + s.wallnum > nwall:
            bad(f"sector {i}: walls {s.wallptr}+{s.wallnum} outside {nwall}")
    for kind, table in (("xsector", m.xsectors), ("xwall", m.xwalls), ("xsprite", m.xsprites)):
        for i, x in enumerate(table):
            if x is None:
                continue
            if x.command > COMMAND_MAX:
                bad(f"{kind} {i}: command {x.command} (at most {COMMAND_MAX})")
            for field in RUNTIME[kind]:
                if getattr(x, field):
                    bad(f"{kind} {i}: run-time field {field} is {getattr(x, field)}")
    owned = {}
    for i, (p, x) in enumerate(zip(bm.sprites, m.xsprites)):
        rule = STATUS_TYPES.get(p.statnum)
        if rule is None or p.lotag not in rule[0]:
            bad(f"sprite {i}: status {p.statnum} type {p.lotag}")
        if rule[1] and x is None:
            bad(f"sprite {i}: status {p.statnum} type {p.lotag} has no extension record")
        if p.statnum == MARKER_STATUS:
            if not 0 <= p.owner < nsect:
                bad(f"sprite {i}: marker owner {p.owner}")
            owned.setdefault(p.owner, []).append(p.lotag)
        elif p.owner != -1:
            bad(f"sprite {i}: owner {p.owner}")
        if x is None:
            continue
        if p.statnum == 0 and p.lotag == START_TYPE and not 0 <= x.param1 <= 7:
            bad(f"sprite {i}: start marker data1 {x.param1}")
        # 0: spawns nothing (E2M8 sprite 136)
        if p.statnum == 0 and p.lotag == SPAWN_TYPE and x.param1 and x.param1 not in ENEMY_TYPES:
            bad(f"sprite {i}: spawn marker of type {x.param1}")
        if x.drop_item and x.drop_item not in ITEM_TYPES:
            bad(f"sprite {i}: drop item {x.drop_item}")
        if x.lock_msg > LOCK_MSG_MAX:
            bad(f"sprite {i}: lock message {x.lock_msg} (at most {LOCK_MSG_MAX})")
    paths = {x.param1 for p, x in zip(bm.sprites, m.xsprites)
             if x is not None and p.statnum == PATH_STATUS and p.lotag == PATH_TYPE}
    for i, (s, x) in enumerate(zip(bm.sectors, m.xsectors)):
        # A sector's type acts only through its extension record (CP02 719, 720, CP03 447, CP07 410 have a type, no record).
        if x is None:
            continue
        need = SECTOR_MARKERS.get(s.lotag)
        if need:
            have = owned.get(i, [])
            for kind, n in need.items():
                if have.count(kind) != n:
                    bad(f"sector {i}: type {s.lotag} owns {have.count(kind)} type-{kind} markers, needs {n}")
        if s.lotag == PATH_SECTOR and x.param not in paths:
            bad(f"sector {i}: path sector of path {x.param} has no path marker")


def tile_rules(m, tiles, count, label="map"):
    """Spec 6.6 indices: every tile number, sky offset and animation range
    within the tile table of `count` numbers (`tiles`: Merged)."""
    bm = m.map
    sky = m.sky[:1 << m.header.pskybits]

    def check(num, what):
        if not 0 <= num < count:
            raise Refused(f"{label}: {what}: tile {num} outside the tile table's {count}")
        tile = tiles.get(num)
        if tile is not None and tile.anim.num and tile.anim.type:
            lo, hi = (num - tile.anim.num, num) if tile.anim.type == 3 else (num, num + tile.anim.num)
            if lo < 0 or hi >= count:
                raise Refused(f"{label}: {what}: tile {num} animates over {lo}..{hi}, outside {count}")

    for i, s in enumerate(bm.sectors):
        for stat, pic in ((s.ceilingstat, s.ceilingpicnum), (s.floorstat, s.floorpicnum)):
            check(pic, f"sector {i}")
            if stat & 1:
                for k in sky:
                    check(pic + k, f"sector {i} sky offset {k}")
    for i, w in enumerate(bm.walls):
        check(w.picnum, f"wall {i}")
        if w.overpicnum != -1:
            check(w.overpicnum, f"wall {i} overpicnum")
    for i, p in enumerate(bm.sprites):
        check(p.picnum, f"sprite {i}")
    for num, tile in tiles.custom.items():
        if tile is not None:
            check(num, f"art tile {num}")


def read_map(data, label="map"):
    """The map through the cook's reader and the engine's limits."""
    if len(data) > MAP_MAX:
        raise Refused(f"{label}: {len(data)} bytes, the limit is {MAP_MAX}")
    try:
        m = blood_map.read(bytes(data), label)
    except (SourceError, ValueError, struct.error, IndexError) as error:
        raise Refused(str(error)) from None
    bm = m.map
    if not bm.sectors or len(bm.sectors) > SECTORS_MAX or len(bm.walls) > WALLS_MAX:
        raise Refused(f"{label}: {len(bm.sectors)} sectors, {len(bm.walls)} walls (1..{SECTORS_MAX}, ..{WALLS_MAX})")
    if not 0 <= m.header.cursectnum < len(bm.sectors):
        raise Refused(f"{label}: start sector {m.header.cursectnum}")
    game_rules(m, label)
    try:
        m = blood_map.load_rules(m)
    except (SourceError, ValueError) as error:
        raise Refused(str(error)) from None
    return m


def read_art_files(files):
    """[(name, bytes)] -> {tile number: Tile or None} in file-number order
    (a later file replaces an earlier one over its whole range, as the
    engine's TileSet does); None: the number is in a file's range and has
    no picture."""
    total = sum(len(data) for _, data in files)
    if len(files) > ART_FILES_MAX or total > ART_MAX:
        raise Refused(f"art: {len(files)} files, {total} bytes (at most {ART_FILES_MAX}, {ART_MAX})")
    numbered = []
    for name, data in files:
        try:
            number = src_art.file_number(name)
        except (SourceError, ValueError):
            raise Refused(f"art: {name!r} is not named TILESnnn.ART") from None
        numbered.append((number, name, data))
    numbered.sort()
    if len({n for n, _, _ in numbered}) != len(numbered):
        raise Refused("art: two files of one number")
    tiles = {}
    for _, name, data in numbered:
        if len(data) < 16:
            raise Refused(f"art: {name}: {len(data)} bytes")
        start, end = struct.unpack_from("<ii", data, 8)
        # The range bounds what parse allocates: 8 bytes of directory per tile must be in the file.
        if not 0 <= start <= end or (end - start + 1) * 8 > len(data) - 16:
            raise Refused(f"art: {name}: tile range {start}..{end}")
        try:
            art = src_art.parse(data, name)
        except (SourceError, ValueError, struct.error) as error:
            raise Refused(str(error)) from None
        for num in range(art.start, art.end + 1):
            tiles[num] = None
        for tile in art.slots:
            if tile is None:
                continue
            if tile.width > TILE_SIDE_MAX or tile.height > TILE_SIDE_MAX:
                raise Refused(f"art: {name}: tile {tile.num} is {tile.width}x{tile.height} (sides up to {TILE_SIDE_MAX})")
            tiles[tile.num] = tile
    return tiles


def art_dir_files(path):
    """The ART files of a directory (TILESnnn.ART, any case), sorted by name."""
    if path is None:
        return []
    files = []
    for entry in sorted(pathlib.Path(path).iterdir()):
        if entry.is_file() and src_art.FILE_NAME.match(entry.name):
            size = entry.stat().st_size
            if size > ART_MAX:
                raise Refused(f"art: {entry.name}: {size} bytes")
            files.append((entry.name.upper(), entry.read_bytes()))
    if not files:
        raise Refused(f"art: no TILESnnn.ART in {path}")
    return files


def blob_write(files):
    """The art blob the server serves (n64-custom.md 2)."""
    head = struct.pack(">4sIII", BLOB_MAGIC, BLOB_VERSION, len(files), 0)
    entries, body = b"", b""
    for name, data in files:
        entries += BLOB_ENTRY.pack(name.encode("ascii"), len(data), zlib.crc32(data))
        body += data
    out = head + entries + body
    return out[:12] + struct.pack(">I", len(out)) + out[16:]


def blob_read(blob):
    """[(name, bytes)] of an art blob; Refused on any rule broken."""
    if len(blob) < 16 or len(blob) > ART_MAX + 16 + BLOB_ENTRY.size * ART_FILES_MAX:
        raise Refused(f"art blob: {len(blob)} bytes")
    magic, version, count, total = struct.unpack_from(">4sIII", blob)
    if magic != BLOB_MAGIC or version != BLOB_VERSION or total != len(blob) or not 0 < count <= ART_FILES_MAX:
        raise Refused("art blob: header")
    at = 16 + BLOB_ENTRY.size * count
    if at > len(blob):
        raise Refused("art blob: directory")
    files = []
    for k in range(count):
        name, size, crc = BLOB_ENTRY.unpack_from(blob, 16 + BLOB_ENTRY.size * k)
        name = name.rstrip(b"\0")
        if size > len(blob) - at or not re.fullmatch(rb"TILES\d{3}\.ART", name):
            raise Refused(f"art blob: entry {k}")
        data = blob[at:at + size]
        if zlib.crc32(data) != crc:
            raise Refused(f"art blob: entry {k} check word")
        files.append((name.decode("ascii"), data))
        at += size
    if at != len(blob):
        raise Refused("art blob: trailing bytes")
    return files


# ---- the cart's pack --------------------------------------------------------------------------------------------

@dataclasses.dataclass
class Base:
    content: int        # CRC-32 of the whole file table (SERVERINFO's content id)
    rows: dict          # id -> (id, offset, size, crc, stored, room)
    pack: bytes
    restab: object

    def section(self, ident):
        return self.restab.section(self.pack, self.rows[ident])


def base_of(rom_path):
    """The pack bound in a cart ROM at 2 MiB."""
    restab = _restab()
    with open(rom_path, "rb") as f:
        f.seek(ROM_PACK_OFFSET)
        head = f.read(32)
        if len(head) < 32 or head[:4] != b"B64F":
            raise ValueError(f"{rom_path}: no pack at ROM offset {ROM_PACK_OFFSET}")
        table_bytes = struct.unpack_from(">I", head, 12)[0]
        if table_bytes > 32 + 24 * 1024:
            raise ValueError(f"{rom_path}: file table of {table_bytes} bytes")
        f.seek(ROM_PACK_OFFSET)
        table = f.read(table_bytes)
        end, rows = restab.parse(table)
        f.seek(ROM_PACK_OFFSET)
        pack = f.read(end)
    if len(pack) != end:
        raise ValueError(f"{rom_path}: the pack ends past the ROM")
    return Base(zlib.crc32(table), {r[0]: r for r in rows}, pack, restab)


class Merged:
    """The tile set a custom map draws with: the base set's metadata, with
    the custom ART's numbers replaced (a stub per stock tile: size and
    animation from the base TMET)."""

    def __init__(self, meta, custom):
        count = struct.unpack_from(">I", meta, 8)[0]
        self.count = count
        sizes = np.frombuffer(meta, ">i2", 2 * count, 16).reshape(count, 2)
        anim_at = 16 + pad16(4 * count)
        self.sizes, self.anims, self.custom = sizes, meta[anim_at:anim_at + 5 * count], custom

    def get(self, num):
        if num in self.custom:
            return self.custom[num]
        if not 0 <= num < self.count:
            return None
        w, h = int(self.sizes[num][0]), int(self.sizes[num][1])
        if w <= 0 or h <= 0:
            return None
        raw = self.anims[5 * num:5 * num + 5]
        word = raw[0] | (raw[1] << 8) | (raw[2] << 16) | (raw[3] & 15) << 24 | (raw[3] >> 6) << 6 | raw[4] << 28
        return src_art.Tile(num, w, h, src_art.picanm(word), None)


# ---- the cook ---------------------------------------------------------------------------------------------------

def _reduce(store, looks, pixels, pals, surface, shift):
    """store.add of a tile at 1/2^shift (n64_pack.cook's `add` under a (shift, 0) rule)."""
    source = np.asarray(pixels, np.uint8)
    height, width = source.shape
    if not shift:
        return store.add(source, pals, surface=surface)
    if surface:
        native = store.probe(source, pals, True)
        if native is None:
            return store.add(source, pals, surface=True)
        source, size = n64_tiles.surface_period(source), (native.width, native.height)
    else:
        size = (width, height)
    while shift and not np.any(artbudget.reduced(source, looks[0], shift, size) != n64_tiles.TRANSPARENT):
        shift -= 1
    if not shift:
        return store.add(pixels, pals, surface=surface)
    item = store.add(artbudget.reduced(source, looks[0], shift, size), pals, surface=surface)
    return None if item is None else (item[0], dataclasses.replace(item[1], src_width=width, src_height=height))


def _entry_bytes(item, ext_base, flags=0):
    offset, cooked = item
    return n64_tiles.ENTRY.pack(*n64_tiles._entry((offset + ext_base, cooked), flags))


def cook(base, m, custom, colours, name, shift=0, cache=None, lz_cache=None, map_sha=b"", art_sha=b""):
    """(slot image, report) of map `m` with custom tiles `custom` ({num:
    Tile or None}) against `base`; custom tiles at 1/2^shift."""
    for ident in (ID_TEXELS, ID_TILEDIR, ID_TILEMETA, ID_MASKDIR, ID_MASKBITS):
        if ident not in base.rows:
            raise ValueError(f"the cart's pack has no section {ident} (tile set {TILESET})")
    tdir, tmet, mdir = base.section(ID_TILEDIR), base.section(ID_TILEMETA), base.section(ID_MASKDIR)
    count = struct.unpack_from(">I", tdir, 8)[0]
    for num in custom:
        if not 0 <= num < count:
            raise Refused(f"art: tile {num} outside the tile set's {count} numbers")
    tiles = Merged(tmet, custom)
    tile_rules(m, tiles, count, m.label)
    looks = {pal: tilefmt.Lookup(colours.shade0(pal)) for pal in colours.lookups}
    usage = n64_map.Usage().scan(m, tiles)
    links, lonely = n64_map.stack_links(m)
    # Custom tiles: cooked into the overlay's texel store, past the cart's (n64-custom.md 3).
    texels_base = pad16(base.rows[ID_TEXELS][2])
    store = n64_tiles.Store(looks, n64_tiles.ERROR_LIMIT, cache, True)
    stars = {num for num in usage.sky - usage.repeat
             if custom.get(num) is not None and n64_tiles.star_field(custom[num].pixels, colours.base)}
    surfaces = (usage.repeat | usage.sky) - stars
    entries, seconds = {}, {}
    for num, tile in sorted(custom.items()):
        if tile is None:
            entries[num] = None
            continue
        pals = sorted(p for p in usage.pals.get(num, {0}) if p in looks)
        surface = num in surfaces
        sprite = not surface or num in usage.sprites
        item = _reduce(store, looks, tile.pixels, pals, not sprite, shift)
        entries[num] = n64_tiles.EMPTY if item is None else item
        if surface and sprite and item is not None:
            seconds[num] = _reduce(store, looks, tile.pixels, pals, True, shift)
    point = set(stars)
    for num, item in entries.items():
        if item in (None, n64_tiles.EMPTY):
            continue
        frames = n64_map.animation_frames(tiles, num)
        if any(isinstance(x, tuple) and x[1].flags & n64_tiles.FLAG_POINT for f in frames
               for x in (entries.get(f), seconds.get(f))):
            point.update(f for f in frames if f in custom)
    ext_texels = store.texels() if store.blob else b""
    # TDIR: the cart's entries, the custom numbers replaced; the second-entry table rebuilt.
    body = bytearray(tdir[16:16 + 8 * count])
    nsec = struct.unpack_from(">I", tdir, 16 + 8 * count)[0]
    old_seconds = {}
    for k in range(nsec):
        num = struct.unpack_from(">H", tdir, 24 + 8 * count + 12 * k)[0]
        old_seconds[num] = tdir[24 + 8 * count + 12 * k + 4:24 + 8 * count + 12 * k + 12]
    for num, item in entries.items():
        old_seconds.pop(num, None)
        flags = (n64_tiles.FLAG_SECOND if num in seconds else 0) | (n64_tiles.FLAG_POINT if num in point else 0)
        if item is None:
            raw = bytes(8)
        elif item is n64_tiles.EMPTY:
            raw = n64_tiles.ENTRY.pack(n64_tiles.FMT_EMPTY << 28, 0, 0, 0)
        else:
            raw = _entry_bytes(item, texels_base, flags)
        body[8 * num:8 * num + 8] = raw
    for num, item in seconds.items():
        old_seconds[num] = _entry_bytes(item, texels_base, n64_tiles.FLAG_POINT if num in point else 0)
    total_texels = texels_base + len(ext_texels) if ext_texels else base.rows[ID_TEXELS][2]
    out = bytearray(struct.pack(">4sIII", b"B64T", n64_tiles.VERSION, count, total_texels)) + body
    out += struct.pack(">II", len(old_seconds), 0)
    for num in sorted(old_seconds):
        out += struct.pack(">HH", num, 0) + old_seconds[num]
    tdir_new = bytes(out) + bytes(-len(out) % 16)
    # TMET: tilesiz and picanm of the custom numbers.
    meta = bytearray(tmet)
    anim_at = 16 + pad16(4 * count)
    for num, tile in custom.items():
        if tile is None:
            struct.pack_into(">hh", meta, 16 + 4 * num, 0, 0)
            meta[anim_at + 5 * num:anim_at + 5 * num + 5] = bytes(5)
            continue
        a = tile.anim
        struct.pack_into(">hh", meta, 16 + 4 * num, tile.width, tile.height)
        struct.pack_into(">BbbBB", meta, anim_at + 5 * num, a.num, a.xofs, a.yofs, a.speed | a.type << 6, a.raw >> 28)
    # MDIR: masks of the custom numbers, bitmaps in the overlay past the cart's (n64-custom.md 3).
    mcount, mbytes = struct.unpack_from(">II", mdir, 8)
    if mcount != count:
        raise ValueError(f"the cart's masks cover {mcount} tiles, its tile set {count}")
    masks_base = (pad16(base.rows[ID_MASKBITS][2]) + 63) & ~63
    entries_m = list(struct.unpack_from(f">{count}I", mdir, 16))
    bits, shared = bytearray(), {}
    for num, tile in custom.items():
        if tile is None:
            entries_m[num] = n64_masks.OPAQUE
            continue
        mask = np.asarray(tile.pixels) == n64_masks.TRANSPARENT_INDEX
        if not mask.any():
            entries_m[num] = n64_masks.OPAQUE
        elif mask.all():
            entries_m[num] = n64_masks.TRANSPARENT
        else:
            b = n64_masks.mask_bits(tile.pixels)
            if b not in shared:
                shared[b] = masks_base + len(bits)
                bits += b
            entries_m[num] = shared[b]
    mdir_new = struct.pack(">4sIII", b"B64K", n64_masks.VERSION, count, masks_base + len(bits) if bits else mbytes)
    mdir_new += struct.pack(f">{count}I", *entries_m)
    mdir_new += bytes(-len(mdir_new) % 16)
    core, sizes = n64_map.core(m, usage, links, TILESET)
    sections = {
        ID_MAPS: struct.pack(">4sIII", b"B64D", n64_map.VERSION, 1, 0) + struct.pack(">12sHBB", name.encode(), ID_MAP, TILESET, 0),
        ID_TILEDIR: tdir_new, ID_TILEMETA: bytes(meta), ID_MASKDIR: mdir_new,
        ID_MAP: core, ID_MAP + 1: n64_map.extension(m),
    }
    if ext_texels:
        sections[ID_TEXELS_EXT] = ext_texels
    if bits:
        sections[ID_MASKS_EXT] = bytes(bits) + bytes(-len(bits) % 16)
    # Stored as used: the cart's check reads the records in place (engine/res/mapload_mapcheck.c).
    table, pack = base.restab.build(sections.items(), set(), lz_cache)
    _, rows = base.restab.parse(table)
    head = struct.pack(">4sIII", SLOT_MAGIC, SLOT_VERSION, len(pack), base.content)
    head += hashlib.sha256(pack).digest() + map_sha.ljust(32, b"\0") + art_sha.ljust(32, b"\0") + name.encode().ljust(16, b"\0")
    assert len(head) == SLOT_HEADER
    report = {"name": name, "shift": shift, "map": sizes, "unpaired_markers": lonely,
              "custom_tiles": sum(1 for t in custom.values() if t is not None), "texel_bytes": len(ext_texels),
              "mask_bytes": len(bits), "store": store.stats, "overlay_bytes": len(pack),
              "slot_bytes": SLOT_HEADER + len(pack),
              "sections": {str(r[0]): {"raw": r[2], "stored": r[4], "room": r[5]} for r in rows}}
    return head + pack, report


# ---- the fit proof (N64) ----------------------------------------------------------------------------------------

def rooms(base):
    """The cart's tile rooms (engine/res/init_tiles.c section_room): the
    larger load room of its tile sets' TDIR and TMET."""
    out = []
    for ident in (ID_TILEDIR, ID_TILEMETA):
        out.append(max(base.rows[i][5] for i in (ident, ident + 2) if i in base.rows))
    return out


def fit(base, image, report, slot, host, rom, work):
    """The fit proof: a list of (rule, measured, limit, ok)."""
    proof = []
    table_bytes = struct.unpack_from(">I", image, SLOT_HEADER + 12)[0]
    _, rows = base.restab.parse(image[SLOT_HEADER:SLOT_HEADER + table_bytes])
    by = {r[0]: r for r in rows}
    proof.append(("slot bytes", len(image), slot, len(image) <= slot))
    dir_room, meta_room = rooms(base)
    proof.append(("tile directory room", by[ID_TILEDIR][5], dir_room, by[ID_TILEDIR][5] <= dir_room))
    proof.append(("tile metadata room", by[ID_TILEMETA][5], meta_room, by[ID_TILEMETA][5] <= meta_room))
    if host:
        used, budget, line = host_load(host, rom, image, report["name"], work)
        proof.append(("map pool after the map load (" + line + ")", used, budget, used is not None and used <= budget))
        # The N64 plays a custom map online only, thin (no AI families): its
        # code frames do not depend on the map (tools/cook/codefit.py).
        from . import codefit
        for row in codefit.online_rows(host):
            proof.append((f"code frames, {row['mode']} ({row['line']})", row["need"], row["frames"], row["ok"]))
    return proof


def host_load(host, rom, image, name, work):
    """The engine's own map load of the overlay with the cart's pools
    (b64-host, B64_OVERLAY): (map pool bytes used, budget, log line)."""
    work = pathlib.Path(work)
    work.mkdir(parents=True, exist_ok=True)
    overlay, route, rbc = work / "fit.b64c", work / "fit.route", work / "fit.rbc"
    overlay.write_bytes(image)
    route.write_text(f"# SPDX-License-Identifier: MIT\nscene fit-{name}\nstart boot\nmap {name}\nticks 1\nseed 1\nobserve pools\n")
    subprocess.run([sys.executable, str(ROOT / "tools/routec/routec.py"), str(route), "-o", str(rbc)], check=True,
                   stdout=subprocess.DEVNULL)
    env = dict(os.environ, B64_OVERLAY=str(overlay))
    run = subprocess.run([str(host), "--cart", str(rom), "--route", str(rbc)], env=env, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, text=True, errors="replace", timeout=300)
    # the last pool line: the route's `observe pools` after the map load (the first is the boot's, empty)
    found = list(re.finditer(r"pool: map base=\S+ size=(\d+) used=\d+ peak=(\d+)", run.stdout))
    m = found[-1] if found else None
    if run.returncode or not m or f"map: {name} " not in run.stdout:
        tail = run.stdout.strip().splitlines()[-3:]
        return None, 0, "load failed: " + " / ".join(tail)
    return int(m.group(2)), int(m.group(1)), m.group(0)


def cook_for(base, m, custom, colours, name, target, slot, host, rom, work, map_sha, art_sha, cache, lz_cache):
    """The slot image for a target, and its report (the fit proof for n64)."""
    shifts = (0,) if target == "pc" else (0, 1, 2)
    proofs = []
    for shift in shifts:
        if shift and not any(t is not None for t in custom.values()):
            break                    # nothing to reduce
        image, report = cook(base, m, custom, colours, name, shift, cache, lz_cache, map_sha, art_sha)
        if target == "pc":
            return image, report
        proof = fit(base, image, report, slot, host, rom, work)
        proofs.append({"shift": shift, "proof": [list(p) for p in proof]})
        report["fit"] = proofs
        if all(p[3] for p in proof):
            return image, report
    failed = [p for p in proofs[-1]["proof"] if not p[3]]
    raise TooLarge("MAP TOO LARGE FOR N64: " + "; ".join(f"{r} {v} > {lim}" for r, v, lim, _ in failed), proofs)


# ---- command line -----------------------------------------------------------------------------------------------

def _inputs(ns):
    data = pathlib.Path(ns.map).read_bytes() if os.path.getsize(ns.map) <= MAP_MAX else None
    if data is None:
        raise Refused(f"map: {os.path.getsize(ns.map)} bytes, the limit is {MAP_MAX}")
    if getattr(ns, "art_blob", None):
        size = os.path.getsize(ns.art_blob)
        if size > ART_MAX + 16 + BLOB_ENTRY.size * ART_FILES_MAX:
            raise Refused(f"art blob: {size} bytes")
        blob = pathlib.Path(ns.art_blob).read_bytes()
        files = blob_read(blob)
    else:
        files = art_dir_files(ns.art)
        blob = blob_write(files) if files else b""
    m = read_map(data, pathlib.Path(ns.map).name)
    custom = read_art_files(files) if files else {}
    return data, blob, m, custom


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="command", required=True)
    c = sub.add_parser("check")
    c.add_argument("--map", required=True)
    c.add_argument("--art")
    c.add_argument("--blob", help="write the art blob here")
    k = sub.add_parser("cook")
    k.add_argument("--rom", required=True)
    k.add_argument("--map", required=True)
    art = k.add_mutually_exclusive_group()
    art.add_argument("--art")
    art.add_argument("--art-blob")
    k.add_argument("--target", choices=("pc", "n64"), required=True)
    k.add_argument("--slot", type=int, default=0, help="the cart's slot bytes (n64)")
    k.add_argument("--host", help="b64-host for the map pool proof (n64)")
    k.add_argument("--name")
    k.add_argument("--data", type=pathlib.Path, default=pathlib.Path(os.environ.get("B64_DATA", DATA)))
    k.add_argument("-o", "--output", required=True, type=pathlib.Path)
    k.add_argument("--report", type=pathlib.Path)
    ns = ap.parse_args(argv)
    try:
        data, blob, m, custom = _inputs(ns)
        name = (ns.name or map_name(ns.map)) if ns.command == "cook" else map_name(ns.map)
        if ns.command == "check":
            if ns.blob:
                pathlib.Path(ns.blob).write_bytes(blob)
            print(json.dumps({"name": name, "map_bytes": len(data), "map_sha256": hashlib.sha256(data).hexdigest(),
                              "art_bytes": len(blob), "art_sha256": hashlib.sha256(blob).hexdigest() if blob else "",
                              "sectors": len(m.map.sectors), "walls": len(m.map.walls), "sprites": len(m.map.sprites),
                              "custom_tiles": sum(1 for t in custom.values() if t is not None)}))
            return 0
        check_name(name)
        from .blood.source import Extract
        colours = Extract(ns.data).colours()
        base = base_of(ns.rom)
        if ns.target == "n64" and ns.slot <= SLOT_HEADER:
            raise ValueError("--target n64 needs --slot")
        work = tempfile.mkdtemp(prefix="custom-", dir=os.environ.get("TMPDIR"))
        try:
            image, report = cook_for(base, m, custom, colours, name, ns.target, ns.slot, ns.host, ns.rom, work,
                                     hashlib.sha256(data).digest(), hashlib.sha256(blob).digest() if blob else b"",
                                     CONTENT / f"tiles-v{n64_tiles.TEXEL_VERSION}", CONTENT / "lz-v1")
        finally:
            subprocess.run(["rm", "-rf", work])
        tmp = ns.output.with_name(f"{ns.output.name}.{os.getpid()}.part")   # cooks sharing a cache
        tmp.write_bytes(image)
        tmp.replace(ns.output)
        if ns.report:
            ns.report.write_text(json.dumps(report, indent=1, default=str))
        print(f"custom: {name} {ns.target} slot_bytes={len(image)} shift={report['shift']} "
              f"custom_tiles={report['custom_tiles']} texel_bytes={report['texel_bytes']}")
        return 0
    except Refused as error:
        print(f"custom: refused: {error}", file=sys.stderr)
        return EXIT_REFUSED
    except TooLarge as error:
        print(f"custom: {error.args[0]}", file=sys.stderr)
        if getattr(ns, "report", None):
            ns.report.write_text(json.dumps({"fit": error.args[1]}, indent=1, default=str))
        for attempt in error.args[1]:
            for rule, value, limit, ok in attempt["proof"]:
                print(f"custom: fit shift={attempt['shift']} {rule}: {value} of {limit} {'ok' if ok else 'FAILS'}",
                      file=sys.stderr)
        return EXIT_TOO_LARGE


if __name__ == "__main__":
    sys.exit(main())
