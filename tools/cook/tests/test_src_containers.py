# SPDX-License-Identifier: MIT
"""Generic readers of the second Build game's containers (GRP, layered
files, VOC, ANM, plain MAP v7, PALETTE.DAT) and the cutscene coder, against
synthetic inputs made here."""
import struct
import tempfile
import pathlib
import types
import unittest

import numpy as np

from tools.cook import build_map, n64_cuts, n64_map, src_anm, src_grp, src_pal, src_voc
from tools.cook.strict import SourceError


def grp_bytes(rows):
    """A GRP file written out by hand: signature, count, rows, bodies."""
    out = b"KenSilverman" + struct.pack("<I", len(rows))
    for name, body in rows:
        out += name.ljust(12, b"\0") + struct.pack("<I", len(body))
    return out + b"".join(body for _, body in rows)


class GrpTest(unittest.TestCase):
    def test_entries_back_to_back(self):
        g = src_grp.Grp(grp_bytes([(b"A.MAP", b"xyz"), (b"TWELVECHARS1", b""), (b"b.voc", b"12")]))
        self.assertEqual(g.names(), ["A.MAP", "TWELVECHARS1", "B.VOC"])
        self.assertEqual(g.entries["B.VOC"].offset, 16 + 48 + 3)
        self.assertEqual((g.file("a.map"), g.file("TwelveChars1"), g.file("B.VOC")), (b"xyz", b"", b"12"))
        self.assertEqual(src_grp.build({"A.MAP": b"xyz", "TWELVECHARS1": b"", "B.VOC": b"12"}),
                         grp_bytes([(b"A.MAP", b"xyz"), (b"TWELVECHARS1", b""), (b"B.VOC", b"12")]))

    def test_refuses_what_the_format_does_not_explain(self):
        good = grp_bytes([(b"A", b"xyz")])
        for bad, why in ((b"KenSilverwoman" + good[12:], "not a GRP"), (good + b"!", "end at"),
                         (good[:-1], "past the end"), (grp_bytes([(b"A", b"1"), (b"a", b"2")]), "repeated"),
                         (good[:16] + b"A B" + good[19:], "bad name")):
            with self.assertRaisesRegex(SourceError, why):
                src_grp.Grp(bad)

    def test_layers_later_replaces_whole(self):
        with tempfile.TemporaryDirectory() as d:
            (pathlib.Path(d) / "a.map").write_bytes(b"addon")
            (pathlib.Path(d) / "NEW.VOC").write_bytes(b"new")
            base = src_grp.Grp(grp_bytes([(b"A.MAP", b"base"), (b"B.MAP", b"b")]), "base.grp")
            layers = src_grp.Layers([base, src_grp.Directory(d)])
            self.assertEqual(layers.names(), ["A.MAP", "B.MAP", "NEW.VOC"])
            self.assertEqual((layers.file("A.MAP"), layers.file("b.map"), layers.file("new.voc")),
                             (b"addon", b"b", b"new"))
            self.assertEqual((layers.source("A.MAP"), layers.source("B.MAP")), (d, "base.grp"))
            self.assertFalse(layers.has("C.MAP"))
            with self.assertRaises(SourceError):
                layers.file("C.MAP")


def voc_head(version=0x010A):
    return b"Creative Voice File\x1a" + struct.pack("<HHH", 26, version, (~version + 0x1234) & 0xFFFF)


def block(kind, body):
    return bytes([kind]) + len(body).to_bytes(3, "little") + body


class VocTest(unittest.TestCase):
    def test_blocks_rate_and_repeats(self):
        data = (voc_head() + block(5, b"hi\0") + block(6, b"\x02\x00")
                + block(1, bytes([256 - 90, 0]) + bytes([128, 255, 0]))      # tc 166: 11,111 Hz
                + block(2, bytes([129])) + block(7, b"") + block(4, b"\x07\x00")
                + block(3, struct.pack("<H", 2) + bytes([256 - 90])) + b"\0" + b"X")
        v = src_voc.parse(data)
        self.assertEqual(v.rate, 11111)
        self.assertEqual(v.pcm.tolist(), [0, 127 << 8, -128 << 8, 1 << 8, 0, 0, 0])
        self.assertEqual((v.repeats, v.markers, v.text), (((0, 4, 2),), ((4, 7),), (b"hi",)))
        self.assertEqual((v.blocks, v.trailing), ((5, 6, 1, 2, 7, 4, 3, 0), 1))
        self.assertEqual(src_voc.build([(5, b"hi\0"), (6, b"\x02\x00")]), voc_head() + block(5, b"hi\0") + block(6, b"\x02\x00") + b"\0")

    def test_type9_extended_and_stereo(self):
        pcm16 = struct.pack("<4h", 1000, -1000, 300, 100)
        v = src_voc.parse(voc_head(0x0114) + block(9, struct.pack("<IBBH4x", 22050, 16, 2, 4) + pcm16) + b"\0")
        self.assertEqual((v.rate, v.pcm.tolist()), (22050, [0, 200]))
        # type 8: tc for 11,025 Hz stereo is 65536 - 256,000,000 / (2 * 11025)
        tc = 65536 - round(256_000_000 / (2 * 11025))
        v = src_voc.parse(voc_head() + block(8, struct.pack("<HBB", tc, 0, 1)) + block(1, bytes([0, 0, 138, 118]))
                          + b"\0")
        self.assertEqual((v.rate, v.pcm.tolist()), (11025, [0]))

    def test_refusals(self):
        for data, why in ((b"Creative Voice Filf\x1a" + voc_head()[20:] + b"\0", "not a VOC"),
                          (voc_head()[:24] + b"\0\0" + b"\0", "header check"),
                          (voc_head() + block(1, bytes([156, 0, 1])), "no terminator"),
                          (voc_head() + block(1, bytes([156, 1, 1])) + b"\0", "not PCM"),
                          (voc_head() + block(1, bytes([156, 0, 1])) + block(1, bytes([166, 0, 1])) + b"\0",
                           "rates"),
                          (voc_head() + block(6, b"\0\0") + block(1, bytes([156, 0, 1])) + b"\0", "without an end"),
                          (voc_head() + block(2, b"\1") + b"\0", "continuation before"),
                          (voc_head() + block(10, b"") + b"\0", "block type 10")):
            with self.assertRaisesRegex(SourceError, why):
                src_voc.parse(data)


class AnmTest(unittest.TestCase):
    def test_every_run_skip_dump_op(self):
        picture = np.full(40, 7, np.uint8)
        stream = bytes([3, 1, 2, 3,                 # dump 3
                        0, 4, 9,                    # run 4 of 9
                        0x80 | 2,                   # skip 2
                        0x80, 3, 0,                 # long skip 3
                        0x80, 5, 0xC0, 5,           # long run 5 of 5
                        0x80, 2, 0x80, 8, 9,        # long dump 2
                        0x80, 0, 0])                # stop
        used = src_anm.run_skip_dump(stream, picture)
        self.assertEqual(used, len(stream))
        self.assertEqual(picture.tolist()[:21], [1, 2, 3, 9, 9, 9, 9, 7, 7, 7, 7, 7, 5, 5, 5, 5, 5, 8, 9, 7, 7])
        for bad, why in ((bytes([2, 1]), "dump past"), (bytes([0, 50, 1, 0x80, 0, 0]), "draws past"),
                         (bytes([1, 1]), "without its stop")):
            with self.assertRaisesRegex(SourceError, why):
                src_anm.run_skip_dump(bad, np.zeros(40, np.uint8))

    def test_file_layout(self):
        pal = np.arange(768, dtype=np.uint32).reshape(256, 3) % 256
        f0 = np.arange(12, dtype=np.uint8)
        f1 = f0.copy()
        f1[5] = 200
        data = src_anm.build(4, 3, pal, [src_anm.encode_dump(f0), n64_cuts.encode(f0, f1), b""], rate=15,
                             last_delta=True)
        # palette stored blue, green, red, unused at 256
        self.assertEqual(data[256:260], bytes([2, 1, 0, 0]))
        self.assertEqual(len(data[:2816]), 2816)
        self.assertEqual(struct.unpack_from("<HHHH", data, 2816), (0, 3, len(data) - 2816 - 14, 0))
        a = src_anm.parse(data)
        self.assertEqual((a.width, a.height, a.rate, len(a.frames), a.loop_delta), (4, 3, 15, 2, True))
        self.assertTrue(np.array_equal(a.palette, pal.astype(np.uint8)))
        self.assertTrue(np.array_equal(a.frames[1].ravel(), f1))
        broken = bytearray(data)
        broken[2816 + 2] ^= 1                       # the page's record count differs from its table row
        with self.assertRaisesRegex(SourceError, "differs from its table row"):
            src_anm.parse(bytes(broken))


class CutsTest(unittest.TestCase):
    def test_encode_round_trips(self):
        rng = np.random.default_rng(5)
        prev = rng.integers(0, 4, 5000).astype(np.uint8)
        for _ in range(20):
            cur = prev.copy()
            for _ in range(rng.integers(0, 30)):
                a = int(rng.integers(0, 5000))
                b = min(5000, a + int(rng.integers(1, 1200)))
                cur[a:b] = rng.integers(0, 3) if rng.integers(0, 2) else rng.integers(0, 256, b - a)
            stream = n64_cuts.encode(prev, cur)
            out = prev.copy()
            self.assertEqual(src_anm.run_skip_dump(stream, out), len(stream))
            self.assertTrue(np.array_equal(out, cur))
            prev = cur
        self.assertEqual(n64_cuts.encode(prev, prev), b"\x80\x00\x00")

    def test_section_layout(self):
        pal = np.zeros((256, 3), np.uint8)
        f = np.zeros((4, 6), np.uint8)
        f[2, 2] = 9
        f[1, 3] = 8                                 # dropped by the decimation
        anim = src_anm.parse(src_anm.build(6, 4, pal, [src_anm.encode_dump(f.ravel())], rate=10))
        data, report = n64_cuts.section([("A", anim)], 2)
        magic, version, count, _ = struct.unpack_from(">4sIII", data)
        w, h, period, frames, at, size = struct.unpack_from(">HHHHII", data, 16)
        self.assertEqual((magic, version, count, w, h, period, frames, at), (b"B64V", 2, 1, 3, 2, 12, 1, 32))   # header, one row
        first, end = struct.unpack_from(">II", data, at + 512)
        out = np.zeros(6, np.uint8)
        src_anm.run_skip_dump(data[at + first:at + end], out)
        self.assertEqual(out.reshape(2, 3).tolist(), [[0, 0, 0], [0, 9, 0]])   # decimated: rows 0, 2; columns 0, 2, 4
        self.assertEqual(report["A"]["bytes"], size)
        # The game's own periods (duke-cook.md 7); a rate that is no whole period gives 0.
        data, _ = n64_cuts.section([("A", anim), ("B", anim)], 2, periods=[9, 18])
        self.assertEqual([struct.unpack_from(">H", data, 16 + 16 * k + 4)[0] for k in (0, 1)], [9, 18])
        odd = src_anm.parse(src_anm.build(6, 4, pal, [src_anm.encode_dump(f.ravel())], rate=7))
        data, _ = n64_cuts.section([("A", odd)])
        self.assertEqual(struct.unpack_from(">H", data, 20)[0], 0)
        with self.assertRaises(Exception):
            n64_cuts.section([("A", anim)], periods=[9, 10])


class PlainMapTest(unittest.TestCase):
    def square(self, x0=0):
        walls = [build_map.WALL.make(x=x0, y=0, point2=1, nextwall=-1, nextsector=-1),
                 build_map.WALL.make(x=x0 + 64, y=0, point2=2, nextwall=-1, nextsector=-1),
                 build_map.WALL.make(x=x0 + 64, y=64, point2=3, nextwall=-1, nextsector=-1),
                 build_map.WALL.make(x=x0, y=64, point2=0, nextwall=-1, nextsector=-1)]
        return [build_map.SECTOR.make(wallptr=0, wallnum=4)], walls, [build_map.SPRITE.make(x=5, sectnum=0)]

    def test_round_trip_and_layout(self):
        sectors, walls, sprites = self.square()
        data = build_map.write_plain((7, 1, 2, 3, 512, 0), sectors, walls, sprites)
        self.assertEqual(len(data), 20 + 2 + 40 + 2 + 4 * 32 + 2 + 44)
        self.assertEqual(struct.unpack_from("<iiiihhH", data), (7, 1, 2, 3, 512, 0, 1))
        m = build_map.read_plain(data)
        self.assertEqual((m.header.posx, m.header.ang, len(m.map.walls), m.map.sprites[0].x, m.breach),
                         (1, 512, 4, 5, None))
        for bad, why in ((data + b"\0", "unexplained"), (data[:-1], "run past"),
                         (b"\x06" + data[1:], "version 6")):
            with self.assertRaisesRegex(SourceError, why):
                build_map.read_plain(bad)

    def test_breach_returned_when_not_strict(self):
        sectors, walls, sprites = self.square()
        walls[3] = walls[3]._replace(point2=1)                # point2 repeats wall 0's
        data = build_map.write_plain((7, 0, 0, 0, 0, 0), sectors, walls, sprites)
        with self.assertRaisesRegex(SourceError, "already used"):
            build_map.read_plain(data)
        self.assertIn("already used", build_map.read_plain(data, strict=False).breach)

    def test_irregular_walls_survive_the_cook(self):
        """docs/specs/sw-data.md 4: a stray duplicate wall no point2 names and
        a nextwall whose end points are not the wall's reversed are cooked as
        stored."""
        W = build_map.WALL.make
        walls = [W(x=0, y=0, point2=1, nextwall=-1, nextsector=-1),
                 W(x=64, y=0, point2=2, nextwall=6, nextsector=1),       # its partner is wall 7, not 6
                 W(x=64, y=64, point2=3, nextwall=-1, nextsector=-1),
                 W(x=0, y=64, point2=0, nextwall=-1, nextsector=-1),
                 W(x=0, y=64, point2=0, nextwall=-1, nextsector=-1, picnum=9),   # stray copy of wall 3
                 W(x=64, y=0, point2=6, nextwall=-1, nextsector=-1),
                 W(x=128, y=0, point2=7, nextwall=-1, nextsector=-1),
                 W(x=128, y=64, point2=8, nextwall=-1, nextsector=-1),
                 W(x=64, y=64, point2=5, nextwall=1, nextsector=0)]
        walls[6] = walls[6]._replace(nextwall=1, nextsector=0)
        walls[7] = walls[7]._replace(nextwall=-1, nextsector=-1)
        sectors = [build_map.SECTOR.make(wallptr=0, wallnum=5), build_map.SECTOR.make(wallptr=5, wallnum=4)]
        sprites = [build_map.SPRITE.make(x=5, y=5, sectnum=0)]
        pm = build_map.read_plain(build_map.write_plain((7, 8, 8, 0, 0, 0), sectors, walls, sprites), strict=False)
        self.assertIsNotNone(pm.breach)
        self.assertIn(("unreferenced", 4), pm.map.wall_defects())
        self.assertIn(("nextwall end points", 1), pm.map.wall_defects())
        head = types.SimpleNamespace(visibility=512, parallaxtype=1, pskybits=0, posx=8, posy=8, posz=0, ang=0,
                                     cursectnum=0)
        m = types.SimpleNamespace(map=pm.map, header=head, sky=[0], label="t")
        core, sizes = n64_map.core(m, n64_map.Usage(), (), 0)
        at = struct.unpack_from(">8I", core, 4 + 11 * 4 + 5 * 4)[1]       # the walls' offset
        stored = [struct.unpack_from(">iihhhHhhbBBBBBhhh", core, at + 32 * i) for i in range(len(walls))]
        self.assertEqual(stored, [tuple(w) for w in walls])
        self.assertEqual(sizes["walls"], len(walls))


class PaletteDatTest(unittest.TestCase):
    def test_layout(self):
        pal = (np.arange(768) % 64).astype(np.uint8)
        shades = np.tile(np.arange(256, dtype=np.uint8), 32)
        trans = np.arange(65536, dtype=np.uint32).astype(np.uint8)
        data = pal.tobytes() + struct.pack("<H", 32) + shades.tobytes() + trans.tobytes()
        p, s, t = src_pal.palette_dat(data)
        self.assertEqual((p.shape, s.shape, t.shape, int(t[1, 2])), ((256, 3), (32, 256), (256, 256), 2))
        self.assertEqual(src_pal.widen6(np.array([0, 1, 32, 63], np.uint8)).tolist(), [0, 4, 130, 255])
        with self.assertRaisesRegex(SourceError, "bytes for 32 shades"):
            src_pal.palette_dat(data + b"\0")
        with self.assertRaisesRegex(SourceError, "not 6-bit"):
            src_pal.palette_dat(bytes([64]) + data[1:])


if __name__ == "__main__":
    unittest.main()
