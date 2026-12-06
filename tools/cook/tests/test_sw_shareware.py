# SPDX-License-Identifier: MIT
"""The Shadow Warrior shareware archive reader on synthetic archives: the
outer and inner checks, skipped members never decompressed, and the
refusals of unexpected, changed or missing members; the shareware cart's
pinned files and palette export."""
import hashlib
import io
import pathlib
import tempfile
import types
import unittest
import unittest.mock
import zipfile

from tools.cook.shadow import cart, shareware

DATA = {"SW.GRP": b"grp bytes", "SW.RTS": b"rts bytes"}


def zipped(members):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for name, blob in members.items():
            z.writestr(name, blob)
    return out.getvalue()


class UnpackTest(unittest.TestCase):
    def archive(self, inner):
        shr = zipped(inner)
        outer = zipped({"SWSW12.SHR": shr, "INSTALL.EXE": b"MZ", "FILE_ID.DIZ": b"diz"})
        files = {n: (len(b), hashlib.sha256(b).hexdigest()) for n, b in DATA.items()}
        patches = (unittest.mock.patch.multiple(shareware, SIZE=len(outer), SHA256=hashlib.sha256(outer).hexdigest(),
                                                MEMBER_SIZE=len(shr), MEMBER_SHA256=hashlib.sha256(shr).hexdigest(),
                                                FILES=files))
        return outer, patches

    def test_unpack_skips_executables(self):
        inner = {**DATA, "SW.EXE": b"MZ program", "MODEM.PCK": b"pck"}
        outer, patches = self.archive(inner)
        seen = []
        real = zipfile.ZipFile.read

        def read(z, name, *a):
            seen.append(getattr(name, "filename", name))
            return real(z, name, *a)
        with patches, unittest.mock.patch.object(zipfile.ZipFile, "read", read):
            self.assertEqual(shareware.unpack(outer), DATA)
        self.assertNotIn("SW.EXE", seen)
        self.assertNotIn("MODEM.PCK", seen)

    def test_refusals(self):
        for inner in ({**DATA, "README.TXT": b"x"}, {"SW.GRP": DATA["SW.GRP"]}, {**DATA, "SW.RTS": b"changed"}):
            outer, patches = self.archive(inner)
            with patches, self.assertRaises(ValueError):
                shareware.unpack(outer)
        outer, patches = self.archive(DATA)
        with patches, self.assertRaises(ValueError):
            shareware.unpack(outer + b"\0")

    def test_check(self):
        with self.assertRaises(ValueError):
            shareware.check("SW.RTS", b"x")
        with self.assertRaises(ValueError):
            shareware.check("SW.EXE", b"")


class PinnedTest(unittest.TestCase):
    def test_check_pinned(self):
        files = {n: (len(b), hashlib.sha256(b).hexdigest()) for n, b in DATA.items()}
        with tempfile.TemporaryDirectory() as d, unittest.mock.patch.object(shareware, "FILES", files):
            root = pathlib.Path(d)
            for name, blob in DATA.items():
                (root / name).write_bytes(blob)
            data = types.SimpleNamespace(root=root, derived=root / "derived")
            cart.check_pinned(data, "sw")      # the registered carts pin nothing
            with self.assertRaises(ValueError):
                cart.check_pinned(data, "sw-shareware")      # no palette export: never a lookup-0 cart
            data.derived.mkdir()
            (data.derived / "palookup.bin").write_bytes(b"swaps")
            with self.assertRaises(ValueError):
                cart.check_pinned(data, "sw-shareware")      # not the measured file
            with unittest.mock.patch.object(cart, "PALOOKUP_SHA256", hashlib.sha256(b"swaps").hexdigest()):
                cart.check_pinned(data, "sw-shareware")
                (root / "SW.RTS").write_bytes(b"changed")
                with self.assertRaises(ValueError):
                    cart.check_pinned(data, "sw-shareware")


if __name__ == "__main__":
    unittest.main()
