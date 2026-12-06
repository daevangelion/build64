# SPDX-License-Identifier: MIT
"""The UI section (n64-ui.md) on synthetic tile sets made here."""
import pathlib
import re
import struct
import unittest
from types import SimpleNamespace

from tools.cook import n64_ui

ROOT = pathlib.Path(__file__).resolve().parents[3]
SPECS = ((100, 1), (300, 0))          # two fonts: first tile, spacing


def tile(w, h):
    return SimpleNamespace(width=w, height=h)


def tileset(gap=None):
    """Font 0: glyph i is (i % 7 + 2) wide, 9 high, '@' (code 64) and DEL
    absent; font 1: 5x6 everywhere but '#' (code 35). Pictures 10..13."""
    tiles = {100 + i: tile(i % 7 + 2, 9) for i in range(96) if i not in (32, 95)}
    tiles.update({300 + i: tile(5, 6) for i in range(96) if i != 3})
    tiles.update({10: tile(320, 200), 11: tile(320, 200), 12: tile(142, 22), 13: tile(16, 16)})
    if gap is not None:
        del tiles[gap]
    return tiles


PICTURES = {"TITLE": (10, 160, 100, 0, 0, 0, 10, 65536), "MENU": (11, 160, 100, 0, 0, 0, 10, 65536),
            "BANNER": (12, 160, 20, -128, 0, 1, 14, 65536), "DIM": (-1, 0, 0, 127, 0, 0, 107, 20 * 65536)}
STYLES = {name: (0, -i, i, n64_ui.SHADOW, 3, 2) for i, name in enumerate(n64_ui.STYLES)}
STYLES["DETAIL"] = (1, 4, 0, 0, 0, 0)
LAYOUT = {name: i * 3 - 10 for i, name in enumerate(n64_ui.LAYOUT)}


def texts_with_ms(ms):
    """The default texts with string MS (id 92) replaced."""
    return tuple((name, ms if name == "MS" else text) for name, text in n64_ui.TEXTS)


def ids(ext_texts):
    """(name, text) by string id: version 1's, version 2's six, D29's."""
    return n64_ui.STRINGS + tuple(zip(n64_ui.EXT_STRINGS, ext_texts)) + n64_ui.MENU_STRINGS


def build(tilesets=None, **kw):
    args = dict(pictures=PICTURES, styles=STYLES, layout=LAYOUT, specs=SPECS)
    args.update(kw)
    return n64_ui.build(tilesets or [tileset(), tileset()], **args)


class SectionTest(unittest.TestCase):
    def test_layout(self):
        data, report = build()
        head = n64_ui.HEADER.unpack_from(data)
        self.assertEqual(head[:3], (b"B64U", n64_ui.VERSION, len(data)))
        self.assertEqual(len(data) % 16, 0)
        self.assertEqual(report["bytes"], len(data))
        fonts, nfonts, pics, npics, styles, nstyles, layout, nlayout, strings, nstrings = head[3:13]
        self.assertEqual((fonts, nfonts, npics, nstyles, nlayout, nstrings),
                         (32, 2, len(n64_ui.PICTURES), len(n64_ui.STYLES), len(n64_ui.LAYOUT),
                          len(n64_ui.TEXTS) + len(n64_ui.EXT_STRINGS)))
        for off in (fonts, pics, styles, layout, strings):
            self.assertEqual(off % 4, 0)
        rec = 8 + n64_ui.GLYPHS
        self.assertEqual(struct.unpack_from(">HBBBBH", data, fonts), (100, 96, 1, 9, 8, 0))
        widths = data[fonts + 8:fonts + rec]
        self.assertEqual(widths[33], 33 % 7 + 2)
        self.assertEqual((widths[32], widths[95]), (0, 0))
        self.assertEqual(struct.unpack_from(">HBBBBH", data, fonts + rec), (300, 96, 0, 6, 5, 0))
        self.assertEqual(data[fonts + rec + 8 + 3], 0)
        self.assertEqual(pics, fonts + 2 * rec)
        self.assertEqual(struct.unpack_from(">hhhbBBBHI", data, pics + 16 * 2), (12, 160, 20, -128, 0, 1, 0, 14, 65536))
        self.assertEqual(struct.unpack_from(">h", data, pics + 16 * 3)[0], -1)
        self.assertEqual(struct.unpack_from(">BbBBbBH", data, styles + 8), (0, -1, 1, n64_ui.SHADOW, 3, 2, 0))
        self.assertEqual([struct.unpack_from(">h", data, layout + 2 * i)[0] for i in range(nlayout)],
                         [LAYOUT[n] for n in n64_ui.LAYOUT])
        # version 2's ids 93..98 hold single spaces in a version 1 section (n64-ui.md 2, 6.1)
        self.assertEqual(n64_ui.EXT_AT, 93)
        for i, (name, text) in enumerate(ids([" "] * len(n64_ui.EXT_STRINGS))):
            at = struct.unpack_from(">H", data, strings + 2 * i)[0]
            self.assertEqual(data[at:data.index(b"\0", at)].decode(), text, name)

    def test_width(self):
        data, _ = build()
        rec = data[32:32 + 8 + n64_ui.GLYPHS]
        # 'A' (33) 7 wide, '@' (32) absent: skipped, spacing 1 between drawn glyphs.
        self.assertEqual(n64_ui.width(rec, "A"), 7)
        self.assertEqual(n64_ui.width(rec, "A@A"), 15)
        self.assertEqual(n64_ui.width(rec, "@"), 0)
        self.assertEqual(n64_ui.width(rec, " A"), 2 + 1 + 7)

    def test_line_height_is_tallest_glyph(self):
        """Glyph tiles of several heights (the shareware's QFN-built fonts):
        the record's height is the tallest."""
        ts = tileset()
        ts[150] = tile(4, 10)
        data, report = build([ts])
        self.assertEqual(struct.unpack_from(">HBBBBH", data, 32), (100, 96, 1, 10, 8, 0))
        self.assertEqual(report["fonts"][0]["height"], 10)

    def test_refusals(self):
        with self.assertRaises(ValueError):       # a string with a glyph the item font lacks
            build(strings=(("PRESS_START", "A@B"),))
        with self.assertRaises(ValueError):       # tile sets measure a font differently
            build([tileset(), tileset(gap=140)])
        with self.assertRaises(ValueError):       # a picture's tile missing from one set
            build([tileset(), tileset(gap=12)])
        with self.assertRaises(ValueError):       # a style naming a font that is not there
            build(styles=dict(STYLES, ITEM=(2, 0, 0, 0, 0, 0)))
        with self.assertRaises(ValueError):       # a look that misses a layout number
            build(layout={k: v for k, v in LAYOUT.items() if k != "BUSY_Y"})
        with self.assertRaises(ValueError):       # a font with no glyph tile
            build([{n: t for n, t in tileset().items() if not 300 <= n < 396}])
        with self.assertRaises(ValueError):       # over the driver's buffer
            build(strings=tuple((f"S{i}", "A" * 31) for i in range(260)))

    def test_ids_match_front_header(self):
        """engine/ui/front.h numbers the tables in the cook's order."""
        text = re.sub(r"/\*.*?\*/", " ", (ROOT / "engine/ui/front.h").read_text(), flags=re.S)
        enums = [re.findall(r"\b([A-Z_]+)\b", body) for body in re.findall(r"enum\s*\{([^}]*)\}", text)]
        by_prefix = {names[0].split("_")[0]: names for names in enums if names}
        for prefix, names, count in (("PIC", n64_ui.PICTURES, "PIC_COUNT"), ("ST", n64_ui.STYLES, "ST_COUNT"),
                                     ("L", n64_ui.LAYOUT, "L_COUNT")):
            self.assertEqual(by_prefix[prefix], [f"{prefix}_{n}" for n in names] + [count])
        # strings: version 1's, S_EXT (version 2's six), D29's from S_EXT + 6
        menu = [f"S_{n}" for n, _ in n64_ui.MENU_STRINGS]
        self.assertEqual(by_prefix["S"], [f"S_{n}" for n, _ in n64_ui.STRINGS] + ["S_EXT", menu[0], "S_EXT"] +
                         menu[1:] + ["S_COUNT"])
        # version 2: the appended ids start at the version 1 counts
        for prefix, names, first, end in (("PX", n64_ui.EXT_PICTURES, "PIC_COUNT", "PX_END"),
                                          ("SX", n64_ui.EXT_STYLES, "ST_COUNT", "SX_END"),
                                          ("LX", n64_ui.EXT_LAYOUT, "L_COUNT", "LX_END"),
                                          ("SS", n64_ui.EXT_STRINGS, "S_EXT", "SS_END")):
            self.assertEqual(by_prefix[prefix], [f"{prefix}_{names[0]}", first] +
                             [f"{prefix}_{n}" for n in names[1:]] + [end])
        self.assertEqual(by_prefix["FX"], [f"FX_{k.upper()}" for k in n64_ui.EXT_TABLES] + ["FX_COUNT"])


class ExtensionTest(unittest.TestCase):
    """Version 2 (n64-ui.md 6)."""

    def test_version_2(self):
        ext = {"names": [(n64_ui.NAME_EPISODE, 1, "Second", None, None, None),
                         (n64_ui.NAME_LEVEL, 0, None, "$map", 55, 300)],
               "layout": {"MSG_ALIGN": 1}, "strings": {"COMPLETED": "Completed"},
               "menus": {"EPISODE": (-1, 5, n64_ui.MENU_LEFT, 1, 2, 3, 4, 30, 46, 32, 150, 17)},
               "sounds": {"BACK": ("BACK.VOC", -100, 100, 200, 9), 12: ("CUE.VOC", 0, 0, 255, 1)},
               "sequences": [(None, None, [(10, 50), (11, 50)]), (1, 12, [(12, 8), (13, 8)])],
               "font_flags": {0: n64_ui.SKIPS}}
        data, _ = build(ext=ext, strings=texts_with_ms("@ ms"))
        head = n64_ui.HEADER.unpack_from(data)
        self.assertEqual(head[1], n64_ui.VERSION_EXT)
        self.assertEqual(head[3], 64)
        self.assertEqual(head[6], len(n64_ui.PICTURES) + len(n64_ui.EXT_PICTURES))
        self.assertEqual(head[8], len(n64_ui.STYLES) + len(n64_ui.EXT_STYLES))
        self.assertEqual(head[10], len(n64_ui.LAYOUT) + len(n64_ui.EXT_LAYOUT))
        self.assertEqual(head[12], len(n64_ui.TEXTS) + len(n64_ui.EXT_STRINGS))
        # COMPLETED is id 93, the D29 strings follow version 2's six
        def string(i):
            at = struct.unpack_from(">H", data, head[11] + 2 * i)[0]
            return data[at:data.index(b"\0", at)].decode()
        self.assertEqual([string(i) for i in range(92, 100)],
                         ["@ ms", "Completed", " ", " ", " ", " ", " ", "SPLIT SCREEN"])
        tables = dict(zip(n64_ui.EXT_TABLES, zip(*[iter(n64_ui.EXT_HEADER.unpack_from(data, 32))] * 2)))
        self.assertEqual({k: v[1] for k, v in tables.items()},
                         {"menus": 3, "names": 2, "sounds": 13, "lines": 0, "sequences": 2, "frames": 4})
        def text(at):
            return data[at:data.index(b"\0", at)].decode()
        kind, ep, title, mapname, best, par, _ = n64_ui.NAME.unpack_from(data, tables["names"][0])
        self.assertEqual((kind, ep, text(title), mapname), (0, 1, "Second", n64_ui.NONE))
        row = n64_ui.NAME.unpack_from(data, tables["names"][0] + n64_ui.NAME.size)
        self.assertEqual((row[2], text(row[3]), row[4], row[5]), (n64_ui.NONE, "$map", 55, 300))
        self.assertEqual(n64_ui.SOUND.unpack_from(data, tables["sounds"][0])[0], n64_ui.NONE)
        self.assertEqual(n64_ui.SOUND.size, 8)
        name, low, high, level, priority = n64_ui.SOUND.unpack_from(data, tables["sounds"][0] + 2 * n64_ui.SOUND.size)
        self.assertEqual((text(name), low, high, level, priority), ("BACK.VOC", -100, 100, 200, 9))
        menu = n64_ui.MENU.unpack_from(data, tables["menus"][0] + 2 * n64_ui.MENU.size)
        self.assertEqual(menu[:12], (-1, 5, n64_ui.MENU_LEFT, 1, 2, 3, 4, 30, 46, 32, 150, 17))
        self.assertEqual(n64_ui.SEQUENCE.unpack_from(data, tables["sequences"][0] + n64_ui.SEQUENCE.size),
                         (2, 2, 1, 12, 0))
        self.assertEqual(struct.unpack_from(">HBBBBBB", data, 64)[5], n64_ui.SKIPS)   # font 0 flags
        self.assertEqual(data[64 + 104 + 6], 0)                                         # font 1 flags

    def test_skipped_characters(self):
        """A string may hold characters the item font lacks only when that
        font skips them (n64-ui.md 6, G7)."""
        styles = dict(STYLES, ITEM=(1, 0, 0, 0, 0, 0))
        strings = texts_with_ms("# ms")
        with self.assertRaises(ValueError):
            build(ext={}, styles=styles, strings=strings)
        build(ext={"font_flags": {1: n64_ui.SKIPS}}, styles=styles, strings=strings)
        with self.assertRaises(ValueError):     # over 40 characters
            build(ext={}, strings=texts_with_ms("A" * 41))
        build(ext={}, strings=texts_with_ms("A" * 40))

    def test_match_only(self):
        """Kind 3: the episodes from `episode` on are match-only; no text, map or times."""
        data, _ = build(ext={"names": [(n64_ui.NAME_MATCH_ONLY, 2, None, None, None, None)]})
        off = struct.unpack_from(">H", data, 32 + 4)[0]
        self.assertEqual(n64_ui.NAME.unpack_from(data, off), (3, 2, n64_ui.NONE, n64_ui.NONE, n64_ui.NONE, n64_ui.NONE, 0))
        for bad in ((3, 2, "Title", None, None, None), (3, 2, None, "tank", None, None), (3, 2, None, None, 1, 2)):
            with self.assertRaises(ValueError):
                build(ext={"names": [bad]})


if __name__ == "__main__":
    unittest.main()
