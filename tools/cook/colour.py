# SPDX-License-Identifier: MIT
"""Colour maths for the cook: sRGB <-> CIELAB (D65), the RDP's 5-bit
channels, and weighted error statistics.

The error metric of the tile cook is CIE76: the Euclidean distance in
CIELAB between the source colour (8-bit palette entry read as sRGB) and the
colour the RDP shows (5 bits per channel, expanded by bit replication).
CIELAB is used rather than a cube-root-only space because its linear toe
keeps differences between near-black colours small, as they are on a
screen; most of this art is dark.
"""
import numpy as np

_M = np.array([[0.4124564, 0.3575761, 0.1804375],
               [0.2126729, 0.7151522, 0.0721750],
               [0.0193339, 0.1191920, 0.9503041]])
_MI = np.linalg.inv(_M)
_WHITE = _M.sum(axis=1)
_EPS, _KAPPA = 216 / 24389, 24389 / 27


def srgb_to_lab(rgb8):
    c = np.asarray(rgb8, np.float64) / 255.0
    lin = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    xyz = lin @ _M.T / _WHITE
    f = np.where(xyz > _EPS, np.cbrt(xyz), (_KAPPA * xyz + 16) / 116)
    return np.stack((116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])), axis=-1)


def lab_to_srgb(lab):
    """Float sRGB in 0..255, not clipped to the gamut's shape, only to the range."""
    lab = np.asarray(lab, np.float64)
    fy = (lab[..., 0] + 16) / 116
    f = np.stack((fy + lab[..., 1] / 500, fy, fy - lab[..., 2] / 200), axis=-1)
    xyz = np.where(f ** 3 > _EPS, f ** 3, (116 * f - 16) / _KAPPA) * _WHITE
    lin = np.clip(xyz @ _MI.T, 0.0, 1.0)
    c = np.where(lin <= 0.0031308, lin * 12.92, 1.055 * lin ** (1 / 2.4) - 0.055)
    return np.clip(c * 255.0, 0.0, 255.0)


def to5(rgb8):
    """Nearest 5-bit channel value for an 8-bit one (palette entries)."""
    return ((np.asarray(rgb8, np.float64) * 31 + 127.5) // 255).astype(np.int32).clip(0, 31)


def from5(q):
    """8-bit value the RDP and the video output derive from 5 bits."""
    q = np.asarray(q, np.int32)
    return ((q << 3) | (q >> 2)).astype(np.uint8)


def rgba5551(q, alpha=1):
    q = np.asarray(q, np.int32)
    return (q[..., 0] << 11) | (q[..., 1] << 6) | (q[..., 2] << 1) | alpha


def delta_e(a, b):
    return np.sqrt(np.sum((np.asarray(a) - np.asarray(b)) ** 2, axis=-1))


def weighted_stats(error, weight):
    """(mean, p95, p99, max) of per-colour errors weighted by pixel counts.
    A percentile is the smallest error that at least that share of the
    pixels does not exceed."""
    error = np.asarray(error, np.float64)
    weight = np.asarray(weight, np.float64)
    total = weight.sum()
    if total <= 0:
        return (0.0, 0.0, 0.0, 0.0)
    order = np.argsort(error, kind="stable")
    e, cum = error[order], np.cumsum(weight[order])
    pick = lambda q: float(e[min(len(e) - 1, int(np.searchsorted(cum, q * total - 1e-9)))])
    return (float((error * weight).sum() / total), pick(0.95), pick(0.99), float(e[-1] if len(e) else 0.0))
