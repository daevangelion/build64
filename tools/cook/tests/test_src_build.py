# SPDX-License-Identifier: MIT
"""Generic Build readers against synthetic inputs made here."""
import unittest

import numpy as np

from tools.cook import src_art, src_kvx, src_pal, src_tables
from tools.cook.strict import Cursor, SourceError


class StrictTest(unittest.TestCase):
    def test_cursor_accounts_for_every_byte(self):
        c = Cursor(bytes([1, 2, 0, 3, 0, 0, 0, 0xFF, 0xFF]), "t")
        self.assertEqual((c.u8(), c.u16(), c.u32(), c.i16()), (1, 2, 3, -1))
        c.end()
        with self.assertRaises(SourceError):
            c.take(1)
        left = Cursor(b"ab", "t")
        left.take(1)
        with self.assertRaisesRegex(SourceError, "1 unexplained trailing"):
            left.end()


class ArtTest(unittest.TestCase):
    def make(self):
        a = np.arange(6, dtype=np.uint8).reshape(2, 3)          # h=2, w=3
        b = np.full((4, 1), 255, np.uint8)
        word = 3 | (2 << 6) | (0xFB << 8) | (7 << 16) | (4 << 24) | (6 << 28) | (1 << 31)
        return a, b, word, src_art.build(10, {10: (a, word), 12: (b, 0)}, count=4, numtiles=999)

    def test_layout_and_column_major_pixels(self):
        a, b, word, data = self.make()
        art = src_art.parse(data)
        self.assertEqual((art.start, art.end, art.pixel_bytes), (10, 13, 10))
        self.assertEqual([s is None for s in art.slots], [False, True, False, True])
        self.assertEqual(len(data), 16 + 8 * 4 + 10)
        # on disk tile 10 is 3 columns of 2: 0,3, 1,4, 2,5
        self.assertEqual(data[16 + 32:16 + 32 + 6], bytes([0, 3, 1, 4, 2, 5]))
        self.assertTrue(np.array_equal(art.slots[0].pixels, a))
        self.assertTrue(np.array_equal(art.slots[2].pixels, b))

    def test_picanm_fields(self):
        _, _, word, data = self.make()
        p = src_art.parse(data).slots[0].anim
        self.assertEqual((p.num, p.type, p.xofs, p.yofs, p.speed, p.view, p.reg, p.raw),
                         (3, src_art.ANIM_FORWARD, -5, 7, 4, 6, 1, word))

    def test_unexplained_bytes_fail(self):
        data = self.make()[3]
        for bad in (data + b"\0", data[:-1], b"\2" + data[1:]):
            with self.assertRaises(SourceError):
                src_art.parse(bad)

    def test_later_file_replaces_its_whole_range(self):
        one = np.ones((1, 1), np.uint8)
        first = src_art.parse(src_art.build(0, {0: (one, 0), 1: (one, 0), 2: (one, 0)}, count=4))
        second = src_art.parse(src_art.build(2, {3: (one * 9, 0)}, count=2))
        tiles = src_art.TileSet([first, second])
        self.assertEqual(sorted(tiles.tiles), [0, 1, 3])     # 2 was in the replaced range and is now absent
        self.assertEqual((len(tiles), tiles.pixels, int(tiles.get(3).pixels[0, 0])), (3, 3, 9))
        self.assertEqual(src_art.file_number("TILES017.ART"), 17)
        with self.assertRaises(SourceError):
            src_art.file_number("tiles17.art")


class PaletteTest(unittest.TestCase):
    def test_shapes_and_black_255(self):
        raw = bytes(range(256)) * 3
        pal = src_pal.palette(raw)
        self.assertEqual(pal.shape, (256, 3))
        self.assertEqual(tuple(pal[1]), (3, 4, 5))
        self.assertEqual(tuple(src_pal.display_palette(pal)[255]), (0, 0, 0))
        self.assertEqual(src_pal.shade_table(bytes(64 * 256)).shape, (64, 256))
        for bad in (raw[:-1], raw + b"\0"):
            with self.assertRaises(SourceError):
                src_pal.palette(bad)
        with self.assertRaises(SourceError):
            src_pal.shade_table(bytes(63 * 256))

    def test_translucency_diagonal(self):
        table = np.zeros((256, 256), np.uint8)
        table[np.arange(256), np.arange(256)] = np.arange(256)
        self.assertEqual(src_pal.translucency(table.tobytes()).shape, (256, 256))
        table[7, 7] = 8
        with self.assertRaises(SourceError):
            src_pal.translucency(table.tobytes())


class TablesTest(unittest.TestCase):
    def test_sections_and_formula_checks(self):
        data = src_tables.build()
        t = src_tables.parse(data)
        self.assertEqual((int(t.sine[512]), int(t.sine[1536]), int(t.sine[1]), t.sine_crc), (16384, -16384, 50, 0xEE1E7ABA))
        self.assertEqual((t.atan.shape, t.font.shape, t.brightness.shape), ((640,), (128, 8), (16, 64)))
        wrong = bytearray(data)
        wrong[2] ^= 1
        for bad in (bytes(wrong), data + b"\0", data[:-1]):
            with self.assertRaises(SourceError):
                src_tables.parse(bad)


class KvxTest(unittest.TestCase):
    def grid(self):
        v = np.full((3, 2, 6), src_kvx.EMPTY, np.int16)
        v[0, 0, 0:2] = (5, 6)
        v[0, 0, 4:6] = (7, 8)       # two slabs in one column
        v[2, 1, 3] = 200
        return v

    def test_slabs_mips_palette(self):
        pal = bytes([i % 64 for i in range(768)])
        model = src_kvx.parse(src_kvx.build(self.grid(), pal))
        m0 = model.mips[0]
        self.assertEqual((m0.size, m0.count, m0.slabs, m0.touching, m0.pivot), ((3, 2, 6), 5, 3, 0, (384, 256, 768)))
        self.assertTrue(np.array_equal(m0.voxels, self.grid()))
        self.assertEqual([m.size for m in model.mips], [(3, 2, 6), (2, 1, 3), (1, 1, 2), (1, 1, 1), (1, 1, 1)])
        self.assertEqual(int(m0.cull[2, 1, 3]), 0x3F)
        self.assertEqual(model.palette.shape, (256, 3))

    def test_every_byte_is_checked(self):
        data = src_kvx.build(self.grid())
        with self.assertRaises(SourceError):
            src_kvx.parse(data + b"\0")
        with self.assertRaises(SourceError):
            src_kvx.parse(data[:-1])
        bad = bytearray(data)
        slab = 4 + 24 + 4 * 4 + 2 * 3 * 3          # first slab header of mip 0
        self.assertEqual(bytes(bad[slab:slab + 3]), bytes([0, 2, 0x3F]))
        bad[slab + 1] = 7                           # zleng runs outside the grid
        with self.assertRaises(SourceError):
            src_kvx.parse(bytes(bad))
        bad = bytearray(data)
        bad[slab + 2] = 0x40                        # cullinfo bit 6
        with self.assertRaises(SourceError):
            src_kvx.parse(bytes(bad))
        with self.assertRaises(SourceError):
            src_kvx.parse(src_kvx.build(self.grid(), bytes([64]) * 768))


if __name__ == "__main__":
    unittest.main()
