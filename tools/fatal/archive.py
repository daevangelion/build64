#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Archive a delivered cart build's ELF under its build id.

    tools/fatal/archive.py ELF [--dir DIR]

The build id is the one the fatal screen's QR record carries (libdragon
crashqr.h): the first 8 bytes of the ELF's `.tlbcode_id` section, which
`tlbcode pack` fills with a SHA-256 of the image and its code units. The ELF
is copied to DIR/<16 hex digits>.elf (default $B64_WORK/elf), where
tools/fatal/decode.py finds it. Prints the archived path.
"""
import argparse
import os
import pathlib
import shutil
import struct
import sys


def build_id(elf):
    data = pathlib.Path(elf).read_bytes()
    if data[:6] != b"\x7fELF\x01\x02":
        raise SystemExit(f"archive: {elf} is not a 32-bit big-endian ELF")
    h = struct.unpack_from(">16sHHIIIIIHHHHHH", data)
    rows = [struct.unpack_from(">10I", data, h[6] + i * h[11]) for i in range(h[12])]
    names = data[rows[h[13]][4]:rows[h[13]][4] + rows[h[13]][5]]
    for row in rows:
        if names[row[0]:names.find(b"\0", row[0])] == b".tlbcode_id":
            ident = data[row[4]:row[4] + 8]
            if not any(ident):
                raise SystemExit(f"archive: {elf} has no build id (link it through `make rom`: tlbcode pack writes it)")
            return ident.hex()
    raise SystemExit(f"archive: {elf} has no .tlbcode_id section")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("elf", type=pathlib.Path)
    ap.add_argument("--dir", type=pathlib.Path,
                    default=pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64")) / "elf")
    ns = ap.parse_args()
    ns.dir.mkdir(parents=True, exist_ok=True)
    target = ns.dir / f"{build_id(ns.elf)}.elf"
    if not target.exists():
        shutil.copyfile(ns.elf, target.with_suffix(".tmp"))
        target.with_suffix(".tmp").replace(target)
    print(target)
    return 0


if __name__ == "__main__":
    sys.exit(main())
