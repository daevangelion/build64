# SPDX-License-Identifier: MIT
"""Blood's own fixed tables: surface.dat, voxel.dat, and the COSINE, LENS and
GAMMA archive resources (docs/formats/src-tables.md 3-5, src-voxel.md 3,
src-palette.md 8)."""
import math

import numpy as np

from ..strict import need

SURFACES = ("none", "stone", "metal", "wood", "flesh", "water", "dirt", "clay", "snow", "ice", "leaves",
            "cloth", "plant", "goo", "lava")


def _frozen(array):
    array.setflags(write=False)
    return array


def surface(data, label="surface.dat"):
    """Surface type of tiles 0..4095."""
    need(len(data) == 4096, f"{label}: expected 4096 bytes", len(data))
    out = np.frombuffer(bytes(data), np.uint8).copy()
    need(int(out.max()) < len(SURFACES), f"{label}: surface type above {len(SURFACES) - 1}", int(out.max()))
    return _frozen(out)


def voxel_map(data, label="voxel.dat"):
    """Voxel id of tiles 0..4095, -1 = none."""
    need(len(data) == 8192, f"{label}: expected 8192 bytes", len(data))
    out = np.frombuffer(bytes(data), "<i2").copy()
    need(int(out.min()) >= -1, f"{label}: voxel id below -1", int(out.min()))
    return _frozen(out)


def cosine(data, label="COSINE"):
    """512 x i32: 2^30 cos(2 pi i / 2048), each stored value at most 1 below the truncated ideal."""
    need(len(data) == 2048, f"{label}: expected 2048 bytes", len(data))
    out = np.frombuffer(bytes(data), "<i4").copy()
    ideal = np.array([math.trunc((1 << 30) * math.cos(2 * math.pi * i / 2048)) for i in range(512)])
    need(np.all((ideal - out >= 0) & (ideal - out <= 1)), f"{label}: not the quarter-wave cosine table")
    return _frozen(out)


def lens(data, label="LENS"):
    """80 x 80 (column-major) indices into a 128 x 128 column-major tile, -1 = leave."""
    need(len(data) == 25600, f"{label}: expected 25600 bytes", len(data))
    out = np.frombuffer(bytes(data), "<i4").copy()
    need(int(out.min()) >= -1 and int(out.max()) < 128 * 128, f"{label}: index outside the source tile")
    return _frozen(out.reshape(80, 80).T.copy())    # [row][column]


def gamma(data, label="GAMMA"):
    """16 rows x 256: 8-bit channel -> 8-bit channel; row 0 is the identity."""
    need(len(data) == 4096, f"{label}: expected 4096 bytes", len(data))
    out = np.frombuffer(bytes(data), np.uint8).reshape(16, 256).copy()
    need(np.array_equal(out[0], np.arange(256)) and np.all(np.diff(out.astype(int), axis=1) >= 0),
         f"{label}: rows are not monotone or row 0 is not the identity")
    return _frozen(out)
