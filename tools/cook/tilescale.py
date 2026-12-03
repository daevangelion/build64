# SPDX-License-Identifier: MIT
"""Resample a paletted tile to another size and stay paletted.

A cooked tile must remain an image of source palette indices, because a
palette swap is applied by index. So a tile is resized by area-averaging its
displayed colours (transparent texels carry no colour; coverage below one
half becomes transparent) and every averaged texel is mapped back to the
nearest colour the tile already uses (CIELAB). Enlarging repeats texels.
"""
import numpy as np
from PIL import Image

from . import colour

TRANSPARENT = 255


def _resize(plane, size, how):
    return np.asarray(Image.fromarray(plane.astype(np.float32), "F").resize(size, how), np.float64)


def _planes(pixels, lookup):
    opaque = (pixels != TRANSPARENT).astype(np.float64)
    rgb = lookup.rgb[pixels].astype(np.float64) * opaque[..., None]
    return opaque, rgb


def resample(pixels, lookup, width, height):
    """(height, width) indices: the tile box-filtered to the new size."""
    pixels = np.asarray(pixels, np.uint8)
    opaque, rgb = _planes(pixels, lookup)
    cover = _resize(opaque, (width, height), Image.BOX)
    mean = np.stack([_resize(rgb[..., c], (width, height), Image.BOX) for c in range(3)], axis=-1)
    mean = mean / np.maximum(cover, 1e-6)[..., None]
    used = np.unique(pixels[pixels != TRANSPARENT])
    out = np.full((height, width), TRANSPARENT, np.uint8)
    if len(used):
        lab = colour.srgb_to_lab(np.clip(mean, 0, 255))
        nearest = np.argmin(np.sum((lab[:, :, None, :] - lookup.lab[used][None, None, :, :]) ** 2, axis=3), axis=2)
        out = np.where(cover >= 0.5, used[nearest], TRANSPARENT).astype(np.uint8)
    return out


def enlarge_error(pixels, small, lookup):
    """Error the reduction adds when the small tile is drawn at the original
    size with bilinear filtering: (mean, p95, p99, max) CIE76 over texels
    opaque in both, and the share of opaque texels whose coverage flipped."""
    pixels = np.asarray(pixels, np.uint8)
    h, w = pixels.shape
    opaque, rgb = _planes(np.asarray(small, np.uint8), lookup)
    cover = _resize(opaque, (w, h), Image.BILINEAR)
    up = np.stack([_resize(rgb[..., c], (w, h), Image.BILINEAR) for c in range(3)], axis=-1)
    up = np.clip(up / np.maximum(cover, 1e-6)[..., None], 0, 255)
    was = pixels != TRANSPARENT
    now = cover >= 0.5
    both = was & now
    if not both.any():
        return (0.0, 0.0, 0.0, 0.0), float(np.count_nonzero(was != now)) / max(1, int(was.sum()))
    err = colour.delta_e(lookup.lab[pixels[both]], colour.srgb_to_lab(up[both]))
    stats = colour.weighted_stats(err, np.ones(len(err)))
    return stats, float(np.count_nonzero(was != now)) / max(1, int(was.sum()))
