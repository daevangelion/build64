# SPDX-License-Identifier: MIT
"""Shadow Warrior cart set, one game a cart (architecture D28): cook every
section a cart needs with the cook's native writers and measure the cart
against 64 MiB.

    python3 -m tools.cook.shadow.cart --cart sw|td|wt [--data DIR]
        [--cache DIR] [--report JSON] [--jobs N]
        [--music-bits 4|3] [--music-rate HZ] [--video-scale 1|2]

    sw  Shadow Warrior: SW.GRP's tiles, 28 maps, effects and cutscenes
    td  Twin Dragon: SW.GRP with dragon/ over it: SW's tiles with Twin
        Dragon's own, 28 maps (its 16 and the 12 SW maps they do not
        replace), SW's effects and cutscenes with its own
        (same-named files replaced)
    wt  Wanton Destruction: WT.GRP's tiles, 32 maps, effects and cutscenes

Every cart holds the game's whole tile set (one tile set, identical tiles
sharing texels), every distinct effect and cutscene file once, and the 13
CD tracks.

Sections, with n64_pack's ids and formats: TPAL 1, TABL 2, TEXL 3, MAPS 4,
SNDN/SFXB 5/6 (the name-keyed sample directory, n64-snd.md 3.1; the effect
table itself is the game's, sw-data.md 5), MUSD/MUSB 7/8, TDIR/TMET 16/17,
MDIR 20 and MBIT 21, B64M 24 (voxel impostors of SWVOXFIL.TXT), cutscenes
39 (n64_cuts, proposed),
map cores 256+2m. Sections read whole behind a loading screen are measured
compressed (n64_pack.compressible). Not cooked: the static lists (estimated
from Blood's measured bytes per wall, n64-pack.md 7: the rule that picks a
map's static sectors is the game's), map game records and game resources
(the game's own).

Map cores (docs/specs/sw-data.md 1): one sky tile at offset 0, parallax type
1; visibility is sector 0's `extra` when that is not -1, else 512 (the game
sets that `extra` to 0 at map start; the cook leaves the tables as stored).
Maps whose walls break build_map's rules are cooked as they are (sw-data.md
4) and listed in the report ("wall_defects"). Tiles are judged under the
palette swaps of the oracle's export when it exists (source.py), else under
lookup 0 (a `pal` without a table, 12, draws as `pal` 0: sw-data.md 2);
shade level l shows row min(l, 31)."""
import argparse
import hashlib
import json
import multiprocessing
import os
import pathlib
import struct
import sys
import types
from concurrent.futures import ThreadPoolExecutor

import numpy as np

from .. import (CONTENT, n64_cuts, n64_map, n64_masks, n64_models, n64_music, n64_pack, n64_snd, n64_tiles,
                src_anm, src_voc, tilefmt)
from ..strict import need
from .source import DATA, Data

CARTS = ("sw", "td", "wt")       # a cart is one game of source.GAMES
ID_CUTS = 39
CART_BYTES = n64_pack.CART_BYTES
RESIDENT = n64_pack.ROM_PACK_OFFSET          # resident image, code units: the pack starts at 2 MiB
# Blood's measured static lists (n64-pack.md 7: 12,054,768 bytes for the 68-map campaign) over that
# campaign's 180,142 walls (22,275 sectors), counted from the Blood data with blood_map.read.
LISTS_BLOOD = (12_054_768, 180_142, 22_275)
DEFAULT_VISIBILITY = 512


def map_view(pm):
    """A plain map in the shape n64_map.core and Usage read, with the sky and
    visibility the game gives it (sw-data.md 1)."""
    h = pm.header
    extra = pm.map.sectors[0].extra if pm.map.sectors else -1
    head = types.SimpleNamespace(visibility=DEFAULT_VISIBILITY if extra == -1 else extra, parallaxtype=1,
                                 pskybits=0, posx=h.posx, posy=h.posy, posz=h.posz, ang=h.ang,
                                 cursectnum=h.cursectnum)
    return types.SimpleNamespace(map=pm.map, header=head, sky=[0], label=pm.label)


# ---------------------------------------------------------------- tiles

_WORKER = None


def _warm_init(colours, limit, cache, intensity):
    global _WORKER
    looks = {pal: tilefmt.Lookup(colours.shade0(pal)) for pal in colours.lookups}
    _WORKER = n64_tiles.Store(looks, limit, cache, intensity)


def _warm(job):
    pixels, pals, surface = job
    _WORKER.probe(pixels, pals, surface)


def tile_jobs(tiles, usage, colours):
    """[(num, pixels, pals, surface version, sprite version)] of a whole tile set."""
    stars = {num for num in usage.sky - usage.repeat
             if num in tiles and n64_tiles.star_field(tiles[num].pixels, colours.base)}
    surfaces = (usage.repeat | usage.sky) - stars
    out = []
    for num in sorted(tiles):
        pals = sorted(p for p in usage.pals.get(num, {0}) if p in colours.lookups) or [0]
        surface = num in surfaces
        out.append((num, tiles[num].pixels, pals, surface, not surface or num in usage.sprites))
    return out, stars


def tileset_sections(store, tiles, jobs, stars):
    """TDIR (store size patched later) and TMET of the cart's tile set, the
    source index weights, and its report."""
    entries, seconds, formats = {}, {}, {}
    weights = np.zeros(256)
    for num, pixels, pals, surface, sprite in jobs:
        item = store.add(pixels, pals, surface=not sprite)
        second = store.add(pixels, pals, True) if surface and sprite and item is not None else None
        weights += np.bincount(np.asarray(pixels, np.uint8).ravel(), minlength=256)
        entries[num] = n64_tiles.EMPTY if item is None else item
        formats[num] = "empty" if item is None else n64_tiles.FMT_NAMES[item[1].fmt]
        if second is not None:
            seconds[num] = second

    def point_of(item):
        return item not in (None, n64_tiles.EMPTY) and bool(item[1].flags & n64_tiles.FLAG_POINT)
    point = set(stars)
    for num in entries:
        frames = n64_map.animation_frames(tiles, num)
        if any(point_of(entries.get(f)) or point_of(seconds.get(f)) for f in frames):
            point.update(f for f in frames if f in entries)
    count = max(tiles) + 1
    report = {"tile_numbers": count, "stored": len(entries), "second_versions": len(seconds),
              **{f.lower(): sum(1 for v in formats.values() if v == f) for f in ("CI4", "CI8", "I4", "IA4")},
              "empty": sum(1 for v in formats.values() if v == "empty")}
    return {n64_pack.ID_TILEDIR: n64_tiles.directory(count, entries, 0, seconds, point),
            n64_pack.ID_TILEMETA: n64_tiles.metadata(count, tiles)}, weights, report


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

def cook(data, game, cache, jobs=None, music_bits=n64_music.DEFAULT_BITS, music_rate=None, video_scale=1):
    """({section id: bytes}, report) of one game's cart."""
    jobs = jobs or os.cpu_count() or 4
    colours = data.colours(game)
    looks = {pal: tilefmt.Lookup(colours.shade0(pal)) for pal in colours.lookups}
    report = {"cart": game, "maps": {}}
    tiles = data.tileset(game).tiles
    usage = n64_map.Usage()
    maps = []
    for name in data.map_names(game):
        pm = data.map(game, name)
        m = map_view(pm)
        u = n64_map.Usage().scan(m, tiles)
        usage.merge(u)
        maps.append((name[:-4].lower(), m, u, pm))

    tile_cache = pathlib.Path(cache) / f"tiles-v{n64_tiles.TEXEL_VERSION}"
    store = n64_tiles.Store(looks, n64_tiles.ERROR_LIMIT, tile_cache, True)
    work, stars = tile_jobs(tiles, usage, colours)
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

    sections, weights, report["tiles"] = tileset_sections(store, tiles, work, stars)
    models, tile_map = data.voxels(game)
    sections[n64_models.SECTION_ID], report["models"] = n64_models.section(models, tile_map, store)
    report["models"].pop("detail", None)
    texels = store.texels()
    ident = n64_pack.ID_TILEDIR
    sections[ident] = sections[ident][:12] + struct.pack(">I", len(texels)) + sections[ident][16:]
    sections[n64_pack.ID_TEXELS] = texels
    report["store"] = dict(store.stats, texel_bytes=len(texels))
    sections[n64_pack.ID_PALETTES] = n64_tiles.palettes(colours, weights, max(colours.lookups) + 1, bases=(0,))
    report["lookups"] = sorted(colours.lookups)
    used = {p for pals in usage.pals.values() for p in pals}
    report["map_pals_drawn_as_0"] = sorted(used - set(colours.lookups))
    tables = data.layers(game).file("TABLES.DAT")
    sections[n64_pack.ID_TABLES] = np.frombuffer(tables[:5376], "<i2").astype(">i2").tobytes()
    masks, stats = n64_masks.sections([tiles])
    sections.update(masks)
    report["masks"] = {**stats[0], "bits": stats["bits"]}

    rows, walls, sectors = [], 0, 0
    for index, (name, m, u, pm) in enumerate(maps):
        ident = n64_pack.ID_MAP + 2 * index
        need(len(name) <= 12, "map directory name over 12 characters", name)
        row = {"sectors": len(m.map.sectors), "walls": len(m.map.walls), "sprites": len(m.map.sprites),
               "visibility": m.header.visibility, "irregular": len(pm.irregular), "breach": pm.breach,
               "wall_defects": m.map.wall_defects()}
        sections[ident], sizes = n64_map.core(m, u, (), 0)
        row.update(core_bytes=sizes["core_bytes"], triangles=sizes["triangles"], polygons=sizes["polygons"])
        rows.append((name, ident, 0))
        walls += len(m.map.walls)
        sectors += len(m.map.sectors)
        report["maps"][name] = row
    sections[n64_pack.ID_MAPS] = n64_pack.map_directory(rows)

    workers = min(8, jobs)
    snd_cache = pathlib.Path(cache) / "snd-codec"
    parts, report["effects"] = effects(data.files(game, ".VOC"), 4, snd_cache, workers)
    sections.update(parts)
    parts, report["music"] = music(data.tracks(), music_bits, music_rate or n64_music.DEFAULT_RATES[music_bits],
                                   snd_cache, workers)
    sections.update(parts)
    distinct = {}
    for label, body in sorted(data.files(game, ".ANM").items()):
        distinct.setdefault(hashlib.sha256(body).hexdigest(), (label, body))
    decoded = [(label, src_anm.parse(body, label)) for label, body in sorted(distinct.values())]
    sections[ID_CUTS], report["cutscenes"] = n64_cuts.section(decoded, video_scale)
    report["cutscenes_source_bytes"] = sum(len(b) for _, b in distinct.values())
    report["cutscene_scale"] = video_scale
    report["lists_estimate"] = {"walls": walls, "sectors": sectors,
                                "bytes": round(walls * LISTS_BLOOD[0] / LISTS_BLOOD[1]),
                                "bytes_by_sectors": round(sectors * LISTS_BLOOD[0] / LISTS_BLOOD[2]),
                                "basis": "Blood campaign lists per wall (n64-pack.md 7)"}
    return sections, report


KINDS = (("art: tile texels", ("TEXL",)), ("art: tile tables and palettes", ("TDIR", "TMET", "TPAL", "TABL")),
         ("art: opacity masks", ("MDIR", "MBIT")), ("art: voxel impostors", ("B64M",)),
         ("maps", ("map cores", "MAPS")), ("sounds", ("sound effects",)), ("music", ("music",)),
         ("cutscenes", ("cutscenes",)))


def measure(sections, lz_cache):
    """Stored bytes per section as n64_pack would store them, the pack size,
    and per kind of n64_pack.section_kind."""
    restab = n64_pack._restab()
    kinds, total = {}, 0
    for ident, data in sorted(sections.items()):
        stored = restab.compressed(data, lz_cache)[0] if n64_pack.compressible(ident) else data
        kind = "cutscenes" if ident == ID_CUTS else n64_pack.section_kind(ident)
        k = kinds.setdefault(kind, {"sections": 0, "raw": 0, "cart": 0})
        k["sections"] += 1
        k["raw"] += len(data)
        k["cart"] += (len(stored) + 15) & ~15
        total += (len(stored) + 15) & ~15
    table = (restab.HEADER + restab.ENTRY * len(sections) + 15) & ~15
    return kinds, table + total, table


def budget(kinds, table, lists):
    rows = [("resident image, code units (the pack's ROM offset)", RESIDENT), ("file table", table)]
    for label, names in KINDS:
        rows.append((label, sum(kinds.get(n, {}).get("cart", 0) for n in names)))
    rows.append(("static lists [EST]", lists))
    total = sum(b for _, b in rows)
    return rows, total


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--cart", choices=sorted(CARTS), required=True)
    ap.add_argument("--data", type=pathlib.Path, default=DATA)
    ap.add_argument("--cache", type=pathlib.Path, default=CONTENT / "shadow",
                    help="tile, codec and LZ caches (default $B64_WORK/content/shadow)")
    ap.add_argument("--report", type=pathlib.Path)
    ap.add_argument("--jobs", type=int)
    ap.add_argument("--music-bits", type=int, choices=(4, 3), default=n64_music.DEFAULT_BITS)
    ap.add_argument("--music-rate", type=int)
    ap.add_argument("--video-scale", type=int, choices=(1, 2), default=1)
    ns = ap.parse_args(argv)
    sections, report = cook(Data(ns.data), ns.cart, ns.cache, ns.jobs, ns.music_bits, ns.music_rate, ns.video_scale)
    kinds, pack, table = measure(sections, ns.cache)
    rows, total = budget(kinds, table, report["lists_estimate"]["bytes"])
    report.update(kinds=kinds, pack_bytes=pack, budget=[[label, b] for label, b in rows], total=total,
                  cart_bytes=CART_BYTES, free=CART_BYTES - total)
    for label, b in rows:
        print(f"{label:52s} {b:12,d}  {b / 2 ** 20:6.2f} MiB")
    print(f"{'total':52s} {total:12,d}  {total / 2 ** 20:6.2f} MiB of 64 ({(CART_BYTES - total) / 2 ** 20:+.2f} free)")
    for name, row in report["maps"].items():
        if row["wall_defects"]:
            print(f"map {name}: cooked as stored with {row['wall_defects']}")
    if ns.report:
        ns.report.parent.mkdir(parents=True, exist_ok=True)
        ns.report.write_text(json.dumps(report, indent=1, default=str) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
