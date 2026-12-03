# SPDX-License-Identifier: MIT
"""The Blood data extract as one object: case-insensitive files, the three
archives, the two tile sets (Blood, Cryptic Passage), palettes and lookups.
File and resource names come from docs/formats/src-*.md."""
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from .. import src_art, src_kvx, src_pal, src_tables
from ..strict import need
from . import gui, ini, rff, snd, tables

ARCHIVES = ("BLOOD.RFF", "SOUNDS.RFF", "GUI.RFF")
GAMES = {"blood": (None, "blood.ini"), "cryptic": ("cryptic", "cryptic/CRYPTIC.INI")}
PALETTES = ("BLOOD", "WATER", "BEAST", "SEWER", "INVULN1")
MAX_ART_FILES = 200


@dataclass(frozen=True, eq=False)
class Colours:
    palettes: dict        # name -> 256 x 3 as stored
    palette_ids: dict     # id -> name
    lookups: dict         # id -> 64 x 256 shade table (PLU)
    lookup_names: dict    # id -> name
    translucency: np.ndarray
    fog: np.ndarray       # FLU, unused by the game
    gamma: np.ndarray
    clu: dict             # name -> 256

    @property
    def base(self):
        """The base palette as displayed (entry 255 black)."""
        return src_pal.display_palette(self.palettes["BLOOD"])

    def base_of(self, ident):
        """Base palette `ident` (the PAL resource id) as displayed (entry 255 black)."""
        return src_pal.display_palette(self.palettes[self.palette_ids[ident]])

    def shade0(self, lookup):
        """Displayed colour of every tile index under one lookup at shade 0."""
        return self.base[self.lookups[lookup][0]]


class Extract:
    def __init__(self, root):
        self.root = Path(root)
        need(self.root.is_dir(), "data extract not found", self.root)
        self._names = {p.relative_to(self.root).as_posix().lower(): p
                       for p in sorted(self.root.rglob("*")) if p.is_file()}
        self._cache = {}

    def names(self):
        return sorted(self._names)

    def has(self, name):
        return name.lower() in self._names

    def file(self, name):
        path = self._names.get(name.lower())
        need(path is not None, "missing file in the extract", name)
        return path.read_bytes()

    def _once(self, key, make):
        if key not in self._cache:
            self._cache[key] = make()
        return self._cache[key]

    def rff(self, name):
        return self._once(("rff", name.lower()), lambda: rff.Rff(self.file(name), name.upper()))

    def art_names(self, game="blood"):
        """ART file per number: the add-on's file replaces the base file of the
        same name whole (src-art.md 4.1). The shareware has one file,
        share000.art (tiles 0..4095), instead of tiles000..017.art."""
        addon = GAMES[game][0]
        out = []
        for n in range(MAX_ART_FILES):
            name = f"tiles{n:03d}.art"
            if addon and self.has(f"{addon}/{name}"):
                out.append(f"{addon}/{name}")
            elif self.has(name):
                out.append(name)
            elif self.has(f"share{n:03d}.art"):
                out.append(f"share{n:03d}.art")
        return out

    def games(self):
        """The games of the extract in tile set order: Blood, then Cryptic
        Passage when its INI is present (the shareware has no add-on)."""
        return [game for game in GAMES if game == "blood" or self.has(GAMES[game][1])]

    def art(self, name):
        return self._once(("art", name.lower()), lambda: src_art.parse(self.file(name), name))

    def tileset(self, game="blood"):
        return self._once(("tiles", game), lambda: self._tileset(game))

    def _tileset(self, game):
        """The ART files' tiles, plus the font tiles the game builds from
        BLOOD.RFF's colour QFN fonts where the ART has none (the shareware:
        tools/cook/blood/gui.py)."""
        tiles = src_art.TileSet(self.art(n) for n in self.art_names(game))
        fonts = gui.font_tiles(self.rff("BLOOD.RFF")) if self.has("BLOOD.RFF") else {}
        for num, pixels in sorted(fonts.items()):
            if num not in tiles.tiles:
                tiles.tiles[num] = src_art.Tile(num, pixels.shape[1], pixels.shape[0], src_art.picanm(0), pixels)
        return tiles

    def colours(self):
        return self._once("colours", self._colours)

    def _colours(self):
        archive = self.rff("BLOOD.RFF")
        palettes, palette_ids, lookups, lookup_names = {}, {}, {}, {}
        for e in archive.of_type("PAL"):
            need(e.has_id, "PAL without an id", e.name)
            palettes[e.name] = src_pal.palette(archive.body(e), f"PAL {e.name}")
            palette_ids[e.id] = e.name
        for e in archive.of_type("PLU"):
            need(e.has_id, "PLU without an id", e.name)
            lookups[e.id] = src_pal.shade_table(archive.body(e), f"PLU {e.name}")
            lookup_names[e.id] = e.name
        need(set(PALETTES) <= set(palettes), "a palette the game selects is missing", sorted(palettes))
        need(0 in lookups, "no PLU 0")
        return Colours(palettes, palette_ids, lookups, lookup_names,
                       src_pal.translucency(archive.get_name("TLU", "TRANS"), "TLU TRANS"),
                       src_pal.shade_table(archive.get_name("FLU", "FOG"), "FLU FOG", rows=256),
                       tables.gamma(archive.get_name("DAT", "GAMMA")),
                       {e.name: src_pal.lookup(archive.body(e), f"CLU {e.name}") for e in archive.of_type("CLU")})

    def build_tables(self):
        return self._once("tables", lambda: src_tables.parse(self.file("tables.dat")))

    def surface(self):
        return self._once("surface", lambda: tables.surface(self.file("surface.dat")))

    def voxel_map(self):
        return self._once("voxmap", lambda: tables.voxel_map(self.file("voxel.dat")))

    def cosine(self):
        return tables.cosine(self.rff("BLOOD.RFF").get_name("DAT", "COSINE"))

    def lens(self):
        return tables.lens(self.rff("BLOOD.RFF").get_name("DAT", "LENS"))

    def voxels(self):
        """{id: (name, Model)} for every KVX resource."""
        archive = self.rff("BLOOD.RFF")
        return self._once("kvx", lambda: {e.id: (e.name, src_kvx.parse(archive.body(e), f"KVX {e.name}"))
                                          for e in archive.of_type("KVX")})

    def effects(self):
        return self._once("effects", lambda: snd.load_effects(self.rff("SOUNDS.RFF")))

    def ini(self, game="blood"):
        name = GAMES[game][1]
        return self._once(("ini", game), lambda: ini.Ini(self.file(name), name))

    def game_table(self, game="blood"):
        return ini.game_table(self.ini(game))
