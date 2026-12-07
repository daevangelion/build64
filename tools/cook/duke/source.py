# SPDX-License-Identifier: MIT
"""Duke Nukem 3D Atomic Edition and shareware 1.3d data. The Atomic format
is documented in docs/specs/duke-data.md (DD below). Every game file comes from DUKE3D.GRP,
checked by SHA-256 before anything is read (duke-cook.md 1). Nothing else
of the directory is read: the carts carry no taunts (Main, 2026-12-06), so
DUKE.RTS is not.

    tiles      TILES000.ART-TILES019.ART: tiles 0..5,119 (DD 1); tile 560
               (MIRROR) empty and the run-time tiles 5,120-5,124 empty
               entries (duke-cook.md 3)
    colours    PALETTE.DAT's palette, 32-row shade table and translucency
               table (its 8,192 trailing bytes not read, DD 2.1); the 26
               `pal` tables built from LOOKUP.DAT's 25 remaps (DD 2.2: row
               s, entry j of `pal` p is T0[s][M_p[j]]); the six base
               palettes (DD 2.3: PALETTE.DAT's, then LOOKUP.DAT's five);
               the view's base palette ids that TPAL draws: 0 base, 1
               water, 5 slime (duke-view.md 9.2, duke-cook.md 2)
    maps       the 41 MAP files, in episode and level order
    effects    every VOC file
    animations the 11 ANM files in the cart's row order (duke-cook.md 7),
               each with the R - 1 frames the game shows (duke-audio.md
               7.2, N9; Main 2026-12-06)
    songs      the 42 MID files as stored (D31, for the MIDI cook)
    con        GAME.CON, DEFS.CON, USER.CON (their SHA-256s are checked
               against the compiled image's, duke-cook.md 4)"""
import dataclasses
import functools
import hashlib
import pathlib
import re

import numpy as np

from .. import WORK, build_map, src_anm, src_art, src_grp, src_pal
from ..strict import need
from . import shareware

DATA = WORK / "data/duke"
GRP = "DUKE3D.GRP"
PINNED = {GRP: "5eaee377b4d4bc3d541555f216032fbe22444a20d80108923fba97e5144c2fba"}
LEVELS = 64              # shade levels of the cart's TPAL: level l shows row min(l, 31)
SHADES = 32
ART_TILES = 5120         # tiles 0..5,119 from the ART files (DD 1)
RUN_TIME_TILES = tuple(range(5120, 5125))   # camera screen, cutscene frame, loaded save, tilted view, save picture
MIRROR = 560             # 0 x 0 at boot (DD 5.2)
EMPTY_TILES = (MIRROR, *RUN_TIME_TILES)
LOOKUP_DAT = "LOOKUP.DAT"
BASE_PALETTES = 6        # DD 2.3: normal, under water, slime / night vision, title, 3D Realms logo, episode 0 end
BLACK_255 = (0, 1, 2)    # base palettes whose colour 255 the game sets to black
# The view's base palette ids (game_view_t.palette) with a TPAL variant, and the DD 2.3 palette each draws
# (duke-view.md 9.2; duke-cook.md 2: V = 3, every other id draws variant 0, Main 2026-12-06).
VIEW_PALETTES = {0: 0, 1: 1, 5: 2}
CON_FILES = ("GAME.CON", "DEFS.CON", "USER.CON")
# The cart's cutscene rows (duke-cook.md 7: the GRP's directory order) and each one's frame period in 1/120 s
# (DD 8; Main, 2026-12-06).
ANIMATIONS = ("LOGO.ANM", "CINEOV2.ANM", "CINEOV3.ANM", "RADLOGO.ANM", "DUKETEAM.ANM", "VOL41A.ANM",
              "VOL42A.ANM", "VOL43A.ANM", "VOL4E1.ANM", "VOL4E2.ANM", "VOL4E3.ANM")
PERIODS = {"LOGO.ANM": 9, "VOL41A.ANM": 14, "VOL4E2.ANM": 14, "CINEOV2.ANM": 18, "VOL42A.ANM": 18}
DEFAULT_PERIOD = 10
# The 6 VOCs no `definesound` line names (DD 6.2), dropped (Main, 2026-12-06).
UNNAMED_VOCS = ("BLANK.VOC", "DSCREM38.VOC", "PAIN13.VOC", "PAIN28.VOC", "PIGWRN.VOC", "PISSIN01.VOC")
# The 1.3d GRP has the same unused files except BLANK.VOC, which is absent.
SHAREWARE_UNNAMED_VOCS = UNNAMED_VOCS[1:]
MAP_NAME = re.compile(r"^E(\d)L(\d+)\.MAP$")


def period(name):
    return PERIODS.get(name, DEFAULT_PERIOD)


def lookup_dat(data, label=LOOKUP_DAT):
    """({pal: (256,) remap} of the K remaps in file order, [5 x (768,) base
    palettes, 6-bit as stored]) (DD 2.2)."""
    data = bytes(data)
    need(len(data) >= 1, f"{label}: empty")
    count = data[0]
    need(len(data) == 1 + 257 * count + 5 * 768, f"{label}: {len(data)} bytes for {count} remaps")
    remaps = {}
    for i in range(count):
        at = 1 + 257 * i
        pal = data[at] - 256 if data[at] >= 128 else data[at]
        need(0 < pal and pal not in remaps, f"{label}: remap {i}: pal {pal}")
        remaps[pal] = np.frombuffer(data, np.uint8, 256, at + 1)
    at = 1 + 257 * count
    bases = [data[at + 768 * k:at + 768 * (k + 1)] for k in range(5)]
    for k, base in enumerate(bases):
        need(max(base) < 64, f"{label}: base palette {k + 1} is not 6-bit")
    return remaps, bases


@dataclasses.dataclass(frozen=True, eq=False)
class Colours:
    """The palettes and tables in the shape n64_tiles and tilefmt read."""
    palette: np.ndarray        # 256 x RGB, 8-bit (PALETTE.DAT widened)
    shades: np.ndarray         # 32 x 256: T0
    translucency: np.ndarray
    remaps: dict               # {pal: (256,)} of LOOKUP.DAT
    stored: tuple              # the six base palettes, 768 bytes each, 6-bit as stored

    @property
    def base(self):
        return self.base_of(0)

    @functools.lru_cache(maxsize=None)
    def shown(self, k):
        """DD 2.3 palette k as shown: 8-bit, colour 255 black in 0, 1, 2."""
        need(0 <= k < BASE_PALETTES, "Duke base palette", k)
        pal = src_pal.widen6(np.frombuffer(self.stored[k], np.uint8).reshape(256, 3))
        return src_pal.display_palette(pal) if k in BLACK_255 else pal

    def base_of(self, ident):
        """The view's base palette id `ident` as drawn (VIEW_PALETTES)."""
        need(ident in VIEW_PALETTES, "Duke view base palette id", ident)
        return self.shown(VIEW_PALETTES[ident])

    @property
    def palette_ids(self):
        return {ident: "PALETTE.DAT" if k == 0 else f"{LOOKUP_DAT} palette {k}" for ident, k in VIEW_PALETTES.items()}

    @functools.cached_property
    def tables(self):
        """{pal: 32 x 256}: pal 0 is T0; pal p's row s, entry j is T0[s][M_p[j]]."""
        out = {0: self.shades}
        for pal, remap in sorted(self.remaps.items()):
            out[pal] = self.shades[:, remap]
        return out

    @functools.cached_property
    def lookups(self):
        """{pal: LEVELS x 256}: shade level l shows row min(l, 31)."""
        rows = np.minimum(np.arange(LEVELS), SHADES - 1)
        return {pal: t[rows] for pal, t in self.tables.items()}

    def shade0(self, lookup):
        return self.base[self.lookups[lookup][0]]


def map_order(name):
    m = MAP_NAME.match(name)
    need(m is not None, "not a Duke map name", name)
    return int(m.group(1)), int(m.group(2))


def shown_frames(anim, label):
    """The animation as the game shows it (duke-audio.md 7.2, N9; Main
    2026-12-06): with R records, the F = R - 1 pictures of ANM frames
    1..R-1, B64V picture k being ANM frame k + 1 (the picture after record
    k + 1); the base frame 0 is never shown. src_anm leaves out the last
    record when the header calls it the loop delta; it is drawn here over
    the frame before it as ANM frame R - 1, shown once (no looping)."""
    frames = anim.frames
    if anim.loop_delta:
        picture = np.array(frames[-1]).ravel()
        if anim.records[-1]:
            src_anm.run_skip_dump(anim.records[-1], picture, f"{label} record {len(anim.records) - 1}")
        last = picture.reshape(anim.height, anim.width)
        last.setflags(write=False)
        frames = frames + (last,)
    need(len(frames) == len(anim.records) >= 2, f"{label}: {len(anim.records)} records, at least 2 needed")
    return dataclasses.replace(anim, frames=frames[1:])


class Data:
    def __init__(self, root=DATA):
        self.root = pathlib.Path(root)
        need(self.root.is_dir(), "Duke Nukem 3D data not found", self.root)
        self._cache = {}

    def _once(self, key, make):
        if key not in self._cache:
            self._cache[key] = make()
        return self._cache[key]

    def _input(self):
        """The GRP bytes and digest, checked against the two supported editions."""
        def make():
            path = self.root / GRP
            body = path.read_bytes()
            digest = hashlib.sha256(body).hexdigest()
            need(digest == PINNED[GRP] or
                 (digest == shareware.GRP_SHA256 and len(body) == shareware.GRP_SIZE),
                 f"{path}: sha256 {digest}, expected Duke Atomic or 1.3d shareware")
            return body, digest
        return self._once("input", make)

    def check(self):
        return {GRP: self._input()[1]}

    @property
    def shareware(self):
        return self._input()[1] == shareware.GRP_SHA256

    @property
    def animation_names(self):
        return () if self.shareware else ANIMATIONS

    @property
    def grp(self):
        return self._once("grp", lambda: src_grp.Grp(self._input()[0], GRP))

    def file(self, name):
        return self.grp.file(name)

    def names(self, suffix):
        return [n for n in self.grp.names() if n.endswith(suffix)]

    def files(self, suffix):
        """{NAME: bytes} of every GRP entry ending in suffix, by name."""
        return {n: self.file(n) for n in sorted(self.names(suffix))}

    def map_names(self):
        return sorted(self.names(".MAP"), key=map_order)

    def map(self, name):
        """build_map.PlainMap; irregular walls are returned in `irregular`."""
        return build_map.read_plain(self.file(name), name, strict=False)

    def tileset(self):
        def make():
            names = sorted((n for n in self.grp.names() if src_art.FILE_NAME.match(n)), key=src_art.file_number)
            return src_art.TileSet(src_art.parse(self.file(n), n) for n in names)
        return self._once("tiles", make)

    def tiles(self):
        """{num: src_art.Tile} of tiles 0..5,124: the ART tiles, 560 and the
        run-time tiles empty (0 x 0; 560 keeps its animation word)."""
        art = self.tileset()
        art_tiles = 3328 if self.shareware else ART_TILES
        need(art.files[-1].end == art_tiles - 1, "unexpected Duke ART range", art.files[-1].end)
        tiles = dict(art.tiles)
        empty = np.zeros((0, 0), np.uint8)
        for num in EMPTY_TILES:
            anim = tiles[num].anim if num in tiles else src_art.picanm(0)
            tiles[num] = src_art.Tile(num, 0, 0, anim, empty)
        return tiles

    def colours(self):
        def make():
            data = self.file("PALETTE.DAT")
            used = 768 + 2 + SHADES * 256 + 65536
            need(len(data) >= used and int.from_bytes(data[768:770], "little") == SHADES,
                 "PALETTE.DAT: expected 32 shade rows and the translucency table")
            pal, shades, trans = src_pal.palette_dat(data[:used], "PALETTE.DAT")
            remaps, extra = lookup_dat(self.file(LOOKUP_DAT))
            need(sorted(remaps) == list(range(1, len(remaps) + 1)), f"{LOOKUP_DAT}: pal numbers", sorted(remaps))
            return Colours(src_pal.widen6(pal), shades, trans, remaps, (bytes(data[:768]), *extra))
        return self._once("colours", make)

    def tables(self):
        """TABLES.DAT's sine and arctangent (DD 2.4: the cart's TABL is Blood's rule)."""
        data = self.file("TABLES.DAT")
        need(len(data) >= 5376, "TABLES.DAT: short")
        return data[:5376]

    def animations(self):
        """[(name, src_anm.Anim of the frames the game shows)] in row order."""
        return [(name, shown_frames(src_anm.parse(self.file(name), name), name)) for name in self.animation_names]

    def con(self):
        """{name: bytes} of the three CON files."""
        return {name: self.file(name) for name in CON_FILES}
