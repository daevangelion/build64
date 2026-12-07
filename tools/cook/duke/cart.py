# SPDX-License-Identifier: MIT
"""The Duke Nukem 3D cart (architecture D30; docs/specs/duke-cook.md): cook
every section the cart needs with the cook's native writers, measure the
cart against 64 MiB, and write the pack.

    python3 -m tools.cook.duke.cart [--data DIR] [--con-dir DIR]
        [--maps NAME,...] [--no-audio] [--lists] [--ui] [-o PACK] [--cache DIR]
        [--report JSON] [--jobs N] [--video-scale 1|2]

--data     the data directory (default $B64_WORK/data/duke): Atomic or
           1.3d shareware DUKE3D.GRP, checked by SHA-256
--con-dir  the game side's compiled CON scripts (make duke-con OUT=DIR):
           con.bin, stored unchanged as B64G type CON id 0 (section 43),
           con-names.txt, the VOC, MID and MAP file names its tables
           name, and con-sounds.txt, its sound table (the UI section's
           sound pitches and priorities). Without it the cart has no
           section 43, the UI sounds are provisional and the VOCs stored
           are every VOC but the 6 duke-data.md 6.2 lists as named by no
           line
--maps     only these maps (e1l1, ...); the tile set stays whole
--no-audio leave out effects, songs and cutscenes (picture packs)
--complete refuse the pack unless it is the shipping cart: the CON image,
           the songs and bank, the UI section and every map's lists
--lists    add each map's static lists section (n64-pack.md 7): rule D
           (docs/specs/duke-static.md, duke/static.py) picks the sectors,
           the engine's host build with no game linked bakes them from the
           cooked maps (n64_lists, BAKE_SW=duke)
--ui       add the front end's UI section 38 (n64-ui.md version 2,
           docs/specs/duke-ui.md 5, duke/ui.py) and its cook-built tiles
           5,125-5,421 (fonts, title still, cursor, figure) to the tile set

Sections (n64_pack ids): TPAL 1 (26 `pal` tables built from LOOKUP.DAT,
three base palette variants), TABL 2, TEXL 3, TDIR/TMET 16/17 of tile set 0
(tiles 0..5,124: 560 and the run-time tiles 5,120-5,124 empty; no
half-resolution set, Main 2026-12-06), MDIR 20, MBIT 21, MAPS 4, map cores
256+2m (version 5: the horizon scale; sky offsets, start sector and mirror
links of duke/maps.py) and their records 257+2m (B64X with no records),
with --lists the static lists 0x4000+m, with --ui the UI section 38,
SNDN/SFXB 5/6 (name-keyed samples, n64-snd.md 3.1: the VOCs the scripts
name; no taunts on the carts, Main 2026-12-06), the 42 MIDI songs and
their instrument bank (n64_midi: sections 26 and 27, D31), cutscenes 39
(B64V, the 11 ANM files in duke-cook.md 7's row order, each the R - 1
frames the game shows, version 2: each row's frame period in 1/120 s;
duke-audio.md 7.2, N9), game resources
40 PALETTE (the six base palettes, 768 bytes of
6-bit RGB each) and 43 CON. No voxel models (no B64M), no CD music (no
MUSD/MUSB). Shareware has six maps, seven songs, no ANMs and EDITION 42
(value 1); Atomic omits EDITION. Sections read whole behind a loading screen are
stored compressed (n64_pack.compressible, and 43).

Every tile is judged under the `pal` values the maps give it (lookups
0..25; a `pal` without a table draws as 0), the player tiles 1400..1519
also under the player colours 9..16 (duke-cook.md 3). Irregular walls are
cooked as stored and listed in the report per map."""
import argparse
import hashlib
import json
import multiprocessing
import os
import pathlib
import struct
import sys
import tempfile
import types

import numpy as np

from .. import (CONTENT, build_map, n64_cuts, n64_game, n64_lists, n64_map, n64_masks, n64_midi, n64_pack, n64_tiles,
                n64_ui, tilefmt)
from ..shadow import cart as swcart
from ..strict import need
from . import maps as dmaps
from . import ui as dui
from .source import (CON_FILES, DATA, EMPTY_TILES, RUN_TIME_TILES, SHAREWARE_UNNAMED_VOCS, UNNAMED_VOCS,
                     VIEW_PALETTES, Data, map_order, period)

CART_BYTES = n64_pack.CART_BYTES
RESIDENT = n64_pack.ROM_PACK_OFFSET          # resident image, code units: the pack starts at 2 MiB
DEFAULT_VISIBILITY = 512                     # DEFAULTVISIBILITY of USER.CON (duke-data.md 3)
# The sprite pool P of every map core (duke-sim.md 5.2: P = 4,096, Main 2026-12-06, revised).
SPRITE_POOL = 4096
ID_CUTS = swcart.ID_CUTS
ID_PALETTE = swcart.ID_PALETTE
ID_EDITION = n64_game.ID_BASE + n64_game.EDITION
SHAREWARE_EDITION = 1
ID_CON = n64_game.ID_BASE + n64_game.CON     # 43
CON_MAGIC, CON_VERSION = b"DCON", 2     # the version the game reads (GameDuke, 2026-12-06: the trimmed image)
CON_HEADER = struct.Struct(">4sI32s32s32sI")   # magic, version, SHA-256 of GAME.CON, DEFS.CON, USER.CON, bytes
CON_IMAGE, CON_NAMES, CON_SOUNDS = "con.bin", "con-names.txt", "con-sounds.txt"
SOUND_NUMBERS = 450              # the sound table's numbers (duke-audio.md 2.1)
EMPTY_VOCS = ("SNAKRM.VOC",)     # one sound block stating 0 bits per sample and no samples (duke-data.md 6.1)
MUSIC_IDS = (n64_midi.ID_MIDD, n64_midi.ID_MIDB)    # songs and instrument bank (duke-cook.md 8: 26, 27)
PLAYER_TILES = range(1400, 1520)  # APLAYERTOP 1400 .. 1519 (duke-cook.md 3)
PLAYER_PALS = range(9, 17)        # the player colours the game gives at map start


def map_name(file_name):
    return file_name[:-4].lower()


def map_view(pm):
    """The cooked map (duke/maps.py) in the shape n64_map.core and Usage read."""
    c = dmaps.cook(pm)
    x, y, z, ang, sect = c.start
    head = types.SimpleNamespace(visibility=DEFAULT_VISIBILITY, parallaxtype=0, pskybits=dmaps.PSKYBITS, posx=x,
                                 posy=y, posz=z, ang=ang, cursectnum=sect)
    return types.SimpleNamespace(map=build_map.BuildMap(c.sectors, c.walls, c.sprites, pm.label), header=head,
                                 sky=list(c.sky), label=pm.label, cooked=c)


def map_usage(m, tiles):
    """The map's Usage, with the five run-time tiles (duke-sim.md 3.3)."""
    u = n64_map.Usage().scan(m, tiles)
    for num in RUN_TIME_TILES:
        u.pals.setdefault(num, set()).add(0)
    return u


# ---------------------------------------------------------------- CON

def con_sounds(text, names):
    """{number: (file, pitch start, pitch end, priority, flags)} of the
    scripts' sound table (make duke-con's con-sounds.txt: one line per
    defined sound, ascending, `number FILE pitchstart pitchend priority
    flags` in decimal); every file must be one con-names.txt lists."""
    out = {}
    for line in text.splitlines():
        f = line.split()
        need(len(f) == 6 and f[1] == f[1].upper(), f"{CON_SOUNDS}: bad line", line)
        number, low, high, priority, flags = int(f[0]), int(f[2]), int(f[3]), int(f[4]), int(f[5])
        need(0 <= number < SOUND_NUMBERS and number > max(out, default=-1), f"{CON_SOUNDS}: number {number}")
        need(0 <= priority <= 255 and 0 <= flags <= 255 and f[1] in names, f"{CON_SOUNDS}: line", line)
        out[number] = (f[1], low, high, priority, flags)
    return out


def con_input(con_dir, data):
    """(image bytes, names set, sound table, report) of the game side's
    tool output (duke-cook.md 4): its header's CON hashes must be the GRP's."""
    con_dir = pathlib.Path(con_dir)
    image = (con_dir / CON_IMAGE).read_bytes()
    need(len(image) >= CON_HEADER.size, f"{con_dir / CON_IMAGE}: {len(image)} bytes, short of its header")
    magic, version, *digests, size = CON_HEADER.unpack_from(image)
    need(magic == CON_MAGIC and version == CON_VERSION, f"{CON_IMAGE}: {magic!r} version {version}, "
         f"expected {CON_MAGIC!r} version {CON_VERSION}")
    need(size == len(image), f"{CON_IMAGE}: header says {size} bytes, file has {len(image)}")
    for name, digest in zip(CON_FILES, digests):
        want = hashlib.sha256(data.file(name)).digest()
        need(digest == want, f"{CON_IMAGE}: made from another {name} ({digest.hex()}, the GRP's {want.hex()})")
    lines = (con_dir / CON_NAMES).read_text().split()
    names = set(lines)
    need(len(names) == len(lines) and all(n == n.upper() and len(n) <= 12 and "." in n for n in names),
         f"{CON_NAMES}: upper-case 8.3 names, each once")
    sounds = con_sounds((con_dir / CON_SOUNDS).read_text(), names)
    report = {"bytes": len(image), "sha256": hashlib.sha256(image).hexdigest(), "names": len(names),
              "sounds": len(sounds)}
    return image, names, sounds, report


def voc_files(data, names):
    """({NAME: VOC bytes} to cook, report): the VOCs the scripts name (the
    tool's list, else every VOC but UNNAMED_VOCS), less the empty ones."""
    present = set(data.names(".VOC"))
    unnamed = set(SHAREWARE_UNNAMED_VOCS if data.shareware else UNNAMED_VOCS)
    if names is None:
        chosen = present - unnamed
        report = {"named_by": "edition's pinned VOC inventory (no CON image)", "absent": None}
    else:
        named = {n for n in names if n.endswith(".VOC")}
        chosen = named & present
        report = {"named_by": CON_NAMES, "absent": sorted(named - present)}
        need(present - named == unnamed, f"VOCs no script names: expected {len(unnamed)}",
             sorted(present - named))
    report["dropped"] = sorted(present - chosen)
    empty = []
    for name in EMPTY_VOCS:
        if name in chosen:
            body = data.file(name)
            # header 26 bytes, then one type 9 block: u24 size, u32 rate, u8 bits per sample
            need(len(body) > 34 and body[26] == 9 and body[34] == 0, f"{name}: expected a block of 0 bits")
            chosen.discard(name)
            empty.append(name)
    report["empty"] = empty
    return {n: data.file(n) for n in sorted(chosen)}, report


# ---------------------------------------------------------------- music (D31)

def songs(data, cache):
    """({26: songs, 27: bank}, report) of the GRP's songs by the MIDI cook
    (duke-cook.md 8; the soundfont of tools/cook/soundfont.py), the songs'
    extended controllers resolved in the stripped SMF (duke-data.md 9.3:
    110/111 track selection, 112/113 program and volume)."""
    files = data.files(".MID")
    parts, report = n64_midi.sections(files, cache=cache, extended=True)
    need(set(parts) == set(MUSIC_IDS), "n64_midi: not sections 26 and 27", sorted(parts))
    return parts, report


# ---------------------------------------------------------------- cutscenes

def cutscenes(data, scale):
    """(B64V section, report) with each row's frame period (duke-cook.md 7)."""
    decoded = data.animations()
    section, report = n64_cuts.section(decoded, scale, periods=[period(n) for n, _ in decoded])
    for name, _ in decoded:
        report[name]["period"] = period(name)
    return section, {"rows": [n for n, _ in decoded], "scale": scale,
                     "source_bytes": sum(len(data.file(n)) for n in data.animation_names), "animations": report}


# ---------------------------------------------------------------- the cart

def cook(data, cache, jobs=None, con_dir=None, names=None, audio=True, video_scale=1, lists=False, ui=False):
    """({section id: bytes}, report) of the cart; names: only these maps;
    lists: with every map's static lists; ui: with the UI section and its
    tiles."""
    jobs = jobs or os.cpu_count() or 4
    report = {"inputs": data.check(), "edition": "shareware-1.3d" if data.shareware else "atomic", "maps": {}}
    colours = data.colours()
    looks = {pal: tilefmt.Lookup(colours.shade0(pal)) for pal in colours.lookups}
    tiles = data.tiles()
    if ui:
        tiles.update(dui.glyph_tiles(tiles, colours, shareware=data.shareware))
    con = None
    if con_dir is not None:
        con = con_input(con_dir, data)
        report["con"] = con[3]
    else:
        report["con"] = {"cooked": False, "note": "no --con-dir: section 43 left out (game/duke's tool)"}
    files = data.map_names()
    if con is not None:
        named = {n for n in con[1] if n.endswith(".MAP")}
        report["level_maps_absent"] = sorted(named - set(files))
        need(set(files) <= named, "maps no level slot names", sorted(set(files) - named))
    chosen = [n for n in files if names is None or map_name(n) in names]
    need(names is None or {map_name(n) for n in chosen} == set(names), "--maps: not Duke maps",
         sorted(set(names or ()) - {map_name(n) for n in chosen}))

    usage, cooked_maps, every_map = n64_map.Usage(), [], []
    for name in files:
        pm = data.map(name)
        need(pm.breach is None, f"{name}: {pm.breach}")
        m = map_view(pm)
        u = map_usage(m, tiles)
        usage.merge(u)
        every_map.append(m.cooked)
        if name in chosen:
            cooked_maps.append((map_name(name), m, u, data.file(name)))
    for num in PLAYER_TILES:
        if num in tiles and tiles[num].width:
            usage.pals.setdefault(num, {0}).update(PLAYER_PALS)
    if ui:      # the section's tiles under the pals it draws them with
        for num, pals in dui.tile_pals().items():
            usage.pals.setdefault(num, set()).update(pals)

    # The generic tile key includes pal numbers, not the source palette bytes.
    tile_kind = "shareware-tiles" if data.shareware else "tiles"
    tile_cache = pathlib.Path(cache) / f"{tile_kind}-v{n64_tiles.TEXEL_VERSION}"
    store = n64_tiles.Store(looks, n64_tiles.ERROR_LIMIT, tile_cache, True)
    work, stars = swcart.tile_jobs(tiles, usage, colours)
    skies = swcart.large_skies(store, tiles, usage, work)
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
        with multiprocessing.Pool(jobs, swcart._warm_init, (colours, store.limit, tile_cache, True)) as pool:
            for _ in pool.imap_unordered(swcart._warm, warm, chunksize=4):
                pass
    sections, weights, report["tiles"] = swcart.tileset_sections(store, tiles, work, stars, skies)
    report["tiles"]["large_skies"] = sorted(skies)
    need(all(not tiles[num].width for num in EMPTY_TILES) and
         max(tiles) == (dui.LAST_TILE if ui else RUN_TIME_TILES[-1]),
         "tiles 560 and 5,120-5,124 empty, then the UI's tiles (duke-cook.md 3, duke-ui.md 5)")
    texels = store.texels()
    ident = n64_pack.ID_TILEDIR
    sections[ident] = sections[ident][:12] + struct.pack(">I", len(texels)) + sections[ident][16:]
    sections[n64_pack.ID_TEXELS] = texels
    report["store"] = dict(store.stats, texel_bytes=len(texels))
    sections[n64_pack.ID_PALETTES] = n64_tiles.palettes(colours, weights, max(colours.lookups) + 1,
                                                        bases=tuple(VIEW_PALETTES),
                                                        pal_weights=swcart.lookup_weights(tiles, every_map))
    report["lookups"] = sorted(colours.lookups)
    used = {p for pals in usage.pals.values() for p in pals}
    report["map_pals"] = sorted(used)
    report["map_pals_drawn_as_0"] = sorted(used - set(colours.lookups))
    sections[n64_pack.ID_TABLES] = np.frombuffer(data.tables(), "<i2").astype(">i2").tobytes()
    masks, stats = n64_masks.sections([tiles])
    sections.update(masks)
    report["masks"] = {**stats[0], "bits": stats["bits"]}

    rows = []
    for index, (name, m, u, file) in enumerate(cooked_maps):
        ident = n64_pack.ID_MAP + 2 * index
        c = m.cooked
        sections[ident], sizes = n64_map.core(m, u, c.links, 0, SPRITE_POOL, horizon=c.horizon)
        sections[ident + 1] = swcart.records(file)
        rows.append((name, ident, 0))
        report["maps"][name] = {
            "sectors": len(c.sectors), "walls": len(c.walls), "sprites": len(c.sprites),
            "start_sector": c.start[4], "file_start_sector": c.file_sector, "sky_tiles": c.sky_tiles,
            "sky_offsets": c.sky, "horizon": c.horizon, "mirrors": c.mirrors,
            "irregular": [[kind, w] for kind, w in c.irregular],
            "core_bytes": sizes["core_bytes"], "triangles": sizes["triangles"], "polygons": sizes["polygons"],
            "links": sizes["links"], "tiles": sizes["tiles"]}
    sections[n64_pack.ID_MAPS] = n64_pack.map_directory(rows)
    report["sprite_pool"] = SPRITE_POOL
    report["irregular_walls"] = {n: r["irregular"] for n, r in report["maps"].items() if r["irregular"]}

    sections[ID_PALETTE] = n64_game.section(n64_game.PALETTE, dict(enumerate(colours.stored)))
    if data.shareware:
        sections[ID_EDITION] = n64_game.section(n64_game.EDITION, {0: struct.pack(">I", SHAREWARE_EDITION)})
    if con is not None:
        sections[ID_CON] = n64_game.section(n64_game.CON, {0: con[0]})
    vocs, report["voc_choice"] = voc_files(data, con[1] if con else None)
    if ui:
        sections[n64_ui.SECTION_ID], report["ui"] = dui.section(
            tiles, vocs, con[2] if con else None, has_logo=audio and bool(data.animation_names))
    if lists:
        # the bake's pack: everything it draws, before the audio sections
        base, _, _ = build(sections, cache)
        listed = [(i, name, m) for i, (name, m, _, _) in enumerate(cooked_maps)]
        made, report["lists"] = n64_lists.sections(base, listed, data.root, tempfile.mkdtemp(prefix="lists-work-"),
                                                   jobs, "duke")
        sections.update(made)

    if audio:
        snd_cache = pathlib.Path(cache) / "snd-codec"
        parts, report["effects"] = swcart.effects(vocs, 4, snd_cache, min(8, jobs))
        sections.update(parts)
        if con is not None:
            named_songs = {n for n in con[1] if n.endswith(".MID")}
            present_songs = set(data.names(".MID"))
            report["songs_absent"] = sorted(named_songs - present_songs)
            if data.shareware:
                # The original 1.3d scripts also name the other episodes' music.
                need(present_songs <= named_songs, "songs no shareware script names", sorted(present_songs - named_songs))
            else:
                need(not report["songs_absent"], "songs the scripts name are absent", report["songs_absent"])
        parts, report["music"] = songs(data, snd_cache)
        sections.update(parts)
        if data.animation_names:
            sections[ID_CUTS], report["cutscenes"] = cutscenes(data, video_scale)
    return sections, report


KINDS = (("art (TEXL, TDIR, TMET, TPAL)", ("TEXL", "TDIR", "TMET", "TPAL")),
         ("masks (MBIT, MDIR)", ("MBIT", "MDIR")),
         ("sound effects", ("sound effects",)),
         ("music: MIDI songs and bank", ("music",)),
         ("maps (cores, records, MAPS)", ("map cores", "map records", "MAPS")),
         ("static lists", ("static lists",)),
         ("cutscenes", ("cutscenes",)),
         ("game resources, UI, TABL", ("game resources", "UI", "TABL")))


def section_kind(ident):
    if ident in MUSIC_IDS:
        return "music"
    if ident == ID_CUTS:
        return "cutscenes"
    if ident in (ID_PALETTE, ID_CON, ID_EDITION):
        return "game resources"
    return n64_pack.section_kind(ident)


def build(sections, lz_cache):
    """(pack, stored bytes per kind, file table bytes) as shadow/cart.build,
    the CON image compressed (duke-cook.md 4)."""
    return swcart.build(sections, lz_cache, section_kind, {ID_CON})


def budget(kinds, table):
    rows = [("resident image, code units (the pack's ROM offset)", RESIDENT), ("file table", table)]
    for label, names in KINDS:
        rows.append((label, sum(kinds.get(n, {}).get("cart", 0) for n in names)))
    known = {n for _, names in KINDS for n in names}
    need(not set(kinds) - known, "sections of no budget class", sorted(set(kinds) - known))
    return rows, sum(b for _, b in rows)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", type=pathlib.Path, default=DATA)
    ap.add_argument("--con-dir", type=pathlib.Path, help="the CON tool's output (con.bin, con-names.txt)")
    ap.add_argument("--maps", help="comma-separated map directory names (default: all 41)")
    ap.add_argument("--no-audio", dest="audio", action="store_false")
    ap.add_argument("--lists", action="store_true", help="add every map's static lists (rule D)")
    ap.add_argument("--ui", action="store_true", help="add the front end's UI section and its tiles")
    ap.add_argument("--complete", action="store_true", help="refuse anything but the shipping cart")
    ap.add_argument("-o", "--output", type=pathlib.Path)
    ap.add_argument("--cache", type=pathlib.Path, default=CONTENT / "duke",
                    help="tile, codec and LZ caches (default $B64_WORK/content/duke)")
    ap.add_argument("--report", type=pathlib.Path)
    ap.add_argument("--jobs", type=int)
    ap.add_argument("--video-scale", type=int, choices=(1, 2), default=1)
    ns = ap.parse_args(argv)
    if ns.complete and not (ns.con_dir and ns.lists and ns.ui and ns.audio and ns.maps is None):
        ap.error("--complete needs --con-dir, --lists, --ui, audio and all maps (no --maps)")
    names = sorted({n for n in ns.maps.split(",") if n}, key=lambda n: map_order(n.upper() + ".MAP")) \
        if ns.maps else None
    data = Data(ns.data)
    sections, report = cook(data, ns.cache, ns.jobs, ns.con_dir, names, ns.audio, ns.video_scale, ns.lists, ns.ui)
    pack, kinds, table = build(sections, ns.cache)
    from . import check
    check.validate(pack, data, con_input(ns.con_dir, data)[:2] if ns.con_dir else None, ns.audio,
                   names, ns.complete)
    rows, total = budget(kinds, table)
    report.update(kinds=kinds, pack_bytes=len(pack), budget=[[label, b] for label, b in rows], total=total,
                  cart_bytes=CART_BYTES, free=CART_BYTES - total)
    for label, b in rows:
        print(f"{label:52s} {b:12,d}  {b / 2 ** 20:6.2f} MiB")
    print(f"{'cart end (2 MiB + pack)':52s} {total:12,d}  {total / 2 ** 20:6.2f} MiB of 64 "
          f"({(CART_BYTES - total) / 2 ** 20:+.2f} free)")
    for name, walls in report["irregular_walls"].items():
        print(f"map {name}: irregular walls cooked as stored: {walls}")
    if report["con"].get("cooked") is False:
        print(f"con: {report['con']['note']}")
    if "music" in report:
        m = report["music"]
        print(f"music: {len(m['songs'])} songs, {m['samples']} bank samples, MIDD {m['midd']:,d} bytes, "
              f"MIDB {m['midb']:,d} bytes, song buffer {m['buffer']:,d} of {m['song_row']:,d}")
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
