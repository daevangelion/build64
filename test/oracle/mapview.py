#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Top-down plot of a snapshot, for choosing camera poses and input routes
(dirty-side tooling). The output is a picture derived from game data: keep it
under $B64_WORK, never in the repository.

  mapview.py <file.snap> <out.png> [--trace file.trace] [--box x0 y0 x1 y1]
             [--size N] [--sectors] [--sprites]
"""
import argparse
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import b64fix  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("snap")
    ap.add_argument("out")
    ap.add_argument("--trace")
    ap.add_argument("--box", nargs=4, type=int)
    ap.add_argument("--size", type=int, default=1600)
    ap.add_argument("--sectors", action="store_true", help="label sector numbers")
    ap.add_argument("--sprites", action="store_true", help="draw sprites")
    a = ap.parse_args()
    from PIL import Image, ImageDraw

    s = b64fix.Snapshot(pathlib.Path(a.snap).read_bytes())
    xs = [w[0] for w in s.walls]
    ys = [w[1] for w in s.walls]
    x0, y0, x1, y1 = a.box if a.box else (min(xs), min(ys), max(xs), max(ys))
    k = (a.size - 20) / max(x1 - x0, y1 - y0, 1)

    def pt(x, y):
        return (10 + (x - x0) * k, 10 + (y - y0) * k)

    img = Image.new("RGB", (a.size, int(20 + (y1 - y0) * k)), (0, 0, 0))
    d = ImageDraw.Draw(img)
    for i, sec in enumerate(s.sectors):
        wp, wn = sec[0], sec[1]
        sloped = (sec[5] & 2 and sec[13]) or (sec[4] & 2 and sec[7])
        sky = sec[4] & 1
        for w in range(wp, wp + wn):
            wl = s.walls[w]
            w2 = s.walls[wl[2]]
            two = wl[4] >= 0
            col = (90, 90, 90) if two else (255, 255, 255)
            if two and wl[5] & 16:
                col = (255, 0, 255)
            d.line([pt(wl[0], wl[1]), pt(w2[0], w2[1])], fill=col)
        if a.sectors:
            cx = sum(s.walls[w][0] for w in range(wp, wp + wn)) / wn
            cy = sum(s.walls[w][1] for w in range(wp, wp + wn)) / wn
            d.text(pt(cx, cy), str(i), fill=(255, 160, 0) if sloped else (0, 200, 255) if sky else (0, 200, 0))
    if a.sprites:
        for i in s.live():
            sp = s.sprites[i]
            x, y = pt(sp[0], sp[1])
            d.rectangle([x - 1, y - 1, x + 1, y + 1], fill=(255, 255, 0) if sp[14] == 6 else (120, 120, 255))
    if a.trace:
        t = b64fix.Trace(pathlib.Path(a.trace).read_bytes(), keep=False)
        pts = [pt(r["player"]["x"], r["player"]["y"]) for r in t.records]
        d.line(pts, fill=(255, 0, 0))
        for r in t.records[::30]:
            x, y = pt(r["player"]["x"], r["player"]["y"])
            d.ellipse([x - 2, y - 2, x + 2, y + 2], outline=(255, 0, 0))
            d.text((x + 3, y + 3), str(r["tick"]), fill=(255, 80, 80))
    img.save(a.out)


if __name__ == "__main__":
    main()
