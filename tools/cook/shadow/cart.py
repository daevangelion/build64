# SPDX-License-Identifier: MIT
"""Shadow Warrior cart set, one game a cart (architecture D28): cook every
section a cart needs with the cook's native writers, measure the cart
against 64 MiB, and write the pack.

    python3 -m tools.cook.shadow.cart --cart sw|td|wt|sw-shareware [--data DIR] [--derived DIR]
        [--maps NAME,...] [--snapshot NAME=SNAP ...] [--no-audio] [--lists] [--ui]
        [-o PACK] [--cache DIR] [--report JSON] [--jobs N]
        [--music-bits 4|3] [--music-rate HZ] [--video-scale 1|2]

    sw  Shadow Warrior: SW.GRP's tiles, 28 maps, effects and cutscenes
    td  Twin Dragon: SW.GRP with dragon/ over it: SW's tiles with Twin
        Dragon's own, 28 maps (its 16 and the 12 SW maps they do not
        replace), SW's effects and cutscenes with its own
        (same-named files replaced)
    wt  Wanton Destruction: WT.GRP's tiles, 32 maps, effects and cutscenes
    sw-shareware  Shadow Warrior shareware v1.2 (src-sw-shareware.md; data
        $B64_WORK/data/sw-shareware, unpacked by shadow/shareware.py): the
        game sw over the shareware's SW.GRP and SW.RTS, each checked by
        SHA-256: its tiles, its 4 maps, effects, taunts, the cutscenes
        SW.ANM and SWEND.ANM (rows 0 and 1, the only two it has), no music
        (no CD tracks; its MIDI songs are not synthesised, D5, as Blood's
        shareware). Its palette swaps must be palookup.bin (--derived; the
        oracle's export or make sw-derived's, the same bytes) with the
        pinned SHA-256: the shareware's PALETTE.DAT is the registered
        game's byte for byte, so the game builds the same tables; without
        that file the cook fails, never a lookup-0 cart.
        Edition 3 (specs/sw-sim.md 4.1: the game's shareware checks apply);
        the front end's texts are SW's (specs/sw-ui.md 4), episode 2
        absent with its maps

--data       the cart's data directory (default: per cart, above)
--derived    the oracle's palette export (default $B64_WORK/data/sw-derived)
--maps       only these maps (directory names: the file name in lower case
             without .MAP, e.g. '$bullet', 'tank'); the tile set stays whole
--snapshot   draw NAME from an oracle world snapshot's tables (B64S,
             specs/sw-oracle-fixtures.md 6; live sprites in index order):
             a posed world for pictures. Links, sky and start still come
             from the cooked map file
--no-audio   leave out effects, music and cutscenes (picture packs)
--lists      add each map's static lists section (n64-pack.md 7): rule S
             (specs/sw-static.md, shadow/static.py) picks the sectors, the
             engine's host build with no game linked bakes them from the
             cooked maps (n64_lists, about a minute); not with --snapshot
--ui         add the front end's UI section 38 (n64-ui.md, version 2;
             shadow/ui.py, specs/sw-ui.md 5 and 10) and the glyph tiles of
             its fonts to the tile set

Every cart holds the game's whole tile set (one tile set, identical tiles
sharing texels), every distinct effect and cutscene file once, and the 13
CD tracks.

Sections, with n64_pack's ids and formats: TPAL 1, TABL 2, TEXL 3, MAPS 4,
SNDN/SFXB 5/6 (the name-keyed sample directory, n64-snd.md 3.1: every VOC
file and the taunts RTS01..RTS10; the effect table itself is the game's,
sw-data.md 5), MUSD/MUSB 7/8, TDIR/TMET 16/17, MDIR 20 and MBIT 21, B64M 24
(voxel impostors of SWVOXFIL.TXT, one model per distinct file, rows by the
pivot: sw-cook.md 5), cutscenes 39 (n64_cuts, rows in the game's
animation order 0..3), game resources 40 PALETTE (PALETTE.DAT's 768 bytes),
41 PLOCK (SWPLOCK.TXT as u16 pairs) and 42 EDITION (n64-game.md), map
cores 256+2m (version 5: the horizon scale) and their records 257+2m (B64X
with no records), with --lists the static lists 0x4000+m. Sections read
whole behind a loading screen are stored compressed (n64_pack.compressible).

Maps (specs/sw-cook.md, shadow/maps.py): the marked sector groups shifted
(the markers kept for the game to delete), alignment 48 cleared, the sky's
pskybits and horizon scale from the sky marker (parallax type 1, every sky
offset 0), plain mirrors (link surface 2) and windows (surface 3); each
map's tile list also names the run-time tiles it needs (2356 and 2357 for
341 and 342, 6000 + k per mirror) and the parental lock's replacements of
its wall, floor and ceiling tiles. Visibility is sector 0's `extra` when
that is not -1, else 512 (sw-data.md 1; the game sets that `extra` to 0).
Maps whose walls break build_map's rules are cooked as they are (sw-data.md
4) and listed in the report ("wall_defects"). Tiles 340, 2356, 2357 and
6000..6007 are empty (0 x 0, sw-cook.md 4). Tiles are judged under the
palette swaps of the oracle's export when it exists (source.py), else under
lookup 0 (a `pal` without a table, 12, draws as `pal` 0: sw-data.md 2);
shade level l shows row min(l, 31)."""
import argparse
import collections
import dataclasses
import hashlib
import json
import multiprocessing
import os
import pathlib
import struct
import sys
import tempfile
import types
import zlib
from concurrent.futures import ThreadPoolExecutor

import numpy as np

from .. import (CONTENT, build_map, n64_cuts, n64_game, n64_lists, n64_map, n64_masks, n64_midi, n64_models,
                n64_music, n64_pack, n64_snd, n64_tiles, n64_ui, src_anm, src_art, src_voc, tilefmt, tilescale)
from ..strict import need
from . import maps as swmaps
from . import shareware
from . import ui as swui
from .source import ANIMATIONS, DATA, DERIVED, SHAREWARE, Data

Cart = collections.namedtuple("Cart", "game data music animations pinned")
# A cart is one game of source.GAMES over a data directory; pinned: data files checked by SHA-256 (shareware.FILES).
CARTS = {"sw": Cart("sw", DATA, True, ANIMATIONS, ()), "td": Cart("td", DATA, True, ANIMATIONS, ()),
         "wt": Cart("wt", DATA, True, ANIMATIONS, ()),
         "sw-shareware": Cart("sw", SHAREWARE, False, ANIMATIONS[:2], ("SW.GRP", "SW.RTS"))}
EDITIONS = {"sw": 0, "td": 1, "wt": 2, "sw-shareware": 3}    # eng_edition by cart (specs/sw-sim.md 4.1)
# The oracle's palette export (source.palookup) the shareware cart requires: sw-derived/manifest.json's
# palookup.bin, built by the game from PALETTE.DAT (the shareware's is the registered game's, byte for byte).
PALOOKUP_SHA256 = "1fb6dcc404d8d844fcb99bf2b4e90b3ebea85a651f2cd161d353440011d97c63"
ID_CUTS = 39
ID_PALETTE, ID_PLOCK, ID_EDITION = (n64_game.ID_BASE + t for t in (n64_game.PALETTE, n64_game.PLOCK, n64_game.EDITION))
CART_BYTES = n64_pack.CART_BYTES
RESIDENT = n64_pack.ROM_PACK_OFFSET          # resident image, code units: the pack starts at 2 MiB
DEFAULT_VISIBILITY = 512
# The sprite pool P of every map core (n64-map.md 1, offset 28): Main's provisional 3,072 (2026-12-06;
# fight-heavy $YAMATO reached 2,079 live sprites, over Blood's 2,048).
SPRITE_POOL = 3072
NO_TILE = np.zeros((0, 0), np.uint8)
SPRITE_INVISIBLE = 0x8000     # sprite cstat bit 15


def map_view(pm, snapshot=None):
    """The cooked map (shadow/maps.py) in the shape n64_map.core and Usage
    read, with the sky and visibility the game gives it (sw-data.md 1,
    sw-cook.md 7). snapshot: (sectors, walls, sprites) drawn in place of the
    cooked tables."""
    c = swmaps.cook(pm)
    extra = pm.map.sectors[0].extra if pm.map.sectors else -1
    x, y, z, ang, sect = c.start
    head = types.SimpleNamespace(visibility=DEFAULT_VISIBILITY if extra == -1 else extra, parallaxtype=1,
                                 pskybits=c.pskybits, posx=x, posy=y, posz=z, ang=ang, cursectnum=sect)
    tables = snapshot or (c.sectors, c.walls, c.sprites)
    return types.SimpleNamespace(map=build_map.BuildMap(*tables, pm.label), header=head, sky=[0] * 16,
                                 label=pm.label, cooked=c)


def locked_view(m, lock):
    """The map with the parental lock's swaps of wall, floor and ceiling
    pictures (sw-cook.md 8), for its tile list."""
    def swap(num):
        return lock.get(num, num)
    sectors = [s._replace(ceilingpicnum=swap(s.ceilingpicnum), floorpicnum=swap(s.floorpicnum)) for s in m.map.sectors]
    walls = [w._replace(picnum=swap(w.picnum), overpicnum=swap(w.overpicnum)) for w in m.map.walls]
    return types.SimpleNamespace(map=build_map.BuildMap(sectors, walls, [], m.label), header=m.header, sky=m.sky,
                                 label=m.label)


def map_usage(m, tiles, lock):
    """The map's Usage: what it draws, what the parental lock's swaps draw,
    and the run-time tiles of sw-cook.md 4."""
    u = n64_map.Usage().scan(m, tiles)
    u.merge(n64_map.Usage().scan(locked_view(m, lock), tiles))
    c = m.cooked
    for num in swmaps.run_time_tiles(c.sectors, c.walls, c.sprites, c.mirrors):
        u.pals.setdefault(num, set()).add(0)
    return u


def empty_tiles(tiles):
    """The game's tile dict with the tiles of sw-cook.md 4 empty (0 x 0):
    340 (its animation word kept), 2356, 2357 and 6000..6007."""
    out = dict(tiles)
    for num in swmaps.EMPTY_TILES:
        anim = tiles[num].anim if num in tiles else src_art.picanm(0)
        out[num] = src_art.Tile(num, 0, 0, anim, NO_TILE)
    return out


def records(data):
    """The map's game records section (n64-map.md 5): no records (Shadow
    Warrior's map files have none), source version 0x0700 (map version 7),
    the CRC-32 of the whole map file in the CRC field."""
    return n64_map.RECORDS_HEADER.pack(b"B64X", n64_map.RECORDS_VERSION, n64_map.RECORDS_HEADER.size, 0, 0, 0, 0,
                                       0x0700, 0, 0, zlib.crc32(data), 0)


# ---------------------------------------------------------------- tiles

_WORKER = None


def _warm_init(colours, limit, cache, intensity):
    global _WORKER
    looks = {pal: tilefmt.Lookup(colours.shade0(pal)) for pal in colours.lookups}
    _WORKER = n64_tiles.Store(looks, limit, cache, intensity)


def _warm(job):
    pixels, pals, surface = job
    _WORKER.probe(pixels, pals, surface)


def _warm_half(job):
    """A version's half-resolution picture (half_picture), its cooked tile
    warmed in the tile cache: ((num, surface), picture)."""
    num, pixels, pals, surface = job
    full = _WORKER.probe(pixels, pals, surface)
    small = half_picture(pixels, _WORKER.looks[0], surface, (0, full))
    if np.any(small != n64_tiles.TRANSPARENT):
        _WORKER.probe(small, pals, surface)
    return (num, surface), small


def tile_jobs(tiles, usage, colours):
    """[(num, pixels, pals, surface version, sprite version)] of every tile
    with texels."""
    stars = {num for num in usage.sky - usage.repeat
             if num in tiles and tiles[num].width and n64_tiles.star_field(tiles[num].pixels, colours.base)}
    surfaces = (usage.repeat | usage.sky) - stars
    out = []
    for num in sorted(tiles):
        if not tiles[num].width * tiles[num].height:
            continue
        pals = sorted(p for p in usage.pals.get(num, {0}) if p in colours.lookups) or [0]
        surface = num in surfaces
        out.append((num, tiles[num].pixels, pals, surface, not surface or num in usage.sprites))
    return out, stars


def pow2_at_least(n):
    return 1 << max(0, int(n) - 1).bit_length()


def large_skies(store, tiles, usage, jobs):
    """Sky tiles (not star fields) whose surface version would be reduced to
    fit one TMEM load: they keep their sprite version at source size, in
    pieces, for the sky (n64-tiles.md 2), and their surface version only
    when repeating surfaces draw them too."""
    out = set()
    for num, pixels, pals, surface, _ in jobs:
        if num not in usage.sky or not surface:
            continue
        cooked = store.probe(pixels, pals, True)
        t = tiles[num]
        if cooked is not None and (cooked.width, cooked.height) != (pow2_at_least(t.width), pow2_at_least(t.height)):
            out.add(num)
    return out


def tileset_sections(store, tiles, jobs, stars, sky_first=(), halve=None):
    """TDIR (store size patched later) and TMET of the cart's tile set, the
    source index weights, and its report. Tiles of 0 x 0 are empty entries.
    sky_first: large sky tiles whose second entry (the surface version, for
    repeating surfaces) the sky does not draw. halve: (num, pixels, pals,
    surface, full item) -> the version's halved item or None (kept as the
    full set's); with it also the half-resolution TDIR (n64-tiles.md 6)."""
    entries, seconds, formats = {}, {}, {}
    half_entries, half_seconds, half_first, half_second = {}, {}, set(), set()
    weights = np.zeros(256)
    for num, pixels, pals, surface, sprite in jobs:
        item = store.add(pixels, pals, surface=not sprite)
        second = store.add(pixels, pals, True) if surface and sprite and item is not None else None
        weights += np.bincount(np.asarray(pixels, np.uint8).ravel(), minlength=256)
        entries[num] = n64_tiles.EMPTY if item is None else item
        formats[num] = "empty" if item is None else n64_tiles.FMT_NAMES[item[1].fmt]
        if second is not None:
            seconds[num] = second
        if halve is not None:
            small = halve(num, pixels, pals, not sprite, item) if item is not None else None
            half_entries[num] = small or entries[num]
            if small:
                half_first.add(num)
            if second is not None:
                small = halve(num, pixels, pals, True, second)
                half_seconds[num] = small or second
                if small:
                    half_second.add(num)
    for num, tile in tiles.items():
        if not tile.width * tile.height:
            entries[num] = n64_tiles.EMPTY
            half_entries[num] = n64_tiles.EMPTY
            formats[num] = "empty"

    def point_of(item):
        return item not in (None, n64_tiles.EMPTY) and bool(item[1].flags & n64_tiles.FLAG_POINT)

    def point_set(entries, seconds):
        point = set(stars)
        for num in entries:
            frames = n64_map.animation_frames(tiles, num)
            if any(point_of(entries.get(f)) or point_of(seconds.get(f)) for f in frames):
                point.update(f for f in frames if f in entries)
        return point
    count = max(tiles) + 1
    report = {"tile_numbers": count, "stored": len(entries), "second_versions": len(seconds),
              **{f.lower(): sum(1 for v in formats.values() if v == f) for f in ("CI4", "CI8", "I4", "IA4")},
              "empty": sum(1 for v in formats.values() if v == "empty")}
    out = {n64_pack.ID_TILEDIR: n64_tiles.directory(count, entries, 0, seconds, point_set(entries, seconds),
                                                    set(sky_first) & set(seconds)),
           n64_pack.ID_TILEMETA: n64_tiles.metadata(count, tiles)}
    if halve is not None:
        out[n64_pack.ID_TILEDIR_HALF] = n64_tiles.directory(count, half_entries, 0, half_seconds,
                                                            point_set(half_entries, half_seconds),
                                                            set(sky_first) & set(half_seconds), (half_first, half_second))
        report["half_first"] = len(half_first)
        report["half_second"] = len(half_second)
    return out, weights, report


def half_size(n):
    return max(1, (int(n) + 1) // 2)


def half_picture(pixels, look, surface, full):
    """The source indices a version of the half-resolution set (n64-tiles.md
    6) is cooked from: a sprite version, the picture with both sides halved
    (rounding up); a surface version, its period resampled to half the full
    set's one-load size (powers of two; a side of 1 stays). Box filtered on
    the displayed colours, mapped back to the indices the tile uses
    (tilescale)."""
    source = np.asarray(pixels, np.uint8)
    if surface:
        cooked = full[1]
        return tilescale.resample(n64_tiles.surface_period(source), look, half_size(cooked.width) if cooked.width > 1 else 1,
                                  half_size(cooked.height) if cooked.height > 1 else 1)
    return tilescale.resample(source, look, half_size(source.shape[1]), half_size(source.shape[0]))


def half_kept(num, tiles, usage):
    """A tile the half-resolution set stores as the full set does: sky tiles
    (usage.sky: star fields and large skies too) and tiles at most
    n64_tiles.HALF_KEEP wide and high."""
    t = tiles[num]
    return num in usage.sky or (t.width <= n64_tiles.HALF_KEEP and t.height <= n64_tiles.HALF_KEEP)


def halves(store, tiles, usage, look, pictures):
    """The cook's halve callable for tileset_sections: every version halved
    except those half_kept and a reduction that leaves no opaque texel.
    pictures: {(num, surface): half_picture} made ahead (_warm_half)."""
    def halve(num, pixels, pals, surface, full):
        t = tiles[num]
        if half_kept(num, tiles, usage):
            return None
        small = pictures.get((num, surface))
        if small is None:
            small = half_picture(pixels, look, surface, full)
        if not np.any(small != n64_tiles.TRANSPARENT):
            return None
        item = store.add(small, pals, surface=surface)
        if item is None:
            return None
        return item[0], dataclasses.replace(item[1], src_width=t.width, src_height=t.height)
    return halve


def lookup_weights(tiles, cooked):
    """{pal: (256,)} the weights of each non-zero lookup's brightness rows
    (n64-tiles.md 3): every wall, floor, ceiling and visible sprite of the
    maps (shadow/maps.Cooked tables) drawn with that pal adds its tile's
    source index frequencies (transparent texels left out, summing to 1).
    A lookup that shifts hue as it darkens (pal 11 on $SHRINE's walls, tile
    2608) is judged on what it colours, each placed surface once, not on the
    whole store; lookup 0 keeps the store's weights."""
    freq, out = {}, {}

    def add(num, pal):
        if not pal:
            return
        if num not in freq:
            tile = tiles.get(num)
            h = None
            if tile is not None and tile.width * tile.height:
                h = np.bincount(np.asarray(tile.pixels, np.uint8).ravel(), minlength=256).astype(np.float64)
                h[n64_tiles.TRANSPARENT] = 0.0
                h = h / h.sum() if h.sum() else None
            freq[num] = h
        if freq[num] is not None:
            out[pal] = out.get(pal, 0.0) + freq[num]
    for c in cooked:
        for w in c.walls:
            add(w.picnum, w.pal)
            if w.nextsector >= 0 and w.cstat & (build_map.WALL_MASKED | build_map.WALL_ONE_WAY):
                add(w.overpicnum, w.pal)
        for s in c.sectors:
            add(s.floorpicnum, s.floorpal)
            add(s.ceilingpicnum, s.ceilingpal)
        for p in c.sprites:
            if not p.cstat & SPRITE_INVISIBLE:
                add(p.picnum, p.pal)
    return out


# ---------------------------------------------------------------- sound

def effects(files, bits, cache, workers):
    """({5: SNDN, 6: SFXB}, report) of {NAME: VOC bytes}; identical files are
    one sample."""
    voices, named = {}, {}
    for name, body in files.items():
        key = hashlib.sha256(body).hexdigest()
        if key not in voices:
            voices[key] = src_voc.parse(body, name)
        named[name] = (voices[key].pcm, voices[key].rate)
    parts, report = n64_snd.named(named, bits, cache, workers)
    rates = {}
    for v in voices.values():
        rates[v.rate] = rates.get(v.rate, 0) + 1
    report["files"] = len(files)
    report["distinct_files"] = len(voices)
    report["source_rates"] = {str(r): n for r, n in sorted(rates.items())}
    report["source_seconds"] = round(sum(len(v.pcm) / v.rate for v in voices.values()), 1)
    return parts, report


def music(tracks, bits, rate, cache, workers):
    with ThreadPoolExecutor(min(workers, len(tracks))) as pool:
        pcms = dict(zip(tracks, pool.map(lambda t: n64_music.track_pcm(tracks[t], rate), tracks)))
    parts, report, _ = n64_music.build(pcms, bits, rate, cache, workers, valid=tuple(sorted(tracks)))
    return parts, report


# ---------------------------------------------------------------- the cart

def map_name(file_name):
    return file_name[:-4].lower()


def check_pinned(data, cart):
    """ValueError unless the cart's pinned data files and, with them, the
    palette export are the expected bytes (the shareware cart)."""
    for name in CARTS[cart].pinned:
        shareware.check(name, (data.root / name).read_bytes())
    if CARTS[cart].pinned:
        export = data.derived / "palookup.bin"
        need(export.is_file(), f"{cart}: the palette swaps need the measured {export}")
        digest = hashlib.sha256(export.read_bytes()).hexdigest()
        need(digest == PALOOKUP_SHA256, f"{export}: sha256 {digest}, expected {PALOOKUP_SHA256}")


def cook(data, cart, cache, jobs=None, music_bits=n64_music.DEFAULT_BITS, music_rate=None, video_scale=1,
         names=None, snapshots=None, audio=True, lists=False, ui=False, half=True):
    """({section id: bytes}, report) of one cart (CARTS); names: only these
    maps (directory names); snapshots: {name: snapshot bytes}; lists: with
    every map's static lists; ui: with the UI section and its glyph tiles;
    half: with the half-resolution tile set (n64-tiles.md 6)."""
    jobs = jobs or os.cpu_count() or 4
    snapshots = snapshots or {}
    need(not (lists and snapshots), "--lists: the lists are of the cooked maps, not of --snapshot tables")
    check_pinned(data, cart)
    game = CARTS[cart].game
    colours = data.colours(game)
    looks = {pal: tilefmt.Lookup(colours.shade0(pal)) for pal in colours.lookups}
    report = {"cart": cart, "game": game, "edition": EDITIONS[cart], "maps": {}}
    tiles = empty_tiles(data.tileset(game).tiles)
    if ui:
        tiles.update(swui.glyph_tiles(tiles))
    lock = dict(data.lock(game))
    files = [n for n in data.map_names(game) if names is None or map_name(n) in names]
    need(names is None or {map_name(n) for n in files} == set(names), f"--maps: not maps of {game}",
         sorted(set(names or ()) - {map_name(n) for n in files}))
    usage = n64_map.Usage()
    cooked_maps, every_map = [], []      # every_map: all the game's maps' Cooked tables (lookup weights)
    for name in files:
        pm = data.map(game, name)
        snap = snapshots.get(map_name(name))
        m = map_view(pm, n64_map.snapshot_tables(snap, f"{name} snapshot") if snap else None)
        u = map_usage(m, tiles, lock)
        usage.merge(u)
        every_map.append(m.cooked)
        cooked_maps.append((map_name(name), m, u, pm, data.layers(game).file(name)))
    if names is not None:       # the whole tile set is stored: judge it under every map's palette swaps
        for name in data.map_names(game):
            if map_name(name) not in names:
                m = map_view(data.map(game, name))
                usage.merge(map_usage(m, tiles, lock))
                every_map.append(m.cooked)
    if ui:      # the screens' tiles under the pals the section draws them with
        for num, pals in swui.tile_pals().items():
            if num in tiles:
                usage.pals.setdefault(num, set()).update(pals)

    tile_cache = pathlib.Path(cache) / f"tiles-v{n64_tiles.TEXEL_VERSION}"
    store = n64_tiles.Store(looks, n64_tiles.ERROR_LIMIT, tile_cache, True)
    work, stars = tile_jobs(tiles, usage, colours)
    skies = large_skies(store, tiles, usage, work)
    work = [(num, pixels, pals, num in usage.repeat, True) if num in skies else (num, pixels, pals, surface, sprite)
            for num, pixels, pals, surface, sprite in work]
    seen, warm = set(), []
    for num, pixels, pals, surface, sprite in work:
        for version in ({not sprite, True} if surface and sprite else {not sprite}):
            key = n64_tiles.tile_key(np.asarray(pixels, np.uint8), pals, store.limit, 1 if version else 0)
            if key not in seen and not (tile_cache / key[:2] / key).is_file():
                seen.add(key)
                warm.append((pixels, pals, version))
    report["tiles_cooked_cold"] = len(warm)
    if warm:
        with multiprocessing.Pool(jobs, _warm_init, (colours, store.limit, tile_cache, True)) as pool:
            for _ in pool.imap_unordered(_warm, warm, chunksize=4):
                pass
    halve = None
    if half:
        todo = [(num, pixels, pals, version) for num, pixels, pals, surface, sprite in work
                if not half_kept(num, tiles, usage)
                for version in ({not sprite, True} if surface and sprite else {not sprite})]
        with multiprocessing.Pool(jobs, _warm_init, (colours, store.limit, tile_cache, True)) as pool:
            pictures = dict(pool.imap_unordered(_warm_half, todo, chunksize=4))
        halve = halves(store, tiles, usage, looks[0], pictures)

    sections, weights, report["tiles"] = tileset_sections(store, tiles, work, stars, skies, halve)
    report["tiles"]["large_skies"] = sorted(skies)
    report["tiles"]["large_skies_on_surfaces"] = sorted(skies & usage.repeat)
    models, tile_map, model_files = data.voxels(game)

    def model_pals(number):
        pals = {0}
        for tile in np.flatnonzero(tile_map == number):
            pals |= usage.pals.get(int(tile), set())
        return tuple(sorted(p for p in pals if p in looks))
    made = n64_models.section(models, tile_map, store, model_pals, pivot_rows=True, half=looks[0] if half else None)
    sections[n64_models.SECTION_ID], report["models"] = made[:2]
    if half:
        sections[n64_models.HALF_SECTION_ID] = made[2]
    report["models"].pop("detail", None)
    report["models"]["files"] = model_files
    texels = store.texels()
    for ident in (n64_pack.ID_TILEDIR, n64_pack.ID_TILEDIR_HALF):
        if ident in sections:
            sections[ident] = sections[ident][:12] + struct.pack(">I", len(texels)) + sections[ident][16:]
    sections[n64_pack.ID_TEXELS] = texels
    report["store"] = dict(store.stats, texel_bytes=len(texels))
    sections[n64_pack.ID_PALETTES] = n64_tiles.palettes(colours, weights, max(colours.lookups) + 1, bases=(0,),
                                                        pal_weights=lookup_weights(tiles, every_map))
    report["lookups"] = sorted(colours.lookups)
    used = {p for pals in usage.pals.values() for p in pals}
    report["map_pals_drawn_as_0"] = sorted(used - set(colours.lookups))
    tables = data.layers(game).file("TABLES.DAT")
    sections[n64_pack.ID_TABLES] = np.frombuffer(tables[:5376], "<i2").astype(">i2").tobytes()
    masks, stats = n64_masks.sections([tiles])
    sections.update(masks)
    report["masks"] = {**stats[0], "bits": stats["bits"]}

    rows = []
    for index, (name, m, u, pm, file) in enumerate(cooked_maps):
        ident = n64_pack.ID_MAP + 2 * index
        need(len(name) <= 12, "map directory name over 12 characters", name)
        c = m.cooked
        row = {"sectors": len(m.map.sectors), "walls": len(m.map.walls), "sprites": len(m.map.sprites),
               "visibility": m.header.visibility, "pskybits": c.pskybits, "horizon": c.horizon,
               "sky_markers": c.sky_markers, "irregular": len(pm.irregular), "breach": pm.breach,
               "wall_defects": pm.map.wall_defects(), "alignment48_cleared": c.slab_cleared,
               "groups": [{"slot": g.slot, "marker": g.marker, "base_slot": g.base_slot, "d": list(g.d),
                           "sectors": len(g.sectors), "first": g.sectors[0], "walls": g.walls, "sprites": g.sprites,
                           "start": g.start} for g in c.groups],
               "mirrors": [{"k": r.k, "wall": r.wall, "kind": r.kind, "camera": r.camera,
                            "link": list(r.link) if r.link else None} for r in c.mirrors],
               "snapshot": name in snapshots}
        sections[ident], sizes = n64_map.core(m, u, c.links, 0, SPRITE_POOL, horizon=c.horizon)
        sections[ident + 1] = records(file)
        row.update(core_bytes=sizes["core_bytes"], triangles=sizes["triangles"], polygons=sizes["polygons"],
                   links=sizes["links"], tiles=sizes["tiles"])
        rows.append((name, ident, 0))
        report["maps"][name] = row
    sections[n64_pack.ID_MAPS] = n64_pack.map_directory(rows)

    sections[ID_PALETTE] = n64_game.section(n64_game.PALETTE, {0: data.base_palette(game)})
    sections[ID_PLOCK] = n64_game.section(n64_game.PLOCK, {0: b"".join(struct.pack(">HH", t, r)
                                                                       for t, r in sorted(lock.items()))})
    sections[ID_EDITION] = n64_game.section(n64_game.EDITION, {0: struct.pack(">I", EDITIONS[cart])})
    report["plock"] = {"pairs": len(lock), "not_drawn": sum(1 for r in lock.values() if r not in tiles)}
    if lists:
        # The bake's pack: everything it draws, before the audio sections (the engine alone does not read
        # Shadow Warrior's effect table).
        base, _, _ = build(sections, cache)
        listed = [(i, name, m) for i, (name, m, _, _, _) in enumerate(cooked_maps)]
        made, report["lists"] = n64_lists.sections(base, listed, data.root, tempfile.mkdtemp(prefix="lists-work-"),
                                                   jobs, game)
        sections.update(made)
    if audio:
        workers = min(8, jobs)
        snd_cache = pathlib.Path(cache) / "snd-codec"
        taunts = data.taunts()
        voc = data.files(game, ".VOC")
        need(not set(taunts) & set(voc), "taunt names collide with VOC names")
        parts, report["effects"] = effects({**voc, **taunts}, 4, snd_cache, workers)
        report["effects"]["taunts"] = sorted(taunts)
        sections.update(parts)
        if CARTS[cart].music:
            parts, report["music"] = music(data.tracks(), music_bits,
                                           music_rate or n64_music.DEFAULT_RATES[music_bits], snd_cache, workers)
            sections.update(parts)
        else:
            # no CD music (the shareware): its MIDI songs (architecture D31)
            parts, report["midi"] = n64_midi.sections(data.files(game, ".MID"), cache=snd_cache)
            sections.update(parts)
        animations = data.animations(game, CARTS[cart].animations)
        decoded = [(label, src_anm.parse(body, label)) for label, body in animations]
        if ui:      # the logo screen (shadow/ui.py): the row after the game's animations
            decoded.append(("LOGO", swui.logo_animation(tiles, data.layers(game).file(swui.LOGO_PALETTE))))
        sections[ID_CUTS], report["cutscenes"] = n64_cuts.section(decoded, video_scale)
        report["cutscene_rows"] = [label for label, _ in animations]
        report["cutscenes_source_bytes"] = sum(len(b) for _, b in animations)
        report["cutscene_scale"] = video_scale
    if ui:
        # the logo's row: after the cart's animations (the shareware has 2)
        logo = len(CARTS[cart].animations) if audio else None
        sections[n64_ui.SECTION_ID], report["ui"] = swui.section(tiles, game, data, logo)
    return sections, report


KINDS = (("art: tile texels", ("TEXL",)), ("art: tile tables and palettes", ("TDIR", "TMET", "TPAL", "TABL")),
         ("art: opacity masks", ("MDIR", "MBIT")), ("art: voxel impostors", ("B64M",)),
         ("maps", ("map cores", "map records", "MAPS")), ("sounds", ("sound effects",)),
         ("music", ("music", "MIDI songs", "MIDI bank")),
         ("cutscenes", ("cutscenes",)), ("game resources", ("game resources",)), ("static lists", ("static lists",)))


def section_kind(ident):
    if ident == ID_CUTS:
        return "cutscenes"
    if ident in (ID_PALETTE, ID_PLOCK, ID_EDITION):
        return "game resources"
    return n64_pack.section_kind(ident)


def build(sections, lz_cache, kind=section_kind, compressed=()):
    """(pack, stored bytes on the cart per kind, file table bytes): the pack
    as n64_pack writes it (tools/restab). With a half-resolution set the full
    TDIR is stored as it is used: the 2D layer reads its entries by byte
    range (n64-tiles.md 6). kind: the report's kind of a section id;
    compressed: ids stored compressed beside n64_pack.compressible's."""
    restab = n64_pack._restab()
    raw = {n64_pack.ID_TILEDIR} if n64_pack.ID_TILEDIR_HALF in sections else set()
    table, pack = restab.build(sections.items(), {i for i in sections if (n64_pack.compressible(i) or i in compressed)
                                                  and i not in raw}, lz_cache)
    kinds = {}
    for ident, _, size, _, stored, _ in restab.parse(table)[1]:
        k = kinds.setdefault(kind(ident), {"sections": 0, "raw": 0, "cart": 0})
        k["sections"] += 1
        k["raw"] += size
        k["cart"] += (stored + 15) & ~15
    return pack, kinds, (len(table) + 15) & ~15


def budget(kinds, table):
    rows = [("resident image, code units (the pack's ROM offset)", RESIDENT), ("file table", table)]
    for label, names in KINDS:
        rows.append((label, sum(kinds.get(n, {}).get("cart", 0) for n in names)))
    total = sum(b for _, b in rows)
    return rows, total


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--cart", choices=sorted(CARTS), required=True)
    ap.add_argument("--data", type=pathlib.Path, help="the cart's data directory (default: per cart)")
    ap.add_argument("--derived", type=pathlib.Path, default=DERIVED, help="the oracle's palette export")
    ap.add_argument("--maps", help="comma-separated map directory names (default: every map of the cart)")
    ap.add_argument("--snapshot", action="append", default=[], metavar="NAME=SNAP")
    ap.add_argument("--no-audio", dest="audio", action="store_false")
    ap.add_argument("--lists", action="store_true", help="add every map's static lists (rule S)")
    ap.add_argument("--ui", action="store_true", help="add the front end's UI section and its glyph tiles")
    ap.add_argument("--no-half", dest="half", action="store_false",
                    help="leave out the half-resolution tile set (n64-tiles.md 6)")
    ap.add_argument("-o", "--output", type=pathlib.Path)
    ap.add_argument("--cache", type=pathlib.Path, default=CONTENT / "shadow",
                    help="tile, codec and LZ caches (default $B64_WORK/content/shadow)")
    ap.add_argument("--report", type=pathlib.Path)
    ap.add_argument("--jobs", type=int)
    ap.add_argument("--music-bits", type=int, choices=(4, 3), default=n64_music.DEFAULT_BITS)
    ap.add_argument("--music-rate", type=int)
    ap.add_argument("--video-scale", type=int, choices=(1, 2), default=1)
    ns = ap.parse_args(argv)
    names = [n for n in ns.maps.split(",") if n] if ns.maps else None
    snapshots = {}
    for item in ns.snapshot:
        name, _, path = item.partition("=")
        if not path or (names is not None and name not in names):
            ap.error(f"--snapshot {item}: expected NAME=PATH for a map of the pack")
        snapshots[name] = pathlib.Path(path).read_bytes()
    if ns.lists and snapshots:
        ap.error("--lists: the lists are of the cooked maps, not of --snapshot tables")
    sections, report = cook(Data(ns.data or CARTS[ns.cart].data, ns.derived), ns.cart, ns.cache, ns.jobs,
                            ns.music_bits, ns.music_rate, ns.video_scale, names, snapshots, ns.audio, ns.lists, ns.ui,
                            ns.half)
    pack, kinds, table = build(sections, ns.cache)
    rows, total = budget(kinds, table)
    report.update(kinds=kinds, pack_bytes=len(pack), budget=[[label, b] for label, b in rows], total=total,
                  cart_bytes=CART_BYTES, free=CART_BYTES - total)
    for label, b in rows:
        print(f"{label:52s} {b:12,d}  {b / 2 ** 20:6.2f} MiB")
    print(f"{'total':52s} {total:12,d}  {total / 2 ** 20:6.2f} MiB of 64 ({(CART_BYTES - total) / 2 ** 20:+.2f} free)")
    for name, row in report["maps"].items():
        if row["wall_defects"]:
            print(f"map {name}: cooked as stored with {row['wall_defects']}")
    if ns.output:
        ns.output.parent.mkdir(parents=True, exist_ok=True)
        ns.output.write_bytes(pack)
        print(f"pack {ns.output}: {len(pack):,d} bytes at ROM offset {RESIDENT}, sha256 {hashlib.sha256(pack).hexdigest()}")
    if ns.report:
        ns.report.parent.mkdir(parents=True, exist_ok=True)
        ns.report.write_text(json.dumps(report, indent=1, default=str) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
