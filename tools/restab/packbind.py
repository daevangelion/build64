#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Write generated/pack_bind.h: where the cart pack sits in the ROM.

    packbind.py --pack PACK --offset ROM_OFFSET -o HEADER

An empty PACK writes a header for a ROM without a pack. The pack's file
table is checked with the builder's own reader before it is bound. The
header is rewritten only when it changes.
"""
import argparse
import importlib.util
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pack", default="")
    ap.add_argument("--offset", type=int, required=True)
    ap.add_argument("-o", "--output", required=True, type=pathlib.Path)
    ns = ap.parse_args()
    size = 0
    try:
        if ns.offset % 16 or ns.offset <= 0:
            raise ValueError("the pack offset must be a positive multiple of 16")
        if ns.pack:
            spec = importlib.util.spec_from_file_location("restab", ROOT / "restab.py")
            restab = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(restab)
            data = pathlib.Path(ns.pack).read_bytes()
            if len(data) < restab.HEADER:
                raise ValueError("pack shorter than a file table header")
            end, rows = restab.parse(data[:int.from_bytes(data[12:16], "big")])
            if end != len(data) or not rows:
                raise ValueError(f"pack is {len(data)} bytes, its table says {end}")
            if ns.offset + end > restab.MAX_BYTES:
                raise ValueError("pack ends beyond the 64 MiB cart")
            size = end
    except (OSError, ValueError) as error:
        ap.exit(1, f"packbind: {ns.pack}: {error}\n")
    text = ("/* generated; do not edit */\n"
            f"#define B64_PACK_OFFSET {ns.offset}u\n#define B64_PACK_BYTES {size}u\n")
    ns.output.parent.mkdir(parents=True, exist_ok=True)
    if not ns.output.exists() or ns.output.read_text() != text:
        ns.output.write_text(text)


if __name__ == "__main__":
    main()
