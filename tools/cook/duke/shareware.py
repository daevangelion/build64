# SPDX-License-Identifier: MIT
"""Verify and fetch Duke Nukem 3D shareware 1.3d, or extract its DUKE3D.GRP.

Neither the DOS installer nor the self-extractor is executed. Only the GRP
member is read from the pinned inner archive; releases keep the outer ZIP
unmodified, including its original files and terms.
"""
import argparse
import hashlib
import io
import pathlib
import urllib.request
import zipfile

from ..blood.shareware import write
from ..strict import need

ARCHIVE = "3dduke13.zip"
URL = f"https://dosgames.com/files/{ARCHIVE}"
SIZE = 5_924_374
SHA256 = "c67efd179022bc6d9bde54f404c707cbcbdc15423c20be72e277bc2bdddf3d0e"
MEMBER = "DN3DSW13.SHR"
MEMBER_SIZE = 5_848_108
MEMBER_SHA256 = "a6c010e735a8f8d910807d41985f16379583cd9d81f14a1e4634f30d04b881e4"
GRP = "DUKE3D.GRP"
GRP_SIZE = 11_035_779
GRP_SHA256 = "f943d0c2e2a0803a644a2107c81ea897dec87596d9dd1a6a432131ad6f5818d6"


def check(blob, name, size, sha256):
    digest = hashlib.sha256(blob).hexdigest()
    need(len(blob) == size and digest == sha256,
         f"{name}: {len(blob)} bytes, SHA-256 {digest}; expected {size} bytes, SHA-256 {sha256}")


def unpack(archive):
    """Return only the verified GRP, in the one-command builder's unpack format."""
    check(archive, ARCHIVE, SIZE, SHA256)
    with zipfile.ZipFile(io.BytesIO(archive)) as outer:
        member = outer.read(MEMBER)
    check(member, MEMBER, MEMBER_SIZE, MEMBER_SHA256)
    with zipfile.ZipFile(io.BytesIO(member)) as inner:
        grp = inner.read(GRP)
    check(grp, GRP, GRP_SIZE, GRP_SHA256)
    return {GRP: grp}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--archive", type=pathlib.Path, help="verify and use a local original ZIP")
    src.add_argument("--fetch", type=pathlib.Path, help="download and save the pinned original ZIP")
    ap.add_argument("-o", "--output", type=pathlib.Path, help="extract only DUKE3D.GRP to this directory")
    ns = ap.parse_args(argv)
    if ns.fetch is not None and not ns.fetch.exists():
        request = urllib.request.Request(URL, headers={"User-Agent": "build64-shareware/1"})
        with urllib.request.urlopen(request, timeout=60) as response:
            archive = response.read(SIZE + 1)
    else:
        archive = (ns.archive or ns.fetch).read_bytes()
    files = unpack(archive)
    if ns.fetch is not None and not ns.fetch.exists():
        write(ns.fetch, archive)
    if ns.output is not None:
        write(ns.output / GRP, files[GRP])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
