# SPDX-License-Identifier: MIT
"""Blood front-end readers against synthetic inputs made here."""
import struct
import unittest

import numpy as np

from tools.cook.blood import gui, ini, rff, snd, tables
from tools.cook.strict import SourceError


class RffTest(unittest.TestCase):
    def archive(self, **kw):
        long = bytes(range(256)) * 2 + b"tail"
        return long, rff.build([
            ("TXT", "COPYRITE", None, 0, b"notice\r\n"),
            ("MAP", "E1M1", None, rff.FLAG_CRYPT, b"BLM\x1a" + bytes(40)),
            ("SEQ", "SAME", 7, rff.FLAG_CRYPT | rff.FLAG_LOAD, long),
            ("SEQ", "SAME", 9, rff.FLAG_CRYPT | rff.FLAG_LOAD, b"SEQ\x1a"),
            ("RAW", "ABCDEFGH", None, rff.FLAG_CRYPT, b"\x80" * 5),
        ], **kw)

    def test_cipher_vector_and_long_input(self):
        self.assertEqual(rff.crypt(bytes.fromhex("424c4c1b"), 0), b"BLM\x1a")
        data = bytes(range(256)) * 300                      # longer than the 65,536 key counter
        coded = rff.crypt(data, 0xFFFE)
        self.assertEqual(coded[:4], bytes([0 ^ 0xFF, 1 ^ 0xFF, 2 ^ 0, 3 ^ 0]))
        self.assertEqual(coded[65536:65539], bytes([0 ^ 0xFF, 1 ^ 0xFF, 2 ^ 0]))   # counter back at 0xFFFE
        self.assertEqual(coded[511 + 2], data[511 + 2] ^ 0xFF)                      # key byte period is 512
        self.assertEqual(rff.crypt(coded, 0xFFFE), data)

    def test_directory_lookup_and_bodies(self):
        long, data = self.archive()
        a = rff.Rff(data, "T")
        self.assertEqual((a.version, len(a.entries), a.gaps), (0x0301, 5, []))
        self.assertEqual([e.type for e in a.entries], ["TXT", "MAP", "SEQ", "SEQ", "RAW"])
        self.assertEqual(a.get_name("map", "e1m1")[:4], b"BLM\x1a")
        stored = a.raw(a.entries[1].offset, 4)
        self.assertEqual(stored, bytes.fromhex("424c4c1b"))    # encrypted on disk
        self.assertEqual(a.get_id("SEQ", 7), long)              # only the first 256 bytes are encrypted
        self.assertEqual(a.raw(a.entries[2].offset + 256, 4), long[256:260])
        self.assertEqual(a.find_name("RAW", "abcdefgh").name, "ABCDEFGH")   # 8 characters, no terminator
        self.assertIsNone(a.find_name("MAP", "E9M9"))
        self.assertIsNone(a.find_id("SEQ", 8))
        with self.assertRaisesRegex(SourceError, "look it up by id"):
            a.find_name("SEQ", "SAME")
        with self.assertRaises(SourceError):
            a.get_id("SEQ", 8)
        self.assertEqual(len(a.of_type("SEQ")), 2)

    def test_clear_directory_version_2(self):
        a = rff.Rff(self.archive(version=0x0200)[1])
        self.assertEqual((a.version, a.entries[4].name), (0x0200, "ABCDEFGH"))

    def test_unexplained_input_fails(self):
        data = self.archive()[1]
        count = struct.unpack_from("<I", data, 12)[0]
        for bad in (b"RFG" + data[3:],                                     # signature
                    data[:4] + b"\x01\x04" + data[6:],                     # major version 4
                    data + bytes(48),                                      # directory is not the tail
                    data[:12] + struct.pack("<I", count - 1) + data[16:]):
            with self.assertRaises(SourceError):
                rff.Rff(bad)

    def test_gaps_are_reported_and_overlaps_fail(self):
        body = b"x" * 10
        data = rff.build([("RAW", "A", None, 0, body), ("RAW", "B", None, 0, body)])
        dir_offset = 32 + 20
        key = (dir_offset * 2) & 0xFFFF
        directory = bytearray(rff.crypt(data[dir_offset:], key))

        def moved(offset, size):
            d = bytearray(directory)
            struct.pack_into("<II", d, 48 + 16, offset, size)
            return data[:dir_offset] + rff.crypt(bytes(d), key)

        self.assertEqual(rff.Rff(moved(46, 6)).gaps, [(42, 4)])
        with self.assertRaisesRegex(SourceError, "overlap"):
            rff.Rff(moved(40, 10))
        with self.assertRaises(SourceError):
            rff.Rff(moved(46, 7))                # past the body region
        d = bytearray(directory)
        d[3] = 1                                  # reserved byte
        with self.assertRaises(SourceError):
            rff.Rff(data[:dir_offset] + rff.crypt(bytes(d), key))
        d = bytearray(directory)
        d[32] = rff.FLAG_EXTERNAL                 # a run-time-only flag
        with self.assertRaises(SourceError):
            rff.Rff(data[:dir_offset] + rff.crypt(bytes(d), key))


class SoundTest(unittest.TestCase):
    def test_sfx_record(self):
        data = snd.build_sfx(80, 65536, 4096, 5, -1, "beastd~1")
        s = snd.parse_sfx(data)
        self.assertEqual(len(data), 29)
        self.assertEqual((s.rel_vol, s.pitch, s.pitch_range, s.format, s.loop_start, s.raw_name, s.rate, s.hz),
                         (80, 65536, 4096, 5, -1, "beastd~1", 22050, 22050))
        self.assertEqual(snd.parse_sfx(snd.build_sfx(1, 32768, 0, 1, 0, "")).hz, 5512)
        self.assertEqual([snd.rate_of(f) for f in (0, 4, 5, 8, 9, 12, 13, -1)],
                         [11025, 11025, 22050, 22050, 44100, 44100, 11025, 11025])
        for bad in (data + b"x", data[:-1], data[:20], data[:22] + b"\0" + data[23:], data[:20] + b"UPPER\0"):
            with self.assertRaises(SourceError):
                snd.parse_sfx(bad)

    def test_effects_resolve_by_raw_name_and_explain_gaps(self):
        orphan = snd.build_sfx(10, 65536, 0, 1, -1, "gone")
        blob = rff.build([
            ("RAW", "BOOM", None, rff.FLAG_CRYPT, bytes([128]) * 1000),
            ("RAW", "IDLE", None, rff.FLAG_CRYPT, bytes([128]) * 10),
            ("SFX", "LABEL", 3, 0, snd.build_sfx(80, 65536, 0, 1, -1, "boom")),
            ("SFX", "LABEL", 4, 0, snd.build_sfx(80, 65536, 0, 5, 0, "boom")),
            ("SFX", "NONE", 9, 0, snd.build_sfx(80, 65536, 0, 1, -1, "missing")),
            ("TXT", "PAD", None, 0, orphan),
        ])
        # drop the last directory entry: its body becomes an unlisted record
        archive = rff.Rff(blob)
        live = [(e.type, e.name, e.id if e.has_id else None, e.flags, archive.body(e)) for e in archive.entries[:-1]]
        rebuilt = rff.build(live)
        dir_offset = len(rebuilt) - 48 * len(live)
        directory = rff.crypt(rebuilt[dir_offset:], (dir_offset * 2) & 0xFFFF)
        new_offset = dir_offset + len(orphan)
        data = (rebuilt[:8] + struct.pack("<I", new_offset) + rebuilt[12:dir_offset] + orphan
                + rff.crypt(directory, (new_offset * 2) & 0xFFFF))
        fx = snd.load_effects(rff.Rff(data, "S"))
        self.assertEqual((sorted(fx.effects), fx.dangling, [e.name for e in fx.unreferenced]), ([3, 4, 9], (9,), ["IDLE"]))
        self.assertEqual([s.raw_name for s in fx.orphans], ["gone"])
        self.assertEqual(fx.samples(), {("BOOM", 11025): [3], ("BOOM", 22050): [4]})
        self.assertEqual(fx.effects[4].sfx.loop_start, 0)

    def test_wav_mid_tmb(self):
        w = snd.parse_wav(snd.build_wav(11025, bytes([128, 130, 126])))
        self.assertEqual((w.rate, w.samples), (11025, bytes([128, 130, 126])))
        m = snd.parse_mid(snd.build_mid([b"\0\xff\x2f\0", b"abc"]))
        self.assertEqual((m.format, m.tracks, m.division, m.track_bytes), (1, 2, 480, (4, 3)))
        self.assertEqual(len(snd.parse_tmb(bytes(3328))), 256)
        for call, bad in ((snd.parse_wav, snd.build_wav(11025, b"ab") + b"\0"),
                          (snd.parse_mid, snd.build_mid([b"x"]) + b"\0"),
                          (snd.parse_mid, snd.build_mid([b"x"])[:-1]),
                          (snd.parse_tmb, bytes(3327))):
            with self.assertRaises(SourceError):
                call(bad)


INI = b"""; comment\r
[Install]\r
SourceDir = :.\r
\r
[Episode1]\r
\tTitle = First ; not a comment = still value\r
Map1 = e1m1\r
Map2=E1M2\r
Map4 = skipped\r
CutWavA = 12\r
CutWavB = movie\\x.wav\r
CutSceneALevel = 2\r
# another comment\r
[e1m1]\r
Title = One\r
Track = 0x3\r
Song = tune\r
EndingA = 2\r
Message1 =\r
Message3 = third\r
Authors = ignored misspelling\r
[E1M2]\r
track = 010\r
[Episode3]\r
Map1 = e1m1\r
"""


class IniTest(unittest.TestCase):
    def test_strtol(self):
        self.assertEqual([ini.strtol0(t) for t in ("12", " -7x", "0x1F", "010", "abc", "", "+3", "0", "09")],
                         [12, -7, 31, 8, 0, 0, 3, 0, 0])

    def test_syntax_and_tables(self):
        doc = ini.Ini(INI, "t")
        c = doc.counts
        self.assertEqual((c["lines"], c["comments"], c["sections"], c["keys"], c["empty"], c["bare"]), (25, 2, 5, 17, 1, 0))
        self.assertEqual(doc.get("EPISODE1", "title"), "First ; not a comment = still value")
        episodes, unused = ini.game_table(doc)
        self.assertEqual((len(episodes), unused), (1, ("Episode3",)))   # Episode2 is missing: reading stops
        e = episodes[0]
        self.assertEqual((e.cut_wav_a, e.cut_wav_b, e.cutscene_a_level, e.bloodbath_only), (12, "movie\\x.wav", 1, False))
        self.assertEqual([lv.name for lv in e.levels], ["e1m1", "E1M2"])  # Map3 is missing: Map4 is never read
        a, b = e.levels
        self.assertEqual((a.title, a.track, a.song, a.ending_a, a.ending_b, a.author, a.messages),
                         ("One", 3, "tune", 2, -1, "", {1: "", 3: "third"}))
        self.assertEqual((b.title, b.track, b.song), ("E1M2", 8, ""))

    def test_failures(self):
        with self.assertRaisesRegex(SourceError, r"Section \[nowhere\] expected"):
            ini.game_table(ini.Ini(b"[Episode1]\r\nMap1 = nowhere\r\n"))
        with self.assertRaisesRegex(SourceError, "does not explain"):
            ini.game_table(ini.Ini(b"[Episode1]\r\nMap1 = m\r\n[m]\r\nSurprise = 1\r\n"))
        with self.assertRaises(SourceError):
            ini.Ini(b"key = before any section\r\n")
        with self.assertRaises(SourceError):
            ini.Ini(b"[a]\r\nk = \xff\r\n")


class BloodTablesTest(unittest.TestCase):
    def test_sizes_and_ranges(self):
        self.assertEqual(tables.surface(bytes([14]) * 4096).shape, (4096,))
        self.assertEqual(int(tables.voxel_map(struct.pack("<h", -1) * 4096)[0]), -1)
        lens = np.full(6400, -1, "<i4")
        lens[80 * 3 + 5] = 128 * 7 + 9           # destination column 3, row 5 <- source column 7, row 9
        self.assertEqual(int(tables.lens(lens.tobytes())[5][3]), 128 * 7 + 9)
        g = np.tile(np.arange(256, dtype=np.uint8), 16)
        self.assertEqual(tables.gamma(g.tobytes()).shape, (16, 256))
        import math
        cos = np.array([math.trunc((1 << 30) * math.cos(2 * math.pi * i / 2048)) for i in range(512)], "<i4")
        self.assertEqual(int(tables.cosine(cos.tobytes())[0]), 1 << 30)
        cos[5] += 1
        for call, bad in ((tables.surface, bytes([15]) * 4096), (tables.surface, bytes(4095)),
                          (tables.voxel_map, struct.pack("<h", -2) * 4096), (tables.cosine, cos.tobytes()),
                          (tables.lens, np.full(6400, 128 * 128, "<i4").tobytes()),
                          (tables.gamma, bytes(4096))):
            with self.assertRaises(SourceError):
                call(bad)


class GuiTest(unittest.TestCase):
    def test_qbm(self):
        data = struct.pack("<BBHHHHH", 1, 255, 3, 2, 3, 0, 0) + bytes([1, 2, 3, 4, 5, 6]) + b"\x4a"
        b = gui.parse_qbm(data)
        self.assertEqual((b.pixels.tolist(), b.transparent, b.unknown), ([[1, 2, 3], [4, 5, 6]], 255, (0, 0, 0x4A)))
        with self.assertRaises(SourceError):
            gui.parse_qbm(data + b"\0")

    def test_qfn(self):
        # glyph 65: 2 columns x 9 rows -> 2 bytes per column; column 0 has rows 0 and 8 set, column 1 row 1
        pixels = bytes([0x01, 0x01, 0x02, 0x00])
        records = bytearray(256 * 8)
        struct.pack_into("<IBBBb", records, 65 * 8, 0, 2, 9, 2, -6)
        head = bytearray(32)
        head[:6] = b"FNT\x1a\x00\x01"
        struct.pack_into("<H", head, 8, len(pixels))
        head[0x0F] = 6
        head[0x10:0x14] = b"\xff\x01\x08\x09"
        data = bytes(head) + bytes(records) + pixels
        f = gui.parse_qfn(data)
        bits, advance, top = f.glyphs[65]
        self.assertEqual((f.baseline, bits.shape, advance, top), (6, (9, 2), 2, -6))
        self.assertEqual(bits[:, 0].tolist(), [1, 0, 0, 0, 0, 0, 0, 0, 1])
        self.assertEqual(bits[:, 1].tolist(), [0, 1, 0, 0, 0, 0, 0, 0, 0])
        for bad in (data + b"\0", data[:-1]):
            with self.assertRaises(SourceError):
                gui.parse_qfn(bad)


if __name__ == "__main__":
    unittest.main()
