# SPDX-License-Identifier: MIT
"""Opacity masks of tiles: which texels are source index 255.

The simulation asks "is texel (x, y) of tile t opaque" for tiles whose
texels are not resident, so the answer has to be kept in RAM. This module
sizes exact encodings of that answer that allow a lookup without decoding
the whole tile:

  bitmap    rows of bits, each row padded to a byte
  box       the bounding box of the opaque texels (4 x u16), then a bitmap
            of the box only; outside the box is transparent
  rowspan   per row a u16 offset, then that row's opaque runs as (start,
            end) pairs, one byte each when the width is at most 256, else
            two; a lookup reads one row's runs
  colspan   the same along columns (tiles are stored column-major in the
            source and many sprites are solid along a column)
  rowrun    per row one byte with its number of runs, then the pairs; no
            offsets, so a lookup walks the count bytes of the rows above
  colrun    the same along columns
  best      the smallest of the above per tile, plus one byte naming it

    python3 -m tools.cook.tilemask [--root DIR]

prints the totals over every tile with a transparent texel.
"""
import argparse
import sys

import numpy as np

TRANSPARENT = 255
ENCODINGS = ("bitmap", "box", "rowspan", "colspan", "rowrun", "colrun", "best")


def opaque_of(pixels):
    return np.asarray(pixels) != TRANSPARENT


def runs(opaque):
    """Opaque runs along axis 1: total count, and the per-row counts."""
    edge = np.diff(np.pad(opaque.astype(np.int8), ((0, 0), (1, 0))), axis=1) == 1
    per_row = edge.sum(axis=1)
    return int(per_row.sum()), per_row


def span_bytes(opaque, head=2):
    """Runs along axis 1 with `head` bytes per row (2: an offset, 1: a run count)."""
    rows, width = opaque.shape
    coord = 1 if width <= 256 else 2
    return head * rows + 2 * coord * runs(opaque)[0]


def sizes(pixels):
    """{encoding: bytes} for one tile; a tile with no transparent texel needs none."""
    opaque = opaque_of(pixels)
    if opaque.all():
        return {name: 0 for name in ENCODINGS}
    h, w = opaque.shape
    out = {"bitmap": h * ((w + 7) // 8)}
    ys, xs = np.nonzero(opaque)
    if len(xs):
        out["box"] = 8 + (int(ys.max()) - int(ys.min()) + 1) * ((int(xs.max()) - int(xs.min()) + 1 + 7) // 8)
    else:
        out["box"] = 8
    out["rowspan"] = span_bytes(opaque)
    out["colspan"] = span_bytes(opaque.T)
    out["rowrun"] = span_bytes(opaque, 1)
    out["colrun"] = span_bytes(opaque.T, 1)
    out["best"] = 1 + min(out.values())
    return out


def lookup_rowspan(opaque, x, y):
    """Reference decode of the rowspan encoding (tests): is (x, y) opaque."""
    row = opaque[y]
    start = np.nonzero(np.diff(np.pad(row.astype(np.int8), (1, 0))) == 1)[0]
    end = np.nonzero(np.diff(np.pad(row.astype(np.int8), (0, 1))) == -1)[0] + 1
    return any(a <= x < b for a, b in zip(start, end))


def totals(tiles):
    """(tiles with a transparent texel, their texels, {encoding: bytes})."""
    total = {name: 0 for name in ENCODINGS}
    count = texels = 0
    for tile in tiles:
        s = sizes(tile.pixels)
        if s["bitmap"]:
            count += 1
            texels += tile.width * tile.height
            for name in ENCODINGS:
                total[name] += s[name]
    return count, texels, total


def main(argv=None):
    from .blood.source import Extract
    from .tilestudy import DEFAULT_ROOT, tile_jobs
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=DEFAULT_ROOT)
    ns = ap.parse_args(argv)
    jobs = tile_jobs(Extract(ns.root))
    for title, tiles in (("Blood set", [t for name, t in jobs if name == "blood"]),
                         ("Cryptic Passage tiles that differ", [t for name, t in jobs if name == "cryptic"])):
        count, texels, total = totals(tiles)
        print(f"{title}: {count:,} tiles with a transparent texel, {texels:,} texels")
        for name in ENCODINGS:
            print(f"  {name:8} {total[name]:>10,} bytes  ({total[name] / 1024:8.1f} KiB, "
                  f"{8.0 * total[name] / texels:.3f} bits per texel)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
