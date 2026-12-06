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
lines "tile voxel-number file" (# comments),
naming KVX files of the GRP. Effects: every VOC file; cutscenes: every ANM
file; music: music/TrackNN.ogg, shared by the three games (which track each
map plays is the game's)."""
import dataclasses
import functools
import pathlib
import re
import struct

import numpy as np

from .. import WORK, build_map, src_art, src_grp, src_kvx, src_pal
from ..strict import need

DATA = WORK / "data/sw"
DERIVED = WORK / "data/sw-derived"
GAMES = {"sw": ("SW.GRP",), "td": ("SW.GRP", "dragon"), "wt": ("WT.GRP",)}
TRACK = re.compile(r"^track(\d\d)\.ogg$", re.I)
VOXEL_LIST = "SWVOXFIL.TXT"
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
        """({voxel number: src_kvx.Model}, tile -> voxel number array (-1 none)) of
        the voxel list; the array covers the game's tile numbers."""
        def make():
            layers, rows = self.layers(game), self.voxel_list(game)
            models = {}
            for _, number, name in rows:
                models[number] = src_kvx.parse(layers.file(name), f"{game}/{name}")
            tile_map = np.full(max(max(self.tileset(game).tiles), max(r[0] for r in rows)) + 1, -1, np.int16)
            for tile, number, _ in rows:
                need(tile_map[tile] < 0, f"{VOXEL_LIST}: tile {tile} named twice")
                tile_map[tile] = number
            return models, tile_map
        return self._once(("voxels", game), make)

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
