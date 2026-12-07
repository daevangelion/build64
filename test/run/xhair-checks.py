#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check the six shots of xhair-style[-split]-test.route.

Supply the scene artifacts directory (host or ares) and optionally the
pre-change host run (--baseline DIR) for OFF / ORIGINAL byte identity.
"""
import argparse
from pathlib import Path


def shots(directory):
    paths = sorted(directory.glob("ares-test-*.ppm")) or sorted(directory.glob("boot-*.ppm"))
    assert len(paths) == 6, f"expected six shots, got {len(paths)}: {directory}"
    frames = []
    for p in paths:
        magic, w, h, limit, data = p.read_bytes().split(maxsplit=4)
        assert (magic, w, h, limit, len(data)) == (b"P6", b"320", b"240", b"255", 320*240*3), p
        frames.append(data)
    return frames


def pixels(data, x, y, width=32, height=32):
    return {(i, j): tuple(data[3*(320*(y+j)+x+i):3*(320*(y+j)+x+i)+3])
            for j in range(height) for i in range(width)}


def bbox(points):
    x, y = zip(*points)
    return min(x), min(y), max(x), max(y)


def check(frames, split):
    for view in range(4 if split else 1):
        x = (view % 2)*160
        y = (view // 2)*120 + (54 if split else 114) - 16
        light = [pixels(f, x+16, y) for f in frames]
        dark = [pixels(f, x+56, y) for f in frames]
        assert set(light[0].values()) == {(255, 255, 255)}, f"view {view}: OFF changed white"
        assert set(dark[0].values()) == {(0, 0, 0)}, f"view {view}: OFF changed black"
        assert any(r > b for r, _, b in dark[1].values()), f"view {view}: ORIGINAL lost its red"
        assert all(r == g == b and r >= 247 for r, g, b in light[2].values()), \
            f"view {view}: WHITE darkened white by more than one RGB555 step"
        whites = {p for p, (r, g, b) in dark[2].items() if r == g == b and 115 <= r <= 140}
        assert whites and all(p in whites or c == (0, 0, 0) for p, c in dark[2].items()), \
            f"view {view}: WHITE not neutral half alpha"
        assert whites == {p for p, rgb in dark[1].items() if any(rgb)}, f"view {view}: WHITE changed the mask"
        for frame in frames[2:]:
            untagged = pixels(frame, x+96, y)
            assert {p for p, rgb in untagged.items() if any(rgb)} == whites \
                and any(r > b for r, _, b in untagged.values()), f"view {view}: presentation leaked to untagged sprite"
        boxes = []
        for i in range(3, 6):
            fill = {p for p, c in dark[i].items() if min(c) >= 247}
            edge = {p for p, c in light[i].items() if max(c) <= 8}
            ring = {(u+a, v+b) for u, v in fill for a in (-1, 0, 1) for b in (-1, 0, 1)} - fill
            assert fill and edge and edge == ring, f"view {view}: CONTRAST missing fill/outline at shot {i}"
            assert i != 3 or fill == whites, f"view {view}: CONTRAST changed the mask"
            box = bbox(fill)
            boxes.append(box)
            x0, y0, x1, y1 = boxes[0]
            assert abs(box[0] + box[2] - x0 - x1) <= 2 and abs(box[1] + box[3] - y0 - y1) <= 2, \
                f"view {view}: resize moved the mark: {boxes}"
        sizes = [c-a+1 for a, _, c, _ in boxes]
        assert sizes[0] <= sizes[1] <= sizes[2] and sizes[0] < sizes[2], f"view {view}: widths {sizes}"
        if split and view % 2 == 0:
            # The corner-placed mark straddles the seam in virtual space;
            # its white core or black outline must not touch the next view.
            seam = [pixels(f, x+160, y, 5) for f in frames]
            assert all(p == seam[0] for p in seam[1:]), f"view {view}: mark crossed the viewport seam"
        print(f"view {view}: contrast fill widths {sizes}; neutral and outline PASS")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--split", action="store_true")
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    actual = shots(args.directory)
    if args.baseline:
        assert actual[:2] == shots(args.baseline)[:2], "OFF/ORIGINAL changed from baseline"
    check(actual, args.split)
