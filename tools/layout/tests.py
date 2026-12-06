#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""tools/layout checks on synthetic inputs (part of `make unit`):
`layout.py lists` refuses a pack without static lists (the anneal's packs,
hotld.sh and trace.sh) and accepts one with them; `m64weights.py` turns
PC samples and modelled misses into the anneal's per-section weights."""
import pathlib
import subprocess
import sys
import tempfile
import unittest
sys.dont_write_bytecode = True
HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import layout  # noqa: E402
import m64weights  # noqa: E402


def pack(path, idents):
    path.write_bytes(layout.restab.build([(i, b"section %d" % i) for i in idents])[1])
    return path


class Lists(unittest.TestCase):
    def run_lists(self, *paths):
        return subprocess.run([sys.executable, str(HERE / "layout.py"), "lists", *map(str, paths)],
                              capture_output=True, text=True)

    def test_refuses_pack_without_lists(self):
        with tempfile.TemporaryDirectory() as d:
            bare = pack(pathlib.Path(d) / "bare.pack", [1, 3, 256, 257])
            r = self.run_lists(bare)
            self.assertEqual(r.returncode, 1)
            self.assertIn("bare.pack has no static lists", r.stderr)

    def test_accepts_pack_with_lists(self):
        with tempfile.TemporaryDirectory() as d:
            good = pack(pathlib.Path(d) / "good.pack", [1, 3, 256, 257, 0x4000])
            self.assertEqual(self.run_lists(good).returncode, 0)

    def test_names_only_the_bad_one(self):
        with tempfile.TemporaryDirectory() as d:
            good = pack(pathlib.Path(d) / "good.pack", [1, 0x4002])
            bare = pack(pathlib.Path(d) / "bare.pack", [1, 0x3fff, 0x4100])
            r = self.run_lists(good, bare)
            self.assertEqual(r.returncode, 1)
            self.assertIn("bare.pack", r.stderr)
            self.assertNotIn("good.pack", r.stderr)


class Weights(unittest.TestCase):
    def test_weights(self):
        # stall (ms a frame) and modelled misses (a frame) per section: the
        # mean cost of a modelled miss is 1 ms / 100 misses; a's misses cost
        # twice that, b's half, c's 8x (held at 4), d has too few samples
        stall = {"a": 2.0, "b": 0.5, "c": 8.0, "d": 0.001}
        misses = {"a": 100.0, "b": 100.0, "c": 100.0, "d": 1.0, "e": 50.0}
        w = m64weights.weights(stall, misses, mean=0.01)
        self.assertAlmostEqual(w["a"], 2.0)
        self.assertAlmostEqual(w["b"], 0.5)
        self.assertEqual(w["c"], m64weights.HIGH)
        self.assertNotIn("d", w)
        self.assertNotIn("e", w)


if __name__ == "__main__":
    unittest.main()
