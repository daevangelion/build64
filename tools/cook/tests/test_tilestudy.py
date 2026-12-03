# SPDX-License-Identifier: MIT
"""The tile study end to end on a synthetic extract written to a temporary
directory: front end, both tile sets, report, contact sheets, sound table."""
import contextlib
import io
import json
import os
from pathlib import Path
import tempfile
import unittest

import numpy as np

from tools.cook import sndsize, src_art, tilestudy
from tools.cook.blood import rff, snd
from tools.cook.blood.source import Extract
from tools.cook.strict import SourceError


def write_extract(root):
    rng = np.random.default_rng(11)
    pal = np.zeros((256, 3), np.uint8)
    pal[:128] = (np.arange(128) * 2)[:, None]                  # greys
    pal[128:] = rng.integers(0, 256, (128, 3))
    identity = np.tile(np.arange(256, dtype=np.uint8), (64, 1))
    swap = identity.copy()
    swap[:, 128:] = identity[:, 128:][:, ::-1]
    trans = np.zeros((256, 256), np.uint8)
    trans[np.arange(256), np.arange(256)] = np.arange(256)
    lock = rff.FLAG_LOCK | rff.FLAG_CRYPT
    entries = [("PLU", "NORMAL", 0, lock, identity.tobytes()), ("PLU", "OTHER", 1, lock, swap.tobytes())]
    entries += [("PAL", name, i, lock, pal.tobytes()) for i, name in enumerate(("BLOOD", "WATER", "BEAST", "SEWER", "INVULN1"))]
    entries += [("FLU", "FOG", None, lock, bytes(65536)), ("TLU", "TRANS", None, lock, trans.tobytes()),
                ("DAT", "GAMMA", None, lock, np.tile(np.arange(256, dtype=np.uint8), 16).tobytes())]
    (root / "BLOOD.RFF").write_bytes(rff.build(entries))
    grey = rng.integers(0, 128, (20, 12)).astype(np.uint8)       # opaque, one hue
    sprite = rng.integers(128, 255, (40, 64)).astype(np.uint8)   # many colours, holes; two CI8 pieces
    sprite[rng.random((40, 64)) < 0.4] = 255
    empty = np.full((3, 3), 255, np.uint8)
    (root / "tiles000.art").write_bytes(src_art.build(0, {0: (grey, 0), 1: (sprite, 0), 3: (empty, 0)}, count=8))
    (root / "TILES001.ART").write_bytes(src_art.build(8, {8: (grey[:5], 0), 9: (sprite, 0)}, count=8))
    (root / "cryptic").mkdir()
    (root / "cryptic" / "tiles001.ART").write_bytes(src_art.build(8, {8: (grey[:5], 0), 9: (sprite.T.copy(), 0)}, count=8))
    (root / "sounds.rff").write_bytes(rff.build([
        ("RAW", "LOW", None, rff.FLAG_CRYPT, bytes([128]) * 1000), ("RAW", "HIGH", None, rff.FLAG_CRYPT, bytes([128]) * 400),
        ("RAW", "UNUSED", None, rff.FLAG_CRYPT, bytes([128]) * 50),
        ("SFX", "A", 1, 0, snd.build_sfx(80, 65536, 0, 1, -1, "low")),
        ("SFX", "B", 2, 0, snd.build_sfx(80, 65536, 0, 5, -1, "high")),
        ("SFX", "C", 3, 0, snd.build_sfx(80, 65536, 0, 5, -1, "low")),
        ("WAV", "LOGO", 300, rff.FLAG_CRYPT, snd.build_wav(11025, bytes([128]) * 33)),
    ]))


class StudyTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scratch = tempfile.TemporaryDirectory(prefix="tilestudy-", dir=os.environ.get("TMPDIR"))
        cls.root = Path(cls.scratch.name) / "extract"
        cls.root.mkdir()
        write_extract(cls.root)

    @classmethod
    def tearDownClass(cls):
        cls.scratch.cleanup()

    def test_front_end(self):
        x = Extract(self.root)
        self.assertEqual(x.art_names("blood"), ["tiles000.art", "tiles001.art"])
        self.assertEqual(x.art_names("cryptic"), ["tiles000.art", "cryptic/tiles001.art"])
        self.assertEqual((len(x.tileset("blood")), len(x.tileset("cryptic"))), (5, 5))
        self.assertEqual(x.tileset("cryptic").get(9).pixels.shape, (64, 40))
        c = x.colours()
        self.assertEqual((sorted(c.lookups), tuple(c.base[255])), ([0, 1], (0, 0, 0)))
        self.assertTrue(np.array_equal(c.shade0(1)[128:255], c.base[129:][::-1]))
        self.assertEqual([(name, t.num) for name, t in tilestudy.tile_jobs(x)],
                         [("blood", 0), ("blood", 1), ("blood", 3), ("blood", 8), ("blood", 9), ("cryptic", 9)])
        with self.assertRaises(SourceError):
            x.file("missing.dat")

    def run_study(self, name, *more):
        out = Path(self.scratch.name) / name
        with contextlib.redirect_stdout(io.StringIO()) as text:
            # one job = in-process: a spawned pool would re-run the unittest entry point
            code = tilestudy.main(["--root", str(self.root), "--out", str(out), "--jobs", "1",
                                   "--limits", "3,5/3", "--recommend", "3", "--pieces", "1", *more])
        self.assertEqual(code, 0)
        return out, text.getvalue()

    def test_study_is_deterministic_and_complete(self):
        out, text = self.run_study("a", "--sheets", "3", "--design", "global")
        again, text2 = self.run_study("b", "--sheets", "3", "--design", "global")
        self.assertEqual((out / "study.json").read_bytes(), (again / "study.json").read_bytes())
        self.assertEqual(text.replace(str(out), ""), text2.replace(str(again), ""))
        records = json.loads((out / "study.json").read_text())
        self.assertEqual(len(records), 6)
        by = {(r["set"], r["num"]): r for r in records}
        self.assertEqual(by["blood", 3]["fits"], [])                       # no opaque texel
        self.assertEqual({(f["fmt"], f["variant"]) for f in by["blood", 0]["fits"]}, {
            ("I4", "ramp2"), ("I4", "ramp1"), ("I8", "ramp2"), ("I8", "ramp1"), ("CI4", "kmeans"), ("CI4", "index"),
            ("CI8", "palette"), ("CI8", "raw")})
        self.assertEqual({f["fmt"] for f in by["blood", 1]["fits"]}, {"IA4", "IA8", "CI4", "CI8"})
        self.assertEqual(sorted(by["blood", 1]["pairs"]), ["1"])
        self.assertEqual(len(by["blood", 1]["fits"][0]["stats"]), 2)       # base palette and the one PLU
        self.assertEqual(by["blood", 1]["bbox"][2:], [64, 40])
        for design, variants in (("own", ["ramp1", "palette", None, "ramp1", "palette", "palette"]),
                                 ("global", ["ramp1", "raw", None, "ramp1", "raw", "raw"]),
                                 ("store", ["index", "raw", None, "index", "raw", "raw"])):
            chosen = tilestudy.split(records, tilestudy.Limit("3"), tilestudy.DESIGNS[design])
            self.assertEqual([f.variant if f else None for f in chosen], variants)
        for needle in ("6 tiles (5 Blood set + 1 Cryptic Passage", "=== own: error limit 5/3",
                       "=== global: error limit 3", "--- trade-off, global ---",
                       "--- TMEM pieces, choice at limit 3", "downscale candidates", "I4-worst-1.png"):
            self.assertIn(needle, text)
        self.assertTrue((out / "sheets-global-limit-3" / "CI8-worst-1.png").stat().st_size > 500)
        self.assertTrue((out / "downscale-over-1.csv").read_text().count("\n") >= 2)
        # the store design (no ramps) reuses the saved fits and writes its own sheets
        with contextlib.redirect_stdout(io.StringIO()) as text3:
            tilestudy.main(["--root", str(self.root), "--out", str(out), "--reuse", "--limits", "3", "--recommend", "3",
                            "--sheets", "3"])
        self.assertIn(text.splitlines()[0], text3.getvalue())             # same results digest
        self.assertTrue((out / "sheets-store-limit-3" / "CI4-worst-1.png").exists())
        self.assertFalse((out / "sheets-store-limit-3" / "I4-worst-1.png").exists())

    def test_output_inside_the_repository_is_refused(self):
        with self.assertRaises(SystemExit):
            tilestudy.main(["--root", str(self.root), "--out", str(Path(tilestudy.__file__).parent / "out")])
        self.assertFalse((Path(tilestudy.__file__).parent / "out").exists())

    def test_sound_table(self):
        rows = {r[0]: r for r in sndsize.rows(Extract(self.root))}
        self.assertEqual(rows["11025 Hz"][1:4], (1, 1000, 1000 / 11025))   # LOW: used at both rates, kept at the lower
        self.assertEqual(rows["22050 Hz"][1:3], (1, 400))
        self.assertEqual(rows["22050 Hz stored at 11025"][2], 200)
        self.assertEqual(rows["unreferenced RAW (dropped)"][1:3], (1, 50))
        self.assertEqual(rows["WAV (LOGO, GT)"][1:3], (1, 33))
        self.assertEqual((sndsize.pcm8(1000), sndsize.vadpcm(1000, 4), sndsize.vadpcm(1000, 2)),
                         (1024, 16 + 128 + 63 * 9 + 9, 16 + 128 + 63 * 5 + 5))


if __name__ == "__main__":
    unittest.main()
