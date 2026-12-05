# SPDX-License-Identifier: MIT
"""tools/cook/codefit.py's online rows (the custom maps' code-frame proof)
on a stand-in host that prints a unit table: the pages measured on the
cart ELF fit, and one planted page too many in `net` fails."""
import pathlib
import stat
import tempfile
import unittest

from tools.cook import codefit

PAGES = {"init": 2, "front": 4, "save": 3, "split": 2, "mapload": 6, "net": 15, "bake": 3, "mp": 1, "gstart": 7}


def fake_host(directory, pages, frames=32):
    path = pathlib.Path(directory) / "b64-host"
    lines = "".join(f"echo 'code: unit {u} pages={n}'\n" for u, n in pages.items())
    path.write_text(f"#!/bin/sh\n[ \"$1\" = --units ] || exit 1\n{lines}echo 'code: pool frames={frames}'\n")
    path.chmod(path.stat().st_mode | stat.S_IXUSR)
    return path


class OnlineRows(unittest.TestCase):
    def test_fit(self):
        with tempfile.TemporaryDirectory() as d:
            rows = codefit.online_rows(fake_host(d, PAGES))
        self.assertEqual([(r["mode"], r["need"], r["ok"]) for r in rows],
                         [("online start", 27, True), ("online join decode", 26, True), ("online menu", 23, True)])

    def test_planted_overflow(self):
        with tempfile.TemporaryDirectory() as d:
            rows = codefit.online_rows(fake_host(d, dict(PAGES, net=21)))
        self.assertEqual([(r["mode"], r["need"], r["ok"]) for r in rows],
                         [("online start", 33, False), ("online join decode", 32, True), ("online menu", 29, True)])

    def test_bad_host(self):
        with tempfile.TemporaryDirectory() as d:
            path = pathlib.Path(d) / "b64-host"
            path.write_text("#!/bin/sh\nexit 3\n")
            path.chmod(path.stat().st_mode | stat.S_IXUSR)
            with self.assertRaises(ValueError):
                codefit.online_rows(path)


if __name__ == "__main__":
    unittest.main()
