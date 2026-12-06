# SPDX-License-Identifier: MIT
"""Voxel model impostors (docs/formats/n64-models.md).

Each voxel model (src_kvx, mip 0) is drawn orthographically from 8 view
directions 45 degrees apart, one texel per voxel across the view and one
row per voxel of height (zsiz rows), the nearest voxel's colour index in
each texel, 255 where the view sees no voxel. Each picture is cooked by the
tile store (n64_tiles.Store, the sprite version: CI4 or CI8 with
transparent texels, in pieces, with its stand-in colour) into the shared
texel store, so the cart's tile cache reads it like any tile. The section
also carries, per picture, the column the model's pivot projects to, and
the tile-to-model table (voxel.dat).

Directions (build-render.md 6.7.2 axes: model +X to the sprite's left,
+Y along its angle, Z down): view k looks along the model-relative angle
k * 256 (2048 a turn), the world direction sprite angle + k * 256. In
model coordinates that direction is D = (-sin a, cos a) and the picture's
right R = (-cos a, -sin a), a = k * 2 pi / 8: view 0 looks along +Y with
model -X to the right; view 2 looks along -X with -Y to the right.
"""
import math
import struct

import numpy as np

from . import n64_tiles
from .src_kvx import EMPTY
from .strict import need

VERSION = 1
SECTION_ID = 24
HALF_SECTION_ID = 25                  # the views of the half-resolution tile set (n64-tiles.md 6)
VIEWS = 8
HEADER = struct.Struct(">4sIII")      # B64M, version, model numbers, tile map rows
TILE_ROW = struct.Struct(">HH")       # tile, model
MODEL = struct.Struct(">HhhHH6x")     # rows, middle * 16 (centred), middle * 16 (not centred), xsiz, ysiz
VIEW = struct.Struct(">IHBBHh")       # TDIR entry (word, average, 0, 0), width, pivot column * 16
RECORD_BYTES = MODEL.size + VIEWS * VIEW.size
STEP = 1.0 / 16.0                     # ray sampling step along the view, voxels
assert RECORD_BYTES == 112


def axes(k):
    """(D, R) of view k in model (X, Y), exact on the axial views."""
    a = k * math.pi / 4.0
    c, s = math.cos(a), math.sin(a)
    if k % 2 == 0:
        c, s = float(round(c)), float(round(s))
    return np.array([-s, c]), np.array([-c, -s])


def render(mip, k):
    """View k of a mip: (pixels (zsiz, width) uint8, 255 transparent;
    pivot column in texels from the picture's left edge)."""
    xs, ys, zs = mip.size
    pivot = np.array(mip.pivot[:2], np.float64) / 256.0
    d, r = axes(k)
    corners = np.array([(x, y) for x in (0, xs) for y in (0, ys)], np.float64) - pivot
    u = corners @ r
    t = corners @ d
    umin = float(u.min())
    width = max(1, int(math.ceil(float(u.max()) - umin - 1e-9)))
    steps = np.arange(float(t.min()) - 1.0, float(t.max()) + 1.0, STEP)
    solid = mip.voxels != EMPTY
    pixels = np.full((zs, width), n64_tiles.TRANSPARENT, np.uint8)
    for c in range(width):
        points = pivot + r * (umin + c + 0.5) + np.outer(steps, d)
        cells = np.floor(points).astype(np.int64)
        inside = (cells[:, 0] >= 0) & (cells[:, 0] < xs) & (cells[:, 1] >= 0) & (cells[:, 1] < ys)
        cells = cells[inside]
        if not len(cells):
            continue
        keep = np.ones(len(cells), bool)
        keep[1:] = np.any(cells[1:] != cells[:-1], axis=1)
        cells = cells[keep]                                   # the cells the ray crosses, nearest first
        hit = solid[cells[:, 0], cells[:, 1], :]              # (cells, zs)
        seen = hit.any(axis=0)
        first = np.argmax(hit, axis=0)
        colours = mip.voxels[cells[first, 0], cells[first, 1], np.arange(zs)]
        pixels[seen, c] = colours[seen].astype(np.uint8)
    return pixels, -umin


def section(models, tile_map, store, pals_of=lambda model: (0,), pivot_rows=False, half=None):
    """models: {model number: src_kvx.Model}; tile_map: tile -> model
    number (-1 none, as voxel.dat). Cooks every view into store and returns
    (section bytes, report). pivot_rows: the record's rows are placed by
    the pivot (Shadow Warrior, specs/sw-cook.md 5): centred zpivot * 16,
    not centred 2 * zpivot * 16; else Blood's zsiz * 8 and
    (zsiz / 2 + zpivot) * 16. half: a tilefmt.Lookup (lookup 0): also
    the half-resolution set's section (n64-tiles.md 6), returned third:
    each view wider or higher than n64_tiles.HALF_KEEP stored with both
    sides halved (rounding up, the view's width field and the record's rows
    stay the full picture's; the entry's size codes say the cooked size)."""
    from . import tilescale
    count = max(models) + 1 if models else 0
    rows = sorted((int(tile), int(model)) for tile, model in enumerate(tile_map) if model >= 0)
    for tile, model in rows:
        need(model in models, "voxel.dat names a model the data does not have", tile, model)
    out = bytearray(HEADER.pack(b"B64M", VERSION, count, len(rows)))
    for tile, model in rows:
        out += TILE_ROW.pack(tile, model)
    out += bytes(-len(out) % 16)
    halved = bytearray(out)
    report = {"models": len(models), "tiles": len(rows), "views": 0, "empty_views": 0, "CI4": 0, "CI8": 0,
              "point": 0, "pieces": 0, "texel_bytes": 0, "detail": {}, "half_views": 0, "half_texel_bytes": 0}
    for number in range(count):
        model = models.get(number)
        if model is None:
            out += bytes(RECORD_BYTES)
            halved += bytes(RECORD_BYTES)
            continue
        mip = model.mips[0]
        xs, ys, zs = mip.size
        need(not np.any(mip.voxels == n64_tiles.TRANSPARENT), "voxel colour 255 (transparent in a tile)", number)
        if pivot_rows:
            record = MODEL.pack(zs, round(mip.pivot[2] / 16.0), round(mip.pivot[2] / 8.0), xs, ys)
        else:
            middle = zs * 8
            record = MODEL.pack(zs, middle, middle + round(mip.pivot[2] / 16.0), xs, ys)
        out += record
        halved += record
        views = []
        for k in range(VIEWS):
            pixels, anchor = render(mip, k)
            item = store.add(pixels, pals_of(number))
            report["views"] += 1
            anchor16 = int(round(anchor * 16.0))
            if item is None:
                report["empty_views"] += 1
                out += VIEW.pack(n64_tiles.FMT_EMPTY << 28, 0, 0, 0, pixels.shape[1], anchor16)
                halved += VIEW.pack(n64_tiles.FMT_EMPTY << 28, 0, 0, 0, pixels.shape[1], anchor16)
                views.append(("empty", pixels.shape[1]))
                continue
            word, middle16, _, _ = n64_tiles._entry(item)
            cooked = item[1]
            out += VIEW.pack(word, middle16, 0, 0, cooked.width, anchor16)
            if half is not None:
                h, w = pixels.shape
                small = None
                if w > n64_tiles.HALF_KEEP or h > n64_tiles.HALF_KEEP:
                    small = tilescale.resample(pixels, half, (w + 1) // 2, (h + 1) // 2)
                    small = store.add(small, pals_of(number)) if np.any(small != n64_tiles.TRANSPARENT) else None
                if small is None:
                    halved += VIEW.pack(word, middle16, 0, 0, cooked.width, anchor16)
                else:
                    hword, hmiddle, _, _ = n64_tiles._entry(small)
                    halved += VIEW.pack(hword, hmiddle, n64_tiles.size_code(small[1].width, w),
                                        n64_tiles.size_code(small[1].height, h), cooked.width, anchor16)
                    report["half_views"] += 1
                    report["half_texel_bytes"] += sum(len(p) for p in small[1].pieces)
            name = n64_tiles.FMT_NAMES[cooked.fmt]
            report[name] += 1
            report["point"] += bool(cooked.flags & n64_tiles.FLAG_POINT)
            report["pieces"] += len(cooked.pieces)
            report["texel_bytes"] += sum(len(p) for p in cooked.pieces)
            views.append((name, cooked.width))
        report["detail"][str(number)] = {"grid": [xs, ys, zs], "views": views}
    if half is None:
        return bytes(out) + bytes(-len(out) % 16), report
    return bytes(out) + bytes(-len(out) % 16), report, bytes(halved) + bytes(-len(halved) % 16)


def parse(data):
    """(count, {tile: model}, [record dicts]) of a section (tests, tools)."""
    magic, version, count, rows = HEADER.unpack_from(data)
    need(magic == b"B64M" and version == VERSION, "model section header")
    at = HEADER.size
    tiles = {}
    for _ in range(rows):
        tile, model = TILE_ROW.unpack_from(data, at)
        tiles[tile] = model
        at += TILE_ROW.size
    at += -at % 16
    records = []
    for _ in range(count):
        height, middle, middle_foot, xs, ys = MODEL.unpack_from(data, at)
        views = [VIEW.unpack_from(data, at + MODEL.size + k * VIEW.size) for k in range(VIEWS)]
        records.append({"rows": height, "middle16": middle, "middle_foot16": middle_foot, "grid": (xs, ys),
                        "views": [{"word": v[0], "average": v[1], "width": v[4], "anchor16": v[5]} for v in views]})
        at += RECORD_BYTES
    return count, tiles, records
