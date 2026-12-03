# SPDX-License-Identifier: MIT
"""Texel transparency masks (docs/formats/n64-masks.md): for every tile of a
tile set, one bit per source texel (index 255 = transparent), in the ART's
column order, so that the simulation's texel query (build-tiles.md
section 5) reads one bit of the cart. Both tile sets' directories point
into one bitmaps section: a bitmap two tiles share, in one set or across
the sets, is stored once.

    python3 -m tools.cook.n64_masks --data EXTRACT -o PACK
        a pack of the three mask sections alone (world-replay's store),
        the directories compressed as in a cart pack
"""
import argparse
import importlib.util
import pathlib
import struct
import sys

import numpy as np

ID_DIR, ID_BITS = 20, 21          # directory: + 2 * tile set; bitmaps: one section
VERSION = 2
OPAQUE, TRANSPARENT = 0, 1        # directory entries that are not offsets
HEADER = struct.Struct(">4sIII")
TRANSPARENT_INDEX = 255


def _pad16(data):
    return bytes(data) + bytes(-len(data) % 16)


def mask_bits(pixels):
    """The tile's bitmap: bit x * h + y (byte >> 3, bit & 7 from the least
    significant) is 1 where the source texel is transparent. pixels: [h, w]."""
    column_major = np.ascontiguousarray(np.asarray(pixels, np.uint8).T).reshape(-1)
    return np.packbits(column_major == TRANSPARENT_INDEX, bitorder="little").tobytes()


def sections(tilesets):
    """{section id: bytes}, stats. tilesets: [{num: Tile}] in tile set order;
    each directory covers numbers 0..max(tiles), as the tile metadata does.
    Stats per set ("bitmaps": new to the section, "shared": found in it) and
    of the shared section."""
    shared, body, out, report = {}, bytearray(), {}, {}
    tables = []
    for tileset, tiles in enumerate(tilesets):
        count = max(tiles) + 1
        entries = []
        stats = {"tiles": 0, "opaque": 0, "transparent": 0, "bitmaps": 0, "shared": 0, "raw_bytes": 0}
        for num in range(count):
            tile = tiles.get(num)
            if tile is None or tile.width * tile.height == 0:
                entries.append(OPAQUE)
                continue
            stats["tiles"] += 1
            mask = np.asarray(tile.pixels) == TRANSPARENT_INDEX
            stats["raw_bytes"] += (tile.width * tile.height + 7) // 8
            if not mask.any():
                stats["opaque"] += 1
                entries.append(OPAQUE)
            elif mask.all():
                stats["transparent"] += 1
                entries.append(TRANSPARENT)
            else:
                bits = mask_bits(tile.pixels)
                if bits in shared:
                    stats["shared"] += 1
                else:
                    shared[bits] = HEADER.size + len(body)
                    body += bits
                    stats["bitmaps"] += 1
                entries.append(shared[bits])
        tables.append((tileset, count, entries))
        report[tileset] = stats
    end = HEADER.size + len(body)
    for tileset, count, entries in tables:
        out[ID_DIR + 2 * tileset] = _pad16(HEADER.pack(b"B64K", VERSION, count, end) + struct.pack(f">{count}I", *entries))
        report[tileset]["directory_bytes"] = len(out[ID_DIR + 2 * tileset])
    out[ID_BITS] = _pad16(HEADER.pack(b"B64B", VERSION, end, len(shared)) + body)
    report["bits"] = {"bitmaps": len(shared), "bits_bytes": len(out[ID_BITS])}
    return out, report


def all_sections(extract, tilesets=("blood", "cryptic")):
    out, stats = sections([extract.tileset(game).tiles for game in tilesets])
    return out, {**{game: stats[index] for index, game in enumerate(tilesets)}, "bits": stats["bits"]}


def main(argv=None):
    from .blood.source import Extract
    from . import DATA
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", default=str(DATA))
    ap.add_argument("-o", "--output", required=True, type=pathlib.Path)
    ns = ap.parse_args(argv)
    root = pathlib.Path(__file__).resolve().parents[2]
    spec = importlib.util.spec_from_file_location("restab", root / "tools/restab/restab.py")
    restab = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(restab)
    made, report = all_sections(Extract(ns.data))
    _table, pack = restab.build(made.items(), compress={ID_DIR, ID_DIR + 2})
    ns.output.parent.mkdir(parents=True, exist_ok=True)
    ns.output.write_bytes(pack)
    for game, stats in report.items():
        print(f"n64_masks: {game}: " + " ".join(f"{k}={v}" for k, v in stats.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
