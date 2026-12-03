# SPDX-License-Identifier: MIT
"""KVX voxel model reader (docs/formats/src-voxel.md section 2). Generic Build."""
from dataclasses import dataclass

import numpy as np

from .strict import Cursor, need

MIPS = 5
EMPTY = -1


@dataclass(frozen=True, eq=False)
class Mip:
    size: tuple          # (x, y, z)
    pivot: tuple         # 1/256 voxel units
    voxels: np.ndarray   # (x, y, z) int16: palette index, EMPTY where no voxel
    cull: np.ndarray     # (x, y, z) uint8: the slab's cullinfo on each of its voxels
    slabs: int
    touching: int        # slab pairs of one column with no gap between them

    @property
    def count(self):
        return int(np.count_nonzero(self.voxels != EMPTY))


@dataclass(frozen=True, eq=False)
class Model:
    mips: tuple
    palette: np.ndarray  # 256 x 3, 6-bit values


def _mip(data, label):
    c = Cursor(data, label)
    xs, ys, zs = c.unpack("3i")
    pivot = c.unpack("3i")
    c.need(xs > 0 and ys > 0 and zs > 0, "empty voxel grid")
    origin = c.pos
    xoffset = np.frombuffer(bytes(c.take(4 * (xs + 1))), "<i4")
    xyoffset = np.frombuffer(bytes(c.take(2 * xs * (ys + 1))), "<u2").reshape(xs, ys + 1)
    c.need(int(xoffset[0]) == c.pos - origin, "first slab does not follow the offset arrays")
    c.need(int(xoffset[xs]) == len(data) - origin, "last column offset is not the end of the mip")
    voxels = np.full((xs, ys, zs), EMPTY, np.int16)
    cull = np.zeros((xs, ys, zs), np.uint8)
    slabs = touching = 0
    for x in range(xs):
        for y in range(ys):
            c.need(c.pos == origin + int(xoffset[x]) + int(xyoffset[x, y]), "column does not start at its offset")
            stop = origin + int(xoffset[x]) + int(xyoffset[x, y + 1])
            floor = 0
            while c.pos < stop:
                ztop, zleng, info = c.unpack("3B")
                c.need(zleng > 0 and ztop + zleng <= zs, "slab outside the grid")
                c.need(ztop >= floor, "slabs of a column overlap or are out of order")
                c.need(info < 64, "cullinfo bits above bit 5")
                touching += int(floor > 0 and ztop == floor)
                voxels[x, y, ztop:ztop + zleng] = np.frombuffer(bytes(c.take(zleng)), np.uint8)
                cull[x, y, ztop:ztop + zleng] = info
                floor = ztop + zleng
                slabs += 1
            c.need(c.pos == stop, "slab chain overruns its column")
        c.need(c.pos == origin + int(xoffset[x + 1]), "column group does not end at the next x offset")
    c.end()
    return Mip((xs, ys, zs), pivot, voxels, cull, slabs, touching)


def parse(data, label="kvx"):
    c = Cursor(data, label)
    mips = []
    for level in range(MIPS):
        size = c.u32()
        mips.append(_mip(bytes(c.take(size)), f"{label} mip {level}"))
        if level:
            want = tuple((d + 1) // 2 for d in mips[level - 1].size)
            c.need(mips[level].size == want, f"mip {level} is not the previous mip halved")
    pal = np.frombuffer(bytes(c.take(768)), np.uint8).reshape(256, 3)
    c.end()
    need(int(pal.max()) < 64, f"{label}: palette is not 6-bit")
    return Model(tuple(mips), pal)


def build_mip(voxels, cull=0x3F):
    """Write one mip from an (x, y, z) int array with EMPTY holes (tests)."""
    voxels = np.asarray(voxels)
    xs, ys, zs = voxels.shape
    columns = []
    for x in range(xs):
        for y in range(ys):
            out, z = b"", 0
            while z < zs:
                if voxels[x, y, z] == EMPTY:
                    z += 1
                    continue
                top = z
                while z < zs and voxels[x, y, z] != EMPTY:
                    z += 1
                out += bytes([top, z - top, cull]) + voxels[x, y, top:z].astype(np.uint8).tobytes()
            columns.append(out)
    head = 4 * (xs + 1) + 2 * xs * (ys + 1)
    xoffset, xyoffset, pos = [], [], head
    for x in range(xs):
        xoffset.append(pos)
        rel = 0
        for y in range(ys):
            xyoffset.append(rel)
            rel += len(columns[x * ys + y])
        xyoffset.append(rel)
        pos += rel
    xoffset.append(pos)
    return (np.array([xs, ys, zs, xs * 128, ys * 128, zs * 128], "<i4").tobytes()
            + np.array(xoffset, "<i4").tobytes() + np.array(xyoffset, "<u2").tobytes() + b"".join(columns))


def build(voxels, palette=None):
    """Write a model with 5 mips made by point-sampling (tests)."""
    voxels = np.asarray(voxels)
    out = b""
    for _ in range(MIPS):
        mip = build_mip(voxels)
        out += len(mip).to_bytes(4, "little") + mip
        pad = [(0, d % 2) for d in voxels.shape]
        voxels = np.pad(voxels, pad, constant_values=EMPTY)[::2, ::2, ::2]
    return out + (bytes(768) if palette is None else bytes(palette))
