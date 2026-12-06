# SPDX-License-Identifier: MIT
"""Cook a cart pack: the resident sections, the tile store and map packs
behind one file table (docs/formats/n64-pack.md).

    python3 -m tools.cook.n64_pack [--data-set retail|shareware] [--data EXTRACT]
        --maps e1m1,cp09 -o PACK  |  --cart blood|pp-cp -o PACK
        [--tiles used|all] [--report JSON] [--cache DIR] [--limit 4.0]
        [--no-intensity]
        [--art CLASS=RULE,... [--fixtures DIR]]
        [--snapshot MAP=SNAP ...]
        [--game] [--xsprite-growth MAP=N ...]
        [--sound] [--ui]
        [--lists [MAPS]]
        [--no-models]
        [--lz-cache DIR]
        [--break missing-tile=N | --break map-version | --break no-map=NAME |
         --break lz-stored | --break lz-stream | --break lz-raw | --break oversize |
         --break absent-weapons]

--tiles used   store only the tiles the named maps draw (scene packs)
--tiles all    store every tile of both tile sets (the whole-game store)
--cart         one cart of the two-cart set (tools/cook/carts.py; retail
               data): its maps (the default of --maps; others refused) and,
               with --tiles all, the cart's closure instead of the whole
               game: only the tile sets its maps use (each whole), the
               masks of those sets, the CD tracks its maps name, the UI
               section with the cart's look and cart id
--no-intensity surface versions are CI4 or CI8 only (the cart measurement
               of I4/IA4 against CI4; not for shipping packs)
--art          store the tiles of a use class reduced, or not at all
               (tools/cook/artbudget.py: the classes world, sky, actor,
               pickup, decor, effect, weapon, front, pc2d, unreferenced,
               from the maps, SEQ, QAV, front-end tables and the oracle's
               key records under --fixtures). RULE: drop, or SCALE[:PIECES]
               with SCALE 1, 1/2 or 1/4 of the stored size in each
               direction and PIECES the most pieces a sprite version may
               have (halved further, to 1/4 at most, until it fits), or
               rows:PIECES (a sprite version of more pieces has its height
               alone halved once when that leaves it at most PIECES).
               Default: every class as stored. Masks keep the source size.
--snapshot     draw MAP from an oracle world snapshot's sector, wall and
               sprite tables (docs/specs/oracle-fixtures.md section 5): the
               world as the game left it at that tick, for posed pictures.
               The game's extension records do not belong to those tables
               and are left out; stack links still come from the map file.
--game         add the game resource sections (docs/formats/n64-game.md):
               every SEQ, the weapon QAVs' simulation part, COSINE, surface
--xsprite-growth  extension records the game may add on MAP beyond the
               file's (the records header; default 512)
--sound        add the effects and music sections (docs/formats/n64-snd.md,
               n64-music.md; tools/cook/n64_snd.py, n64_music.py)
--ui           add the front end's UI section (docs/formats/n64-ui.md;
               tools/cook/n64_ui.py)
--lists        add each map's static lists section (n64-pack.md section 7;
               tools/cook/n64_lists.py): the engine's host build with the
               cook's bake (make host BAKE_COOK=1, about a minute) loads
               every map from this pack without them and bakes the lists
               of its rule-B sectors with the hashes the cart checks;
               --lists MAPS (comma-separated): those maps' only (measurement
               packs; the others draw without lists)
--no-models    leave out the voxel model section (docs/formats/n64-models.md):
               the game then draws the models' tiles (the control of the
               model path's cost)
--break        negative controls for the gates: a pack that is wrong in
               one stated way; lz-stored flips a stored byte of the first
               map's core (its check word refuses it), lz-stream gives that
               stream's first match a distance before the first byte and
               lz-raw flips its first literal (both with the table's check
               words recomputed: the decoder, then the decoded check word,
               refuse them), oversize adds a filler section so that the
               pack at ROM offset 2 MiB ends 16 bytes past the 64 MiB cart
               absent-weapons (with --cart): the closure without the
               first-person weapons' tiles (QAV ids below 256) that no map
               of the pack names (the campaign's resource-miss control)
--lz-cache     where compressed sections are kept by content
               (default $B64_WORK/content)

--data-set     retail (default): the registered extract ($B64_WORK/data/
               blood, or --data), both tile sets, music from its CD tracks.
               shareware: Blood shareware v1.11 alone ($B64_WORK/data/
               blood-sw, or --data; every data file it holds by a shareware
               name and every file the cook reads must have that file's
               SHA-256, tools/cook/blood/shareware.py) (SHARE000.ART
               and the font tiles of BLOOD.RFF's QFN fonts, one tile set,
               the shareware title look, no music sections); caches
               under $B64_WORK/content/sw; --snapshot and --art are
               refused, and the cook fails on any file it reads outside
               the data directory, the repository, the Python installation
               and those caches

Section ids of the file table:
    1  TPAL  lookup palettes            2  TABL  math tables
    3  TEXL  tile texel store           4  MAPS  map directory
   16 + 2t   TDIR  tile directory of tile set t (0 Blood, 1 Cryptic Passage
             when the extract has it)
   17 + 2t   TMET  tile sizes and picanm of tile set t
   20 + 2t   MDIR  texel mask directory of tile set t (always, every set)
   21        MBIT  texel mask bitmaps of every tile set
   24        B64M  voxel model impostors and voxel.dat's tile-to-model table
             (always; docs/formats/n64-models.md, tools/cook/n64_models.py)
    5..8     SFXT, SFXB, MUSD, MUSB  effects and music (--sound)
   32..35    B64G  game resources SEQ, QAVSIM, COSINE, SURFACE (--game)
   38       B64U  front-end fonts, pictures and strings (--ui)
  256 + 2m   map m core                 257 + 2m  map m game records
  0x4000 + m map m static lists (--lists)

Sections read whole behind a loading screen are stored compressed when
that saves cart bytes (n64-pack.md section 4): MAPS, TPAL, TDIR, TMET,
MDIR, B64M, the resident game resources and every map core and records section
(the static lists are read by byte range, each sector's lists compressed).
"""
import argparse
import dataclasses
import hashlib
import importlib.util
import json
import os
import pathlib
import site
import struct
import sys
import tempfile
import zlib

import numpy as np

from . import (CONTENT, DATA, WORK, artbudget, blood_map, blood_qav, carts, n64_game, n64_lists, n64_map, n64_masks,
               n64_midi, n64_models, n64_music, n64_snd, n64_tiles, n64_ui, soundfont, tilefmt, tilescale)
from .blood import fire, shareware
from .blood.source import Extract

ID_PALETTES, ID_TABLES, ID_TEXELS, ID_MAPS, ID_TILEDIR, ID_TILEMETA, ID_MAP = 1, 2, 3, 4, 16, 17, 256
ID_TILEDIR_HALF = 12      # + 2 * tile set: the half-resolution set's TDIR (n64-tiles.md 6; Shadow Warrior carts)
ROOT = pathlib.Path(__file__).resolve().parents[2]
CACHE = CONTENT
ROM_PACK_OFFSET, CART_BYTES = 2 * 1024 * 1024, 64 * 1024 * 1024
BREAKS = ("missing-tile", "map-version", "no-map", "lz-stored", "lz-stream", "lz-raw", "oversize", "absent-weapons")
ID_FILLER = 0x7fff0000    # --break oversize


@dataclasses.dataclass(frozen=True)
class DataSet:
    root: pathlib.Path     # the data extract
    music: bool            # --sound cooks the CD tracks into sections 7, 8
    look: str              # n64_ui.LOOKS
    cache: pathlib.Path    # tile, LZ and sound caches below this
    confined: bool         # every file read must come from the allowed roots (confine)


DATA_SETS = {
    "retail": DataSet(DATA, True, "retail", CACHE, False),
    "shareware": DataSet(WORK / "data/blood-sw", False, "shareware", CACHE / "sw", True),
}


def shareware_files(data):
    """ValueError unless every file in data named like a Blood shareware
    v1.11 data file is that file, byte for byte."""
    for path in sorted(pathlib.Path(data).iterdir()):
        if path.name.upper() in shareware.FILES:
            shareware.check(path.name.upper(), path.read_bytes())


def shareware_inputs(inputs):
    """ValueError unless every input ({path relative to the data: SHA-256})
    is a Blood shareware v1.11 data file: the pack takes no other byte."""
    for name, digest in inputs.items():
        want = shareware.FILES.get(pathlib.PurePath(name).name.upper())
        if os.sep in name or want is None or want[1] != digest:
            raise ValueError(f"{name} (sha256 {digest}) is not a Blood shareware v1.11 data file")


def confine(roots, data=None):
    """Fail every later read of a file outside `roots` (a PermissionError at
    the open; writes are not checked): the shareware pack takes no byte from
    any other data. Python's audit hook sees every open of the process,
    the cook's and its libraries' alike, in every thread. Returns the set
    the hook fills with every file read below `data` (the pack's inputs)."""
    allowed = tuple(os.path.realpath(r) for r in roots)
    data = os.path.realpath(data) if data else None
    inputs = set()

    def below(path, root):
        return path == root or path.startswith(root.rstrip(os.sep) + os.sep)

    def hook(event, args):
        if event != "open" or isinstance(args[0], int) or args[0] is None:
            return
        mode, flags = args[1], args[2]
        if isinstance(mode, str):
            if "r" not in mode and "+" not in mode:
                return
        elif isinstance(flags, int) and flags & os.O_ACCMODE == os.O_WRONLY:
            return
        path = os.path.realpath(os.fsdecode(args[0]))
        if not any(below(path, r) for r in allowed):
            raise PermissionError(f"read outside the data set's allowed roots: {path}")
        if data and below(path, data):
            inputs.add(path)
    sys.addaudithook(hook)
    return inputs


def allowed_roots(data_set):
    """What a confined cook may read: the data, the repository's code, the
    data set's caches, the Python installation and the kernel's files."""
    python = {sys.prefix, sys.base_prefix, sys.exec_prefix, *site.getsitepackages()}
    if site.ENABLE_USER_SITE:
        python.add(site.getusersitepackages())
    return [data_set.root, ROOT, data_set.cache, soundfont.DIR, *sorted(python), "/proc", "/sys", "/dev"]


def compressible(ident):
    """Sections b64_pack_load reads whole into a buffer sized from the file
    table: never ones read by piece or byte range (TEXL, MBIT, sound, QAV),
    nor TABL and the UI section, read into buffers of a fixed size."""
    return ident in (ID_PALETTES, ID_MAPS, ID_TILEDIR, ID_TILEMETA, ID_TILEDIR + 2, ID_TILEMETA + 2,
                     n64_masks.ID_DIR, n64_masks.ID_DIR + 2, n64_models.SECTION_ID, 32, 33, 34, 35,
                     37, ID_TILEDIR_HALF, n64_models.HALF_SECTION_ID) or ID_MAP <= ident < n64_lists.ID_BASE


def _restab():
    spec = importlib.util.spec_from_file_location("restab", ROOT / "tools/restab/restab.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _reseal(restab, pack, ident, mutate):
    """The pack with section ident's stored bytes changed by mutate(bytearray)
    and its entry's and the table's check words recomputed."""
    pack = bytearray(pack)
    table_bytes = struct.unpack_from(">I", pack, 12)[0]
    _, rows = restab.parse(bytes(pack[:table_bytes]))
    index = [r[0] for r in rows].index(ident)
    _, offset, size, _, stored, _ = rows[index]
    if stored == size:
        raise ValueError(f"--break: section {ident} is not compressed")
    body = bytearray(pack[offset:offset + stored])
    mutate(body)
    pack[offset:offset + stored] = body
    entry = restab.HEADER + restab.ENTRY * index
    struct.pack_into(">I", pack, entry + 12, zlib.crc32(body))
    crc = zlib.crc32(bytes(pack[restab.HEADER:table_bytes]), zlib.crc32(bytes(pack[:20])))
    struct.pack_into(">I", pack, 20, crc)
    restab.parse(bytes(pack[:table_bytes]))
    return bytes(pack)


def _first_sequence(body):
    """Offsets in a stream (tools/restab/lz.py) of its first literal and of
    its first sequence's distance field."""
    at = 16
    token = body[at]
    at += 1
    lit = token >> 4
    if lit == 15:
        while True:
            lit += body[at]
            at += 1
            if body[at - 1] != 255:
                break
    return at, at + lit


def tileset_of(extract, name):
    return 1 if extract.has(f"cryptic/{name}.map") else 0


def math_tables(extract):
    """sin[2048], atan[640] of tables.dat as big-endian int16."""
    raw = np.frombuffer(extract.file("tables.dat")[:5376], "<i2")
    return raw.astype(">i2").tobytes()


def map_directory(rows):
    out = struct.pack(">4sIII", b"B64D", n64_map.VERSION, len(rows), 0)
    for name, ident, tileset in rows:
        out += struct.pack(">12sHBB", name.encode("ascii"), ident, tileset, 0)
    return out


def cook(extract, names, tiles_mode="used", limit=n64_tiles.ERROR_LIMIT, cache=None, broken=None, snapshots=None,
         game=False, growth=None, sound=False, intensity=True, ui=False, lz_cache=CACHE, models=True, art=None,
         fixtures=None, music=True, look="retail", snd_cache=n64_snd.CACHE, lists=(), cart=None):
    """The pack and its report. Tile set t is extract.games()[t]; --sound
    adds music only with `music`; the UI section takes the `look`'s pictures;
    `lists` (map names) adds those maps' static lists sections (n64_lists:
    the engine's host build bakes them from this pack without them).
    `cart` (carts.Plan) with tiles_mode "all": the cart's closure."""
    colours = extract.colours()
    looks = {pal: tilefmt.Lookup(colours.shade0(pal)) for pal in colours.lookups}
    games = extract.games()
    sets = [extract.tileset(name).tiles for name in games]
    closed = cart is not None and tiles_mode == "all"
    maps, links = [], {}
    for name in names:
        m = blood_map.load_rules(blood_map.load(extract, name))
        links[name] = n64_map.stack_links(m)
        if snapshots and name in snapshots:
            m = n64_map.with_tables(m, *n64_map.snapshot_tables(snapshots[name].read_bytes(), str(snapshots[name])))
        maps.append((name, tileset_of(extract, name), m))
    usage = [n64_map.Usage() for _ in games]
    per_map, named = {}, [set() for _ in games]
    for name, tileset, m in maps:
        per_map[name] = n64_map.Usage().scan(m, sets[tileset])
        usage[tileset].merge(per_map[name])
        named[tileset] |= set(per_map[name].tiles())
    if tiles_mode == "all":
        for name, source, data in blood_map.all_maps(extract):
            if closed and name.lower() not in cart.maps:
                continue
            tileset = 1 if source == "CP" else 0
            usage[tileset].merge(n64_map.Usage().scan(blood_map.read(data, name), sets[tileset]))
    store = n64_tiles.Store(looks, limit, cache, intensity)
    sections, report = {}, {"maps": {}, "tilesets": {}}
    if closed:
        report["cart"] = cart.report
    plan = None
    if art:
        plan = artbudget.Plan(extract, fixtures, art)
        report["art"] = {"rules": {name: rule if rule == artbudget.DROP else list(rule) for name, rule in art.items()},
                         "oracle_files": plan.files}

    def add(tileset, num, pixels, pals, surface):
        """store.add under the --art rule of the tile's use: (offset, Cooked), None (draws nothing), or
        artbudget.DROP."""
        rule = plan.rule(games[tileset], num, "surface" if surface else "sprite") if plan else None
        if rule is None:
            return store.add(pixels, pals, surface=surface)
        use = plan.use(games[tileset], num, "surface" if surface else "sprite")
        if rule == artbudget.DROP:
            if num in named[tileset]:    # the map loader refuses a map whose tile the store lacks
                plan.counts[use, "kept (a map of the pack names it)"] += 1
                return store.add(pixels, pals, surface=surface)
            plan.counts[use, "dropped"] += 1
            return artbudget.DROP
        if rule[0] == artbudget.ROWS:
            if surface:
                plan.counts[use, "as stored"] += 1
                return store.add(pixels, pals, surface=True)
            source = np.asarray(pixels, np.uint8)
            height, width = source.shape
            native = store.probe(source, pals)
            if native is not None and len(native.pieces) > rule[1] and height > 1:
                half = tilescale.resample(source, looks[0], width, artbudget.half_size(height))
                probe = store.probe(half, pals)
                if probe is not None and len(probe.pieces) <= rule[1] and np.any(half != n64_tiles.TRANSPARENT):
                    plan.counts[use, "rows 1/2"] += 1
                    plan.reduced.append([tileset, int(num), width, height, len(native.pieces), len(probe.pieces)])
                    item = store.add(half, pals)
                    return None if item is None else (item[0], dataclasses.replace(item[1], src_width=width,
                                                                                   src_height=height))
            plan.counts[use, "as stored"] += 1
            return store.add(pixels, pals)
        shift, cap = rule
        source = np.asarray(pixels, np.uint8)
        height, width = source.shape
        if surface:      # halve the stored one-load size, not the period
            native = store.probe(source, pals, True)
            if native is None:
                return store.add(source, pals, surface=True)
            source, size = n64_tiles.surface_period(source), (native.width, native.height)
        else:
            size = (width, height)
            while cap and shift < artbudget.MAX_SHIFT:
                probe = store.probe(artbudget.reduced(source, looks[0], shift, size), pals)
                if probe is None or len(probe.pieces) <= cap:
                    break
                shift += 1
        while shift and not np.any(artbudget.reduced(source, looks[0], shift, size) != n64_tiles.TRANSPARENT):
            shift -= 1   # the reduction left no opaque texel
        plan.counts[use, ("as stored", "1/2", "1/4")[shift]] += 1
        if not shift:
            return store.add(pixels, pals, surface=surface)
        item = store.add(artbudget.reduced(source, looks[0], shift, size), pals, surface=surface)
        return None if item is None else (item[0], dataclasses.replace(item[1], src_width=width, src_height=height))

    usage_weights = np.zeros(256)    # source index use over the stored tiles: weights of the shade levels' brightness
    used_sets = sorted({t for _, t, _ in maps}) if tiles_mode == "used" else \
        sorted(cart.keep) if closed else list(range(len(games)))
    keep = dict(cart.keep) if closed else None
    if closed and broken and broken[0] == "absent-weapons":
        weapons = {int(num) for ident, name, data in blood_qav.all_qavs(extract) if ident < artbudget.WEAPON_QAVS
                   for num in blood_qav.tiles(blood_qav.read(data, name))}
        keep = {t: tiles - (weapons - named[t]) for t, tiles in keep.items()}
    for tileset in used_sets:
        tiles = sets[tileset]
        count = max(tiles) + 1
        wanted = {n: tiles[n] for n in sorted(keep[tileset])} if closed else \
            tiles if tiles_mode == "all" else {n: tiles[n] for n in usage[tileset].tiles()}
        # Tiles the maps draw on repeating surfaces get the surface version
        # (one TMEM load, wraps); tiles drawn otherwise, or not by any map,
        # the sprite version; a tile drawn both ways gets both. A star-field
        # sky tile keeps only its sprite version, point sampled (n64-tiles.md 2).
        stars = {num for num in usage[tileset].sky - usage[tileset].repeat
                 if num in wanted and n64_tiles.star_field(tiles[num].pixels, colours.base)}
        surfaces = (usage[tileset].repeat | usage[tileset].sky) - stars
        entries, seconds, formats, errors = {}, {}, {}, {}
        for num in sorted(wanted):
            pals = sorted(p for p in usage[tileset].pals.get(num, {0}) if p in looks)
            pixels = tiles[num].pixels
            # Blood's fire tile is rewritten by the game at run time (in both tile sets);
            # its ART pixels are a placeholder never shown. Store frame 0 of the
            # generator (blood-view.md 3.5).
            if num == fire.TILE:
                pixels = fire.frames(extract, 1)[0]
            surface = num in surfaces
            sprite = not surface or num in usage[tileset].sprites
            item = add(tileset, num, pixels, pals, not sprite)
            second = add(tileset, num, pixels, pals, True) if surface and sprite and item is not None else None
            if plan:
                if second is artbudget.DROP:
                    second = None
                if item is artbudget.DROP:
                    if second is None:
                        continue                     # not in the store: format 0
                    item, second = second, None      # the surface version is the tile's one entry
            usage_weights += np.bincount(np.asarray(pixels, np.uint8).ravel(), minlength=256)
            entries[num] = n64_tiles.EMPTY if item is None else item
            formats[num] = "empty" if item is None else n64_tiles.FMT_NAMES[item[1].fmt]
            if second is not None:
                seconds[num] = second
            if surface and item is not None:
                cooked = (seconds.get(num) or item)[1]
                errors[num] = (n64_tiles.FMT_NAMES[cooked.fmt], cooked.width, cooked.height, round(cooked.error, 2))
        if broken and broken[0] == "missing-tile":
            entries.pop(int(broken[1]))
            seconds.pop(int(broken[1]), None)
        # An animation does not change sharpness from frame to frame: when one of its frames stays point
        # sampled (n64-tiles.md 3), so do all of them.
        def cooked_point(item):
            return item not in (None, n64_tiles.EMPTY) and bool(item[1].flags & n64_tiles.FLAG_POINT)
        point = set(stars)
        for num in entries:
            frames = n64_map.animation_frames(tiles, num)
            if any(cooked_point(entries.get(f)) or cooked_point(seconds.get(f)) for f in frames):
                point.update(f for f in frames if f in entries)
        sections[ID_TILEDIR + 2 * tileset] = n64_tiles.directory(count, entries, 0, seconds, point)
        sections[ID_TILEMETA + 2 * tileset] = n64_tiles.metadata(count, tiles)
        surface_errors = [e[3] for e in errors.values()]
        # CI tiles with transparent texels: their outline's error under the filter, and which of them stay
        # point sampled (their own error, or a frame of their animation's).
        fringes = {f"{num}{'s' if version else ''}": [n64_tiles.FMT_NAMES[c.fmt], round(c.fringe, 2), num in point]
                   for version, table in ((0, entries), (1, seconds)) for num, item in sorted(table.items())
                   if item is not n64_tiles.EMPTY and (c := item[1]).flags & n64_tiles.FLAG_MASKED
                   and c.fmt in (n64_tiles.FMT_CI4, n64_tiles.FMT_CI8)}
        report["tilesets"][games[tileset]] = {
            "tile_numbers": count, "stored": len(entries),
            "ci4": sum(1 for f in formats.values() if f == "CI4"),
            "ci8": sum(1 for f in formats.values() if f == "CI8"),
            "i4": sum(1 for f in formats.values() if f == "I4"),
            "ia4": sum(1 for f in formats.values() if f == "IA4"),
            "empty": sum(1 for f in formats.values() if f == "empty"),
            "pieces": sum(len(e[1].pieces) for e in list(entries.values()) + list(seconds.values())
                          if e is not n64_tiles.EMPTY),
            "surface_tiles": len(errors), "second_versions": len(seconds),
            "surface_formats": {f: sum(1 for e in errors.values() if e[0] == f) for f in ("I4", "IA4", "CI4", "CI8")},
            "surface_error_bins": {f"<{b}": sum(1 for e in surface_errors if lo <= e < b)
                                   for lo, b in ((0, 2), (2, 4), (4, 6), (6, 8), (8, 12), (12, 1e9))},
            "surface_tiles_detail": {str(n): list(e) for n, e in sorted(errors.items())},
            "filtered_cutouts": sum(1 for f in fringes.values() if not f[2]),
            "point_tiles": sorted((k for k, f in fringes.items() if f[2]), key=lambda k: int(k.rstrip("s"))),
            "point_frames": len(point),
            "fringe_detail": fringes,
        }
    # Voxel model impostors (n64-models.md), after every tile so the tiles' texel offsets do not move;
    # each model's pictures are judged under the palette swaps the maps use with its tile.
    if models:
        tile_map = extract.voxel_map()

        def model_pals(number):
            pals = {0}
            for tile in np.flatnonzero(tile_map == number):
                for tileset in used_sets:
                    pals |= usage[tileset].pals.get(int(tile), set())
            return tuple(sorted(p for p in pals if p in looks))
        sections[n64_models.SECTION_ID], report["models"] = n64_models.section(
            {number: model for number, (_, model) in extract.voxels().items()}, tile_map, store, model_pals)
    texels = store.texels()
    for tileset in used_sets:        # the directories carry the store's size
        ident = ID_TILEDIR + 2 * tileset
        sections[ident] = sections[ident][:12] + struct.pack(">I", len(texels)) + sections[ident][16:]
    sections[ID_PALETTES] = n64_tiles.palettes(colours, usage_weights)
    sections[ID_TABLES] = math_tables(extract)
    sections[ID_TEXELS] = texels
    rows = []
    for index, (name, tileset, m) in enumerate(maps):
        ident = ID_MAP + 2 * index
        core, sizes = n64_map.core(m, per_map[name], links[name][0], tileset)
        sizes["unpaired_markers"] = links[name][1]
        sizes["snapshot"] = str(snapshots[name]) if snapshots and name in snapshots else None
        if broken and broken[0] == "map-version":
            core = core[:4] + struct.pack(">I", 0x7fffffff) + core[8:]
        sections[ident] = core
        sections[ident + 1] = n64_map.extension(m, (growth or {}).get(name, n64_map.XSPRITE_GROWTH))
        sizes["game_bytes"] = len(sections[ident + 1])
        report["maps"][name] = sizes
        if not (broken and broken[0] == "no-map" and broken[1] == name):
            rows.append((name, ident, tileset))
    sections[ID_MAPS] = map_directory(rows)
    # The simulation's texel query (n64-masks.md): every tile of every set, one bitmaps section
    # (a cart: of the sets it stores, which begin with set 0).
    masked = len(sets) if not closed else max(used_sets) + 1
    if masked != len(used_sets) and closed:
        raise ValueError(f"cart {cart.cart.name}: tile sets {used_sets} do not begin with set 0")
    masks, stats = n64_masks.sections(sets[:masked])
    sections.update(masks)
    report["masks"] = {**{games[t]: stats[t] for t in range(masked)}, "bits": stats["bits"]}
    if game:
        resources = n64_game.sections(extract)
        sections.update(resources)
        report["game"] = {n64_game.NAMES[ident - n64_game.ID_BASE]: len(data) for ident, data in resources.items()}
    if sound:
        audio = dict(n64_snd.sections(extract.root, cache=snd_cache))
        if music:
            audio.update(n64_music.sections(extract.root, cache=snd_cache,
                                            **({"tracks": cart.tracks} if cart is not None else {})))
        else:
            # no CD music (the shareware): the MIDI songs (architecture D31)
            midi, midi_report = n64_midi.sections(n64_midi.blood_songs(extract), cache=snd_cache)
            audio.update(midi)
            if midi_report:
                report["midi"] = midi_report
        sections.update(audio)
        report["sound"] = {str(ident): len(data) for ident, data in sorted(audio.items())}
    if ui:
        if cart is not None:
            sections[n64_ui.SECTION_ID] = n64_ui.section(extract, cart.cart.look, cart.cart.ident,
                                                         [games[t] for t in used_sets] if closed else None)
        else:
            sections[n64_ui.SECTION_ID] = n64_ui.section(extract, look)
        report["ui"] = len(sections[n64_ui.SECTION_ID])
    restab = _restab()
    if lists:
        _, base = restab.build(sections.items(), {i for i in sections if compressible(i)}, lz_cache)
        directory = {row[0] for row in rows} & set(lists)
        listed = [(index, name, blood_map.load(extract, name)) for index, (name, _, _) in enumerate(maps) if name in directory]
        # One scratch directory per cook: concurrent cooks share lz_cache.
        made, report["lists"] = n64_lists.sections(base, listed, extract.root,
                                                   tempfile.mkdtemp(prefix="lists-work-", dir=lz_cache))
        sections.update(made)
    if broken and broken[0] == "oversize":
        # A filler that leaves the pack at ROM offset 2 MiB ending 16 bytes past the cart.
        table, pack = restab.build(list(sections.items()) + [(ID_FILLER, b"\0")], {i for i in sections if compressible(i)},
                                   lz_cache)
        sections[ID_FILLER] = bytes(CART_BYTES - ROM_PACK_OFFSET + 16 - len(pack) + 16)
    table, pack = restab.build(sections.items(), {i for i in sections if compressible(i)}, lz_cache)
    if broken and broken[0] in ("lz-stored", "lz-stream", "lz-raw"):
        first = ID_MAP
        if broken[0] == "lz-stored":
            _, rows = restab.parse(table)
            offset, size, stored = next((r[1], r[2], r[4]) for r in rows if r[0] == first)
            if stored == size:
                raise ValueError(f"--break lz-stored: section {first} is not compressed")
            pack = pack[:offset + stored // 2] + bytes([pack[offset + stored // 2] ^ 0xff]) + pack[offset + stored // 2 + 1:]
        elif broken[0] == "lz-stream":
            def far(body):
                at = _first_sequence(body)[1]
                body[at:at + 2] = b"\xff\xff"
            pack = _reseal(restab, pack, first, far)
        else:
            def literal(body):
                body[_first_sequence(body)[0]] ^= 0x01
            pack = _reseal(restab, pack, first, literal)
    _, rows = restab.parse(table)
    report["store"] = dict(store.stats, texel_bytes=len(texels))
    if plan:
        report["art"]["tiles"] = {f"{use}: {what}": count for (use, what), count in sorted(plan.counts.items())}
        if plan.reduced:
            report["art"]["rows"] = plan.reduced   # [tile set, tile, width, height, pieces, pieces after]
    report["sections"] = {str(r[0]): {"raw": r[2], "stored": r[4], "room": r[5]} for r in rows}
    kinds = {}
    for ident, _, size, _, stored, _ in rows:
        kind = section_kind(ident)
        totals = kinds.setdefault(kind, {"sections": 0, "raw": 0, "stored": 0, "cart": 0})
        totals["sections"] += 1
        totals["raw"] += size
        totals["stored"] += stored
        totals["cart"] += (stored + 15) & ~15
    report["kinds"] = kinds
    report["pack_bytes"] = len(pack)
    report["table_bytes"] = len(table)
    report["rom_end"] = ROM_PACK_OFFSET + len(pack)
    return pack, report


def section_kind(ident):
    """The report's name for a section id's kind (n64-pack.md section 2)."""
    if n64_lists.ID_BASE <= ident < ID_FILLER:
        return "static lists"
    if ident >= ID_MAP:
        return "map cores" if ident % 2 == 0 else "map records"
    names = {ID_PALETTES: "TPAL", ID_TABLES: "TABL", ID_TEXELS: "TEXL", ID_MAPS: "MAPS", 5: "sound effects",
             6: "sound effects", 7: "music", 8: "music", 26: "MIDI songs", 27: "MIDI bank", ID_TILEDIR: "TDIR",
             ID_TILEDIR + 2: "TDIR",
             ID_TILEDIR_HALF: "TDIR", n64_models.HALF_SECTION_ID: "B64M",
             ID_TILEMETA: "TMET", ID_TILEMETA + 2: "TMET", n64_masks.ID_DIR: "MDIR", n64_masks.ID_DIR + 2: "MDIR",
             n64_masks.ID_BITS: "MBIT", n64_models.SECTION_ID: "B64M", 36: "game QAV", 38: "UI", ID_FILLER: "filler"}
    return names.get(ident, "game resources" if 32 <= ident <= 37 else f"id {ident}")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data-set", choices=sorted(DATA_SETS), default="retail")
    ap.add_argument("--data", type=pathlib.Path, help="the extract (default: the data set's)")
    ap.add_argument("--maps", help="comma-separated map names, lower case (with --cart: default the cart's)")
    ap.add_argument("--cart", choices=sorted(carts.CARTS), help="one cart of the two-cart set (tools/cook/carts.py)")
    ap.add_argument("--tiles", choices=("used", "all"), default="used")
    ap.add_argument("--limit", type=float, default=n64_tiles.ERROR_LIMIT)
    ap.add_argument("--cache", type=pathlib.Path, help="tile cache (default: the data set's tiles-v<version>)")
    ap.add_argument("--report", type=pathlib.Path)
    ap.add_argument("--break", dest="broken")
    ap.add_argument("--snapshot", action="append", default=[], metavar="MAP=SNAP")
    ap.add_argument("--game", action="store_true")
    ap.add_argument("--xsprite-growth", action="append", default=[], metavar="MAP=N")
    ap.add_argument("--sound", action="store_true")
    ap.add_argument("--ui", action="store_true")
    ap.add_argument("--lists", nargs="?", const="", default=None, metavar="MAPS")
    ap.add_argument("--no-intensity", dest="intensity", action="store_false")
    ap.add_argument("--no-models", dest="models", action="store_false")
    ap.add_argument("--art", default="", metavar="CLASS=RULE,...")
    ap.add_argument("--fixtures", default=artbudget.FIXTURES, help="the oracle fixtures (--art: sprites seen in play)")
    ap.add_argument("--lz-cache", type=pathlib.Path, help="compressed stream cache (default: the data set's)")
    ap.add_argument("-o", "--output", required=True, type=pathlib.Path)
    ns = ap.parse_args(argv)
    data_set = DATA_SETS[ns.data_set]
    data = ns.data or data_set.root
    if data_set.confined:
        if ns.snapshot or ns.art:
            ap.error(f"--data-set {ns.data_set}: --snapshot and --art read data outside the set")
        data_set = dataclasses.replace(data_set, root=pathlib.Path(data))
    if ns.cart and ns.data_set != "retail":
        ap.error("--cart: the two-cart set is of the retail data")
    if not ns.maps and not ns.cart:
        ap.error("--maps or --cart is required")
    tile_cache = ns.cache or data_set.cache / f"tiles-v{n64_tiles.TEXEL_VERSION}"
    lz_cache = ns.lz_cache or data_set.cache
    snd_cache = n64_snd.CACHE if data_set.cache == CACHE else data_set.cache / "snd-codec"
    names = [n for n in (ns.maps or "").split(",") if n]
    broken = None
    if ns.broken:
        kind, _, value = ns.broken.partition("=")
        if kind not in BREAKS:
            ap.error("unknown --break")
        broken = (kind, value)
    inputs = None
    try:
        if data_set.confined:
            shareware_files(data)
            inputs = confine(allowed_roots(data_set), data)
        extract = Extract(data)
        cart = carts.plan(extract, ns.cart) if ns.cart else None
        if cart:
            names = names or list(cart.maps)
            if set(names) - set(cart.maps):
                ap.error(f"--cart {ns.cart}: maps not on the cart: {sorted(set(names) - set(cart.maps))}")
        snapshots = {}
        for item in ns.snapshot:
            name, _, path = item.partition("=")
            if not path or name not in names:
                ap.error(f"--snapshot {item}: expected MAP=PATH for a map in --maps")
            snapshots[name] = pathlib.Path(path)
        growth = {}
        for item in ns.xsprite_growth:
            name, _, count = item.partition("=")
            if not count.isdigit() or name not in names:
                ap.error(f"--xsprite-growth {item}: expected MAP=N for a map in --maps")
            growth[name] = int(count)
        lists = ()
        if ns.lists is not None:
            lists = [n for n in ns.lists.split(",") if n] or names
            if set(lists) - set(names):
                ap.error(f"--lists: maps not in --maps: {sorted(set(lists) - set(names))}")
        if lists and snapshots:
            ap.error("--lists: the lists are of the maps as stored, not of --snapshot tables")
        if lists and not ns.game:
            ap.error("--lists needs --game: the lists' hashes are of the world as the game starts the map")
        art = artbudget.parse_art(ns.art)
        pack, report = cook(extract, names, ns.tiles, ns.limit, tile_cache, broken, snapshots, ns.game, growth,
                            ns.sound, ns.intensity, ns.ui, lz_cache, ns.models, art, ns.fixtures,
                            data_set.music, data_set.look, snd_cache, lists, cart)
        if inputs is not None:      # read before the output is written: the output may lie below the data
            report["inputs"] = {os.path.relpath(p, os.path.realpath(data)):
                                hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest() for p in sorted(inputs)}
            shareware_inputs(report["inputs"])
    except (OSError, ValueError, KeyError) as error:
        print(f"n64_pack: {error}", file=sys.stderr)
        return 1
    ns.output.parent.mkdir(parents=True, exist_ok=True)
    ns.output.write_bytes(pack)
    if ns.report:
        ns.report.write_text(json.dumps(report, indent=1, sort_keys=True) + "\n")
    store = report["store"]
    cutouts = report["tilesets"].values()
    print(f"n64_pack: {len(names)} maps, {store['tiles']} tiles ({store['CI4']} CI4, {store['CI8']} CI8, "
          f"{store['I4']} I4, {store['IA4']} IA4; {store['surfaces']} surface versions; "
          f"CI cut-outs {sum(t['filtered_cutouts'] for t in cutouts)} filtered, "
          f"{sum(len(t['point_tiles']) for t in cutouts)} point sampled; "
          f"{store['pieces']} pieces, {store['texel_bytes']} texel bytes), pack {len(pack)} bytes")
    if "models" in report:
        m = report["models"]
        print(f"n64_pack: models: {m['models']} models, {m['tiles']} tiles mapped, {m['views']} views "
              f"({m['CI4']} CI4, {m['CI8']} CI8, {m['empty_views']} empty, {m['point']} point sampled; "
              f"{m['pieces']} pieces, {m['texel_bytes']} texel bytes; counted in the line above)")
    for kind, totals in sorted(report["kinds"].items()):
        print(f"n64_pack: {kind}: {totals['sections']} sections, {totals['raw']} bytes as used, "
              f"{totals['stored']} stored ({totals['cart']} on the cart)")
    for name, row in (report.get("lists") or {}).items():
        print(f"n64_pack: lists {name}: {row['sectors']} sectors, {row['raw']} bytes raw, {row['stored']} stored, "
              f"section {row['bytes']} bytes ({row['bake']})")
    print(f"n64_pack: pack {len(pack)} bytes at ROM offset {ROM_PACK_OFFSET}: the cart ends at {report['rom_end']} "
          f"of {CART_BYTES} ({CART_BYTES - report['rom_end']} free)")
    for name, digest in (report.get("inputs") or {}).items():
        print(f"n64_pack: input {name} sha256 {digest}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
