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
                         (32, 2, len(n64_ui.PICTURES), len(n64_ui.STYLES), len(n64_ui.LAYOUT), len(n64_ui.STRINGS)))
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
        for i, (name, text) in enumerate(n64_ui.STRINGS):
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
                                     ("L", n64_ui.LAYOUT, "L_COUNT"),
                                     ("S", [n for n, _ in n64_ui.STRINGS], "S_COUNT")):
            self.assertEqual(by_prefix[prefix], [f"{prefix}_{n}" for n in names] + [count])


if __name__ == "__main__":
    unittest.main()
