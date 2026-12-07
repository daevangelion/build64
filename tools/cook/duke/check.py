# SPDX-License-Identifier: MIT
"""Validate a Duke Nukem 3D cart pack section by section against the data
it was cooked from (docs/specs/duke-cook.md 9, the formats of
docs/formats/n64-*.md): the file table with the engine's reader rules,
every stored section's check word and compressed stream, then each
section's own header and the facts the spec fixes.

    python3 -m tools.cook.duke.check PACK [--data DIR] [--con-dir DIR]
        [--maps NAME,...] [--complete]

--maps: the maps the pack must hold, in order (default all 41);
--complete: the shipping cart: the CON image (43), the songs and bank (26,
27), the UI section and every map's static lists must be there too.
The cook runs `validate` on every pack before it writes it."""
import argparse
import hashlib
import pathlib
import struct
import sys
import zlib

import numpy as np

from .. import n64_cuts, n64_game, n64_lists, n64_map, n64_masks, n64_midi, n64_pack, n64_snd, n64_tiles, n64_ui
from ..strict import need
from . import cart
from . import maps as dmaps
from . import static
from . import ui as dui
from .source import DATA, EMPTY_TILES, VIEW_PALETTES, Data, period

CORE_HEADER = struct.Struct(">4s11I5i8I16h3I")
CORE_HORIZON = struct.Struct(">I12x")
WALL = n64_map._BE["Wall"]


def _sections(pack):
    """{id: bytes as used} of a pack (tools/restab's reader rules)."""
    restab = n64_pack._restab()
    count = struct.unpack_from(">I", pack, 8)[0]
    end, rows = restab.parse(pack[:32 + 24 * count])
    need(end == len(pack), f"pack: table says {end} bytes, pack has {len(pack)}")
    return {row[0]: restab.section(pack, row) for row in rows}


def _game(data, kind, label):
    magic, version, got, count = n64_game.HEADER.unpack_from(data)
    need(magic == b"B64G" and version == n64_game.VERSION and got == kind, f"{label}: B64G header")
    out = {}
    for i in range(count):
        ident, offset, size = n64_game.ENTRY.unpack_from(data, n64_game.HEADER.size + n64_game.ENTRY.size * i)
        need(offset + size <= len(data), f"{label}: entry {ident} past the end")
        out[ident] = data[offset:offset + size]
    return out


def tiles(s, data):
    art = data.tiles()
    if n64_ui.SECTION_ID in s:
        art.update(dui.glyph_tiles(art, data.colours(), shareware=data.shareware))
    count = max(art) + 1
    magic, version, n, store = n64_tiles.DIR_HEADER.unpack_from(s[n64_pack.ID_TILEDIR])
    need(magic == b"B64T" and version == n64_tiles.VERSION and n == count, "TDIR header", (magic, version, n))
    need(store == len(s[n64_pack.ID_TEXELS]), f"TDIR: store {store}, TEXL {len(s[n64_pack.ID_TEXELS])}")
    need(n64_pack.ID_TILEDIR_HALF not in s, "no half-resolution set (duke-cook.md 10)")
    for num in EMPTY_TILES:
        word = n64_tiles.ENTRY.unpack_from(s[n64_pack.ID_TILEDIR], n64_tiles.DIR_HEADER.size + 8 * num)[0]
        need(word >> 28 == n64_tiles.FMT_EMPTY, f"TDIR: tile {num} is not empty")
    meta = s[n64_pack.ID_TILEMETA]
    magic, version, n, _ = struct.unpack_from(">4sIII", meta)
    need(magic == b"B64I" and n == count, "TMET header")
    for num in range(count):
        w, h = struct.unpack_from(">hh", meta, 16 + 4 * num)
        t = art.get(num)
        need((w, h) == ((t.width, t.height) if t else (0, 0)), f"TMET: tile {num} size {w} x {h}")
    pal = s[n64_pack.ID_PALETTES]
    magic, version, count_l, bases = n64_tiles.PAL_HEADER.unpack_from(pal)
    lookups = len(data.colours().lookups)
    need(magic == b"B64P" and count_l == lookups == 26 and bases == len(VIEW_PALETTES), "TPAL header",
         (magic, count_l, bases))
    ids = n64_tiles.BASE_IDS
    need(len(pal) == 16 + 5 * ids + 4 * lookups + 256 * lookups + 512 * lookups * bases, "TPAL size")
    variants = [list(VIEW_PALETTES).index(i) if i in VIEW_PALETTES else 0 for i in range(ids)]
    need(list(pal[16:16 + ids]) == variants and not any(pal[16 + ids:16 + 5 * ids]),
         "TPAL: base palette id to variant (0, 1, 5), no rectangles", list(pal[16:16 + ids]))
    need(s[n64_pack.ID_TABLES] == np.frombuffer(data.tables(), "<i2").astype(">i2").tobytes(), "TABL")
    for ident, magic in ((n64_masks.ID_DIR, b"B64K"), (n64_masks.ID_BITS, b"B64B")):
        need(s[ident][:4] == magic, f"mask section {ident}: magic")
    need(n64_masks.ID_DIR + 2 not in s and 24 not in s and 25 not in s, "one tile set, no voxel models")


def maps(s, data, names=None):
    """The map sections; names: the maps the pack must hold, in order
    (default every map of the data, duke-cook.md 9)."""
    head = s[n64_pack.ID_MAPS]
    magic, version, count, _ = struct.unpack_from(">4sIII", head)
    need(magic == b"B64D" and len(head) == 16 + 16 * count, "MAPS header")
    files = {cart.map_name(n): n for n in data.map_names()}
    rows = [struct.unpack_from(">12s", head, 16 + 16 * i)[0].rstrip(b"\0").decode("ascii") for i in range(count)]
    want = list(files) if names is None else list(names)
    need(rows == want, "MAPS: not the cart's maps", sorted(set(rows) ^ set(want))[:8])
    for i in range(count):
        raw, ident, tileset, _ = struct.unpack_from(">12sHBB", head, 16 + 16 * i)
        name = raw.rstrip(b"\0").decode("ascii")
        need(ident == n64_pack.ID_MAP + 2 * i and tileset == 0 and name in files, f"MAPS row {i}: {name}")
        file = data.file(files[name])
        pm = data.map(files[name])
        c = dmaps.cook(pm)
        core = s[ident]
        f = CORE_HEADER.unpack_from(core)
        need(f[0] == b"B64M" and f[1] == n64_map.VERSION_HORIZON and f[2] == len(core), f"{name}: core header")
        need(f[4:8] == (len(c.sectors), len(c.walls), len(c.sprites), cart.SPRITE_POOL), f"{name}: core counts")
        need(f[8:11] == (cart.DEFAULT_VISIBILITY, 0, dmaps.PSKYBITS) and f[11] == 0, f"{name}: visibility and sky")
        need(f[12:17] == c.start, f"{name}: start {f[12:17]}, cooked {c.start}")
        need(list(f[25:41]) == c.sky + [0] * (16 - len(c.sky)), f"{name}: sky offsets")
        need(f[42] == len(c.mirrors), f"{name}: {f[42]} links, {len(c.mirrors)} mirrors")
        need(CORE_HORIZON.unpack_from(core, CORE_HEADER.size)[0] == c.horizon, f"{name}: horizon")
        walls = f[18]
        for w, wall in enumerate(pm.map.walls):     # every wall as stored, irregular ones included
            need(core[walls + WALL.size * w:walls + WALL.size * (w + 1)] == WALL.pack(*wall), f"{name}: wall {w}")
        rec = s[ident + 1]
        r = n64_map.RECORDS_HEADER.unpack_from(rec)
        need(r[0] == b"B64X" and len(rec) == n64_map.RECORDS_HEADER.size and r[-2] == zlib.crc32(file),
             f"{name}: records section")
        lists = s.get(n64_lists.ident(i))
        if lists is not None:
            magic, version, lns, lnw = struct.unpack_from(">4sIII", lists)
            need(magic == b"B64L" and version == n64_lists.VERSION and (lns, lnw) == (len(c.sectors), len(c.walls)),
                 f"{name}: lists header")
            listed, _ = static.rule_bits(cart.map_view(pm))
            for sect in range(lns):
                at = struct.unpack_from(">I", lists, 16 + 8 * sect)[0]
                need(not at or listed[sect], f"{name}: lists for sector {sect}, which rule D does not list")
    stray = [i for i in s if n64_lists.ID_BASE <= i < n64_lists.ID_BASE + 1024 and i - n64_lists.ID_BASE >= count]
    need(not stray, "lists sections of no map", stray)


def sounds(s, data, con_names):
    head, names, samples = n64_snd.read_sndn(s[n64_snd.ID_SFXT])
    got = [n for n, _ in names]
    vocs, _ = cart.voc_files(data, con_names)
    want = sorted(vocs)                     # no taunts on the carts (Main, 2026-12-06)
    need(got == want, "SNDN names", sorted(set(got) ^ set(want))[:12])
    need(all(o < len(s[n64_snd.ID_SFXB]) for o, _, _, _, _ in samples), "SFXB: a sample past the end")


def cutscenes(s, data):
    if not data.animation_names:
        need(cart.ID_CUTS not in s, "this Duke edition has no cutscenes")
        return
    cut = s[cart.ID_CUTS]
    magic, version, count, _ = n64_cuts.HEADER.unpack_from(cut)
    need(magic == b"B64V" and version == n64_cuts.VERSION and count == len(data.animation_names), "B64V header",
         (magic, version, count))
    anims = data.animations()
    for i, name in enumerate(data.animation_names):
        width, height, rate, frames, offset, size = n64_cuts.ROW.unpack_from(cut, 16 + 16 * i)
        anim = anims[i][1]
        need((frames, width in (anim.width, (anim.width + 1) // 2)) == (len(anim.frames), True) and
             height in (anim.height, (anim.height + 1) // 2), f"B64V row {i} ({name})")
        need(rate == period(name), f"B64V row {i} ({name}): period {rate}")
        need(offset % 16 == 0 and offset + size <= len(cut), f"B64V row {i}: block")


def resources(s, data, con_image):
    pal = _game(s[cart.ID_PALETTE], n64_game.PALETTE, "PALETTE")
    need(pal == dict(enumerate(data.colours().stored)) and all(len(p) == 768 for p in pal.values()),
         "PALETTE: the six base palettes")
    if con_image is None:
        need(cart.ID_CON not in s, "CON section without its image")
    else:
        need(_game(s[cart.ID_CON], n64_game.CON, "CON") == {0: con_image}, "CON: the image, unchanged")
    if data.shareware:
        need(cart.ID_EDITION in s and
             _game(s[cart.ID_EDITION], n64_game.EDITION, "EDITION") == {0: struct.pack(">I", cart.SHAREWARE_EDITION)},
             "EDITION: expected Duke shareware")
    else:
        need(cart.ID_EDITION not in s, "EDITION: Atomic must omit section 42")


def ui(s, *, has_logo=True):
    if n64_ui.SECTION_ID not in s:
        return
    data = s[n64_ui.SECTION_ID]
    head = n64_ui.HEADER.unpack_from(data)
    need(head[0] == b"B64U" and head[1] == n64_ui.VERSION_EXT and head[2] == len(data) <= n64_ui.LIMIT,
         "UI header", head[:3])
    need(head[4] == len(dui.FONTS) and head[12] == len(n64_ui.TEXTS) + len(n64_ui.EXT_STRINGS) and
         head[13] == dui.CART, "UI: fonts, strings, cart id", head[4], head[12], head[13])
    off = head[9] + 2 * (len(n64_ui.LAYOUT) + n64_ui.EXT_LAYOUT.index("LOGO_CUT"))
    need(struct.unpack_from(">hh", data, off) == ((dui.LOGO_ROW, dui.LOGO_TIME) if has_logo else (-1, 0)),
         "UI: logo row/time does not match cutscenes")
    for k, (first, _) in enumerate(dui.FONTS):
        tile, glyphs = struct.unpack_from(">HB", data, head[3] + k * (n64_ui.FONT.size + n64_ui.GLYPHS))
        need((tile, glyphs) == (first, n64_ui.GLYPHS), f"UI font {k}")


def completeness(s, con, *, shareware=False):
    """ValueError unless the sections are a shipping cart's: the CON image,
    the songs and bank, the UI, cutscenes, effects and every map's lists."""
    count = struct.unpack_from(">I", s[n64_pack.ID_MAPS], 8)[0]
    absent = [name for ident, name in ((cart.ID_CON, "CON 43"), (26, "songs 26"), (27, "bank 27"),
                                           (n64_ui.SECTION_ID, "UI 38"),
                                       (n64_snd.ID_SFXT, "effects 5"))
              if ident not in s]
    if shareware:
        if cart.ID_EDITION not in s:
            absent.append("EDITION 42")
    elif cart.ID_CUTS not in s:
        absent.append("cutscenes 39")
    absent += [f"lists of map {m}" for m in range(count) if n64_lists.ident(m) not in s]
    need(con is not None and not absent, "not a complete cart", absent[:8])


def music(s, data):
    """The songs (26) and bank (27): every MID of the GRP once, by name
    (duke-cook.md 8; n64-midi.md)."""
    need(all(i in s for i in cart.MUSIC_IDS), "the songs and bank (26, 27) are missing")
    midd = s[n64_midi.ID_MIDD]
    magic, _, _, _, count, buffer, _, _ = n64_midi.MIDD_HEADER.unpack_from(midd)
    rows = [n64_midi.SONG_ENTRY.unpack_from(midd, n64_midi.MIDD_HEADER.size + n64_midi.SONG_ENTRY.size * i)
            for i in range(count)]
    got = sorted(r[0].rstrip(b"\0").decode("ascii") for r in rows)
    want = sorted(n64_midi.song_name(n) for n in data.names(".MID"))
    need(magic == b"MIDD" and got == want, "MIDD: not the GRP's songs", sorted(set(got) ^ set(want))[:8])
    need(buffer <= n64_midi.SONG_ROW_BYTES and all(r[1] + r[2] <= len(midd) for r in rows), "MIDD: song extents")
    need(len(s[n64_midi.ID_MIDB]) > 0, "MIDB: empty bank")


def validate(pack, data, con=None, audio=True, names=None, complete=False):
    """ValueError unless every section of the pack is what the cook must
    write (con: (image, names) or None; audio: effects, songs and
    cutscenes; names: the maps, default all; complete: a shipping cart).
    Returns {id: bytes as used}."""
    s = _sections(pack)
    tiles(s, data)
    maps(s, data, None if complete else names)
    resources(s, data, con[0] if con else None)
    ui(s, has_logo=audio and bool(data.animation_names))
    if audio:
        sounds(s, data, con[1] if con else None)
        cutscenes(s, data)
        music(s, data)
    else:
        need(not any(i in s for i in (*cart.MUSIC_IDS, cart.ID_CUTS, n64_snd.ID_SFXT, n64_snd.ID_SFXB)),
             "audio in a pack without audio")
    if complete:
        completeness(s, con, shareware=data.shareware)
    known = {n64_pack.ID_PALETTES, n64_pack.ID_TABLES, n64_pack.ID_TEXELS, n64_pack.ID_MAPS, n64_pack.ID_TILEDIR,
             n64_pack.ID_TILEMETA, n64_masks.ID_DIR, n64_masks.ID_BITS, cart.ID_PALETTE, cart.ID_CON, cart.ID_CUTS,
             cart.ID_EDITION,
             n64_snd.ID_SFXT, n64_snd.ID_SFXB, n64_ui.SECTION_ID, *cart.MUSIC_IDS}
    stray = [i for i in s if i not in known and not n64_pack.ID_MAP <= i]
    need(not stray, "sections the Duke cart does not have", stray)
    return s


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack", type=pathlib.Path)
    ap.add_argument("--data", type=pathlib.Path, default=DATA)
    ap.add_argument("--con-dir", type=pathlib.Path)
    ap.add_argument("--maps", help="comma-separated map directory names the pack holds, in order (default all)")
    ap.add_argument("--complete", action="store_true", help="the shipping cart: CON, songs, UI and lists too")
    ns = ap.parse_args(argv)
    data = Data(ns.data)
    data.check()
    con = cart.con_input(ns.con_dir, data)[:2] if ns.con_dir else None
    pack = ns.pack.read_bytes()
    s = _sections(pack)
    validate(pack, data, con, n64_snd.ID_SFXT in s, ns.maps.split(",") if ns.maps else None, ns.complete)
    print(f"{ns.pack}: {len(s)} sections valid, sha256 {hashlib.sha256(pack).hexdigest()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
