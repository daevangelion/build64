# SPDX-License-Identifier: MIT
"""Shadow Warrior shareware v1.2 from its public archive (docs/formats/src-sw-shareware.md).

    python3 -m tools.cook.shadow.shareware [--archive FILE | --fetch FILE] [-o DIR]

--archive FILE    a local copy of 3dsw12.zip
--fetch FILE      download the archive from the pinned URL to FILE first
                  (kept: a release ships it unmodified); neither option:
                  download into memory
-o DIR            write the 7 data files to DIR (created)

The archive is checked by size and SHA-256 before it is opened; its inner
ZIP SWSW12.SHR is read and checked by size and SHA-256, then every member
of it is either one of the 7 files of src-sw-shareware.md 2 (decompressed
and checked by size and SHA-256) or one of the skipped members (the
executables and MODEM.PCK, never decompressed or written); any other
member fails. Nothing is written unless every check passes. The cart
cooks SW.GRP and SW.RTS (tools/cook/shadow/cart.py --cart sw-shareware).
"""
import argparse
import hashlib
import io
import pathlib
import sys
import urllib.request
import zipfile

from ..blood.shareware import write

URL = "https://www.classicdosgames.com/files/games/apogee/3dsw12.zip"
SIZE = 13_299_147
SHA256 = "6e41b3769d0373fc160c2113469c6f8bc2932dc1a77b69c81c1bd9644a189a8f"
MEMBER = "SWSW12.SHR"
MEMBER_SIZE = 13_233_269
MEMBER_SHA256 = "550bc3b064a5e74d9554fbc179bfc90fb8d891d2e8dcf183683b5c2db0c98795"
FILES = {   # name: (bytes, SHA-256), src-sw-shareware.md 2
    "SW.GRP": (26056769, "2c0ac44eb663dfe3c01513f6f081fc5dd6de3e5c31d9bf48d124086caee57906"),
    "SW.RTS": (267626, "fcc363ff26a47fb029d81356c585f3dcd626a135051e5f91173a3c4cacb5e777"),
    "LICENSE.TXT": (6689, "41a8d37ff59966e4ba76090752b43bf924f75313c0cb55f229122b39f7a7bdea"),
    "CREDITS.TXT": (2618, "c2e51c9d2d509bae255852b031d5fd6dab92103e3a1678cf7cf6a57c522131db"),
    "ORDER.FRM": (5714, "e0596c5390896a27001f6cf263bc7a6b5f087a7499c5df18f1530de6c959bcd4"),
    "TENGAME.INI": (119, "9d162025655f1d86e39a746e3b377d6b94713a346be770bcadc4116eb744f540"),
    "ULTRAMID.INI": (6975, "42129bbe07312728edc05ba3efc1b0e2ea89015d6c05db7a64312f452037d39d"),
}
SKIPPED = {"SW.EXE", "COMMIT.EXE", "SETMAIN.EXE", "SETUP.EXE", "SWHELP.EXE", "MODEM.PCK"}   # never opened


def check(name, blob):
    """ValueError unless blob is the shareware file `name`."""
    want = FILES.get(name)
    if want is None:
        raise ValueError(f"{name}: not a Shadow Warrior shareware v1.2 data file")
    digest = hashlib.sha256(blob).hexdigest()
    if (len(blob), digest) != want:
        raise ValueError(f"{name}: {len(blob)} bytes sha256 {digest}, expected {want[0]} bytes sha256 {want[1]}")


def unpack(archive):
    """{name: bytes} of the 7 data files of the archive's bytes."""
    digest = hashlib.sha256(archive).hexdigest()
    if (len(archive), digest) != (SIZE, SHA256):
        raise ValueError(f"archive: {len(archive)} bytes sha256 {digest}, expected {SIZE} bytes sha256 {SHA256}")
    with zipfile.ZipFile(io.BytesIO(archive)) as outer:
        shr = outer.read(MEMBER)
    digest = hashlib.sha256(shr).hexdigest()
    if (len(shr), digest) != (MEMBER_SIZE, MEMBER_SHA256):
        raise ValueError(f"{MEMBER}: {len(shr)} bytes sha256 {digest}, expected {MEMBER_SIZE} bytes "
                         f"sha256 {MEMBER_SHA256}")
    files = {}
    with zipfile.ZipFile(io.BytesIO(shr)) as inner:
        for info in inner.infolist():
            name = info.filename.upper()
            if name in SKIPPED:
                continue                    # never decompressed
            if name in files:
                raise ValueError(f"{MEMBER}: {name} twice")
            if name not in FILES:
                raise ValueError(f"{MEMBER}: unexpected member {info.filename}")
            blob = inner.read(info)
            check(name, blob)
            files[name] = blob
    missing = sorted(set(FILES) - set(files))
    if missing:
        raise ValueError(f"{MEMBER}: missing {', '.join(missing)}")
    return files


def fetch(path=None):
    """The archive's bytes from the pinned URL, checked; also written to
    path (atomically) when given."""
    request = urllib.request.Request(URL, headers={"User-Agent": "build64-shareware/1"})
    with urllib.request.urlopen(request, timeout=120) as response:
        blob = response.read(SIZE + 1)
    digest = hashlib.sha256(blob).hexdigest()
    if (len(blob), digest) != (SIZE, SHA256):
        raise ValueError(f"{URL}: {len(blob)} bytes sha256 {digest}, expected {SIZE} bytes sha256 {SHA256}")
    if path is not None:
        write(pathlib.Path(path), blob)
    return blob


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    source = ap.add_mutually_exclusive_group()
    source.add_argument("--archive", type=pathlib.Path, help="a local copy of 3dsw12.zip")
    source.add_argument("--fetch", type=pathlib.Path, metavar="FILE", help="download the archive to FILE")
    ap.add_argument("-o", "--output", type=pathlib.Path, help="directory for the 7 data files")
    ns = ap.parse_args(argv)
    if ns.output is None and ns.fetch is None:
        ap.error("nothing to do: give -o DIR and/or --fetch FILE")
    try:
        archive = ns.archive.read_bytes() if ns.archive else fetch(ns.fetch)
        files = unpack(archive)
    except (OSError, ValueError, zipfile.BadZipFile) as error:
        print(f"sw-shareware: {error}", file=sys.stderr)
        return 1
    if ns.output is not None:
        for name, blob in sorted(files.items()):
            write(ns.output / name, blob)
        print(f"sw-shareware: {len(files)} files, {sum(map(len, files.values()))} bytes in {ns.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
