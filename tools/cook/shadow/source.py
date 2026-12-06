# SPDX-License-Identifier: MIT
"""The Shadow Warrior data ($B64_WORK/data/sw) as three games over layered
files (src_grp.Layers):

    sw  Shadow Warrior          SW.GRP
    td  Twin Dragon             SW.GRP, then the dragon/ directory over it
    wt  Wanton Destruction      WT.GRP (a whole game: its own art, sounds,
                                maps and cutscenes)

A game's maps are the MAP files of its layers, a later layer's replacing the
earlier one's of the same name (sw 28; td 28: its 16 and the 12 SW maps it
does not replace, specs/sw-data.md 6; wt 32).
Art: TILESnnn.ART of every layer by number, a later layer's file replacing
the earlier one's of the same name whole (td: TILES021 replaced, 022 and
023 added). Palette: PALETTE.DAT (6-bit, 32 shades; the same file in both
GRPs); the palette swaps (`pal` 1..32) are built by the game and come from
the oracle's export $B64_WORK/data/sw-derived/palookup.bin when it exists
(docs/specs/sw-data.md 2), else only lookup 0 exists. Voxels: SWVOXFIL.TXT,
lines "tile voxel-number file" (# comments), naming KVX files of the GRP;
the cook numbers the models by distinct file (specs/sw-cook.md 5).
Effects: every VOC file; taunts: entries 1..10 of SW.RTS (beside the GRPs,
the same file for the three games, specs/sw-audio.md 5); cutscenes: the
four ANM files in the game's animation order (sw-audio.md 7); parental
lock: SWPLOCK.TXT (sw-cook.md 8); music: music/TrackNN.ogg, shared by the
three games (which track each map plays is the game's).

The shareware ($B64_WORK/data/sw-shareware, src-sw-shareware.md 2) is the
game sw over its own SW.GRP and SW.RTS: 4 maps, its own tiles, the first
two animations, no CD tracks."""
import dataclasses
import functools
import pathlib
import re
import struct

import numpy as np

from .. import WORK, build_map, src_art, src_grp, src_kvx, src_pal
from ..strict import need

DATA = WORK / "data/sw"
SHAREWARE = WORK / "data/sw-shareware"
DERIVED = WORK / "data/sw-derived"
GAMES = {"sw": ("SW.GRP",), "td": ("SW.GRP", "dragon"), "wt": ("WT.GRP",)}
TRACK = re.compile(r"^track(\d\d)\.ogg$", re.I)
VOXEL_LIST = "SWVOXFIL.TXT"
LOCK_LIST = "SWPLOCK.TXT"
TAUNTS = "SW.RTS"
TAUNT_ENTRIES = range(1, 11)     # entries 0 and 11 are the empty markers REMOSTRT, REMOSTOP
ANIMATIONS = ("SW.ANM", "SWEND.ANM", "SUMOCINM.ANM", "ZFCIN.ANM")   # the game's animation numbers 0..3
LEVELS = 64          # shade levels of the cart's TPAL (n64_tiles.palettes)


def palookup(data, label="palookup.bin"):
    """{pal: rows x 256} of the oracle's export (sw-data.md 2): "SWPL", u16
    rows, u16 count, then per table u16 pal and its rows."""
    data = bytes(data)
    need(len(data) >= 8 and data[:4] == b"SWPL", f"{label}: not SWPL")
    rows, count = struct.unpack_from("<HH", data, 4)
    need(rows > 0 and len(data) == 8 + count * (2 + 256 * rows), f"{label}: size for {count} tables of {rows} rows")
    out, at = {}, 8
    for _ in range(count):
        pal = struct.unpack_from("<H", data, at)[0]
        need(pal not in out, f"{label}: pal {pal} repeated")
        out[pal] = np.frombuffer(data, np.uint8, 256 * rows, at + 2).reshape(rows, 256)
        at += 2 + 256 * rows
    return out


def taunts(data, label=TAUNTS):
    """{RTSnn: VOC bytes} of an RTS lump file ("IWAD", u32 count, u32 directory
    offset; entries u32 offset, u32 size, 8-byte name; little endian): entries
    1..10 under the names RTS01..RTS10 (taunt n plays entry n; a name no VOC
    file can have, n64-snd.md 3.1)."""
    data = bytes(data)
    need(len(data) >= 12 and data[:4] == b"IWAD", f"{label}: not a lump file")
    count, table = struct.unpack_from("<II", data, 4)
    need(count > max(TAUNT_ENTRIES) and table + 16 * count <= len(data), f"{label}: directory")
    out = {}
    for n in TAUNT_ENTRIES:
        offset, size = struct.unpack_from("<II", data, table + 16 * n)
        need(size > 0 and offset + size <= len(data), f"{label}: entry {n}")
        out[f"RTS{n:02d}"] = data[offset:offset + size]
    return out


def lock_pairs(text, label=LOCK_LIST):
    """[(tile, replacement)] of the parental-lock list, ascending tile: lines
    "tile replacement" (blank lines and # comments skipped)."""
    pairs = {}
    for line in text.decode("latin-1").splitlines():
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        fields = line.split()
        need(len(fields) == 2 and all(f.isdigit() for f in fields), f"{label}: bad line", line)
        tile, swap = int(fields[0]), int(fields[1])
        need(tile not in pairs and tile < 65536 and swap < 65536, f"{label}: tile {tile}")
        pairs[tile] = swap
    return sorted(pairs.items())


@dataclasses.dataclass(frozen=True, eq=False)
class Colours:
    """The palette and shade table in the shape n64_tiles and tilefmt read."""
    palette: np.ndarray        # 256 x RGB, 8-bit (PALETTE.DAT widened)
    shades: np.ndarray         # numshades x 256 as stored
    translucency: np.ndarray
    swaps: dict                # {pal: rows x 256} of palookup.bin, pal 0 excepted

    @property
    def base(self):
        return src_pal.display_palette(self.palette)

    def base_of(self, ident):
        need(ident == 0, "Shadow Warrior has one base palette", ident)
        return self.base

    @property
    def palette_ids(self):
        return {0: "PALETTE.DAT"}

    @functools.cached_property
    def lookups(self):
        """{pal: LEVELS x 256}: shade level l shows row min(l, last row)
        (sw-data.md 3: Blood's rule, the last row 31)."""
        out = {0: self.shades}
        out.update((pal, rows) for pal, rows in self.swaps.items() if pal)
        return {pal: rows[np.minimum(np.arange(LEVELS), len(rows) - 1)] for pal, rows in sorted(out.items())}

    def shade0(self, lookup):
        return self.base[self.lookups[lookup][0]]


class Data:
    def __init__(self, root=DATA, derived=DERIVED):
        self.root = pathlib.Path(root)
        self.derived = pathlib.Path(derived)
        need(self.root.is_dir(), "Shadow Warrior data not found", self.root)
        self._layers = {}
        self._cache = {}

    def _once(self, key, make):
        if key not in self._cache:
            self._cache[key] = make()
        return self._cache[key]

    def _layer(self, name):
        if name not in self._layers:
            self._layers[name] = src_grp.open_layer(self.root / name)
        return self._layers[name]

    def layers(self, game):
        return src_grp.Layers(self._layer(n) for n in GAMES[game])

    def map_names(self, game):
        return [n for n in self.layers(game).names() if n.endswith(".MAP")]

    def map(self, game, name):
        """build_map.PlainMap; a structural breach is returned, not raised."""
        return build_map.read_plain(self.layers(game).file(name), f"{game}/{name}", strict=False)

    def art_names(self, game):
        layers = self.layers(game)
        return sorted((n for n in layers.names() if src_art.FILE_NAME.match(n)), key=src_art.file_number)

    def tileset(self, game):
        def make():
            layers = self.layers(game)
            return src_art.TileSet(src_art.parse(layers.file(n), f"{game}/{n}") for n in self.art_names(game))
        return self._once(("tiles", game), make)

    def colours(self, game):
        def make():
            pal, shades, trans = src_pal.palette_dat(self.layers(game).file("PALETTE.DAT"), f"{game}/PALETTE.DAT")
            export = self.derived / "palookup.bin"
            swaps = palookup(export.read_bytes(), str(export)) if export.is_file() else {}
            need(0 not in swaps or np.array_equal(swaps[0], shades), f"{export}: pal 0 is not PALETTE.DAT's table")
            return Colours(src_pal.widen6(pal), shades, trans, swaps)
        return self._once(("colours", game), make)

    def voxel_list(self, game):
        """[(tile, voxel number, KVX name upper case)] of SWVOXFIL.TXT."""
        rows = []
        for line in self.layers(game).file(VOXEL_LIST).decode("latin-1").splitlines():
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            fields = line.split()
            need(len(fields) == 3 and fields[0].isdigit() and fields[1].isdigit(), f"{VOXEL_LIST}: bad line", line)
            rows.append((int(fields[0]), int(fields[1]), fields[2].upper()))
        numbers = [r[1] for r in rows]
        need(len(set(numbers)) == len(numbers), f"{VOXEL_LIST}: voxel number repeated")
        return rows

    def voxels(self, game):
        """({model number: src_kvx.Model}, tile -> model number array (-1 none),
        [file name by model number]) of the voxel list: model k is the k-th
        distinct file (names in upper case) in the order of first appearance
        (specs/sw-cook.md 5: the script's 68 numbers name 59 files, over the
        engine's 64); the array covers the game's tile numbers."""
        def make():
            layers, rows = self.layers(game), self.voxel_list(game)
            files = list(dict.fromkeys(name for _, _, name in rows))
            models = {k: src_kvx.parse(layers.file(name), f"{game}/{name}") for k, name in enumerate(files)}
            tile_map = np.full(max(max(self.tileset(game).tiles), max(r[0] for r in rows)) + 1, -1, np.int16)
            for tile, _, name in rows:
                need(tile_map[tile] < 0, f"{VOXEL_LIST}: tile {tile} named twice")
                tile_map[tile] = files.index(name)
            return models, tile_map, files
        return self._once(("voxels", game), make)

    def lock(self, game):
        return lock_pairs(self.layers(game).file(LOCK_LIST))

    def taunts(self):
        return taunts((self.root / TAUNTS).read_bytes(), str(self.root / TAUNTS))

    def base_palette(self, game):
        """PALETTE.DAT's 768 bytes of 6-bit R, G, B as stored (specs/sw-sim.md 4.1)."""
        data = self.layers(game).file("PALETTE.DAT")
        need(len(data) >= 768, "PALETTE.DAT: short")
        return bytes(data[:768])

    def animations(self, game, names=ANIMATIONS):
        """[(name, ANM bytes)] in the game's animation order 0..3 (names: the
        first of them that the data has, the shareware's 0..1)."""
        layers = self.layers(game)
        return [(name, layers.file(name)) for name in names]

    def files(self, game, suffix):
        """{NAME: bytes} of every file of the game's layers ending in suffix."""
        layers = self.layers(game)
        return {n: layers.file(n) for n in layers.names() if n.endswith(suffix)}

    def tracks(self):
        """{CD track number: Ogg bytes} of music/."""
        out = {}
        for p in sorted((self.root / "music").iterdir()):
            m = TRACK.match(p.name)
            if m:
                out[int(m.group(1))] = p.read_bytes()
        return out
