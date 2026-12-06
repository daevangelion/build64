# SPDX-License-Identifier: MIT
"""Duke Nukem 3D view facts from the player's data (docs/specs/duke-view.md).

  view.py survey   per-map counts behind the spec's [data] claims
  view.py sky      the sky each map gets at map start (spec section 6)
  view.py tiles    sizes of the tiles the spec names

Dirty-side tooling: reads $B64_WORK/data/duke only, prints numbers.
"""
import collections
import json
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dukedata as dd  # noqa: E402

VAULT = os.environ.get("B64_ORACLE_DUKE_DIR", ".build64-dirty/notes/SpecDuke2/oracle-duke")
PIC_OUT = os.path.join(dd.FIX, "pic")
PIC_MANIFEST = os.path.join(dd.FIX, "manifest", "pic.json")
PIC_TMP = os.path.join(dd.WORK, "tmp", "SpecDuke2", "pic-runs")
RPG = 2605        # the rocket, as `atwith` of a wall hit
EYE = 40 << 8     # the pose's eye above the floor
OPEN = 1 << 29    # the open (use) bit of the input packet
FIRE = 1 << 2
SIZES = ((320, 200), (640, 480))

SE, MIRROR, FOFTILE = 1, 560, 13
VIEWSCREENS = (499, 502)
CAMERAS = (621, 622, 623, 624, 625)
CAMERAPOLE = 554
CLOUDYOCEAN, CLOUDYSKIES, MOONSKY1, BIGORBIT1, LA = 78, 79, 80, 84, 89
FLOORSLIME = (200, 201, 202)
SKY_OFFSETS = {MOONSKY1: {6: 1, 1: 2, 4: 2, 2: 3}, BIGORBIT1: {5: 1, 6: 2, 7: 3, 2: 4},
               LA: {0: 1, 1: 2, 2: 1, 3: 3, 4: 4, 5: 0, 6: 2, 7: 3}}
NAMED_TILES = {"mirror": 560, "mirror broken": 70, "fof": 13, "viewscreen": 502, "viewscreen 2": 499,
               "camera": 621, "static": 351, "crosshair": 2523, "status bar": 2462, "frag bar": 2465,
               "view border": 3250, "view border corner": 3251, "border fill": 1141, "health box": 30,
               "ammo box": 31, "inventory box": 33, "cam corner": 2482, "cam corner 2": 2483, "cam light": 2484,
               "scuba mask": 2581, "loogie": 1637, "text story": 3280, "f1 help": 2445}


def inside(m, x, y, s):
    """Build's point-in-sector rule: odd crossings of the sector's walls."""
    sec = m.sectors[s]
    c = 0
    for w in range(sec.wallptr, sec.wallptr + sec.wallnum):
        a, b = m.walls[w], m.walls[m.walls[w].point2]
        y1, y2 = a.y - y, b.y - y
        if (y1 ^ y2) < 0:
            x1, x2 = a.x - x, b.x - x
            if (x1 ^ x2) >= 0:
                c ^= x1
            else:
                c ^= (x1 * y2 - x2 * y1) ^ y2
    return (c >> 31) & 1


def interior_point(m, s):
    """A point strictly inside sector s: midpoint of a wall nudged inward, tested."""
    sec = m.sectors[s]
    for w in range(sec.wallptr, sec.wallptr + sec.wallnum):
        a, b = m.walls[w], m.walls[m.walls[w].point2]
        mx, my = (a.x + b.x) // 2, (a.y + b.y) // 2
        dx, dy = b.x - a.x, b.y - a.y
        n = max(abs(dx), abs(dy)) or 1
        for k in (1, 4, 16):
            px, py = mx - dy * k // n, my + dx * k // n  # the inside is on the right of a wall (y down)
            if inside(m, px, py, s):
                return px, py
    return None


def bbox(m, s):
    sec = m.sectors[s]
    xs = [m.walls[w].x for w in range(sec.wallptr, sec.wallptr + sec.wallnum)]
    ys = [m.walls[w].y for w in range(sec.wallptr, sec.wallptr + sec.wallnum)]
    return min(xs), min(ys), max(xs), max(ys)


def overlaps(m):
    """Sectors that share floor area in x, y with another sector (a stacked room)."""
    boxes = [bbox(m, s) for s in range(len(m.sectors))]
    stacked = set()
    for s in range(len(m.sectors)):
        p = interior_point(m, s)
        if p is None:
            continue
        for t in range(len(m.sectors)):
            if t == s:
                continue
            b = boxes[t]
            if b[0] < p[0] < b[2] and b[1] < p[1] < b[3] and inside(m, p[0], p[1], t):
                stacked.add(s)
                stacked.add(t)
    return stacked


def survey():
    g = dd.Grp()
    tot = collections.Counter()
    se_lotags = collections.Counter()
    se_maps = collections.defaultdict(set)
    print("map sectors walls sprites mirrors fof_se viewscreens cameras clouds water slime stacked")
    for name, m in dd.maps(g):
        mir = sum(1 for w in m.walls if w.overpicnum == MIRROR and (w.cstat & 32) and w.nextsector >= 0)
        fof = sum(1 for sp in m.sprites if sp.picnum == SE and 40 <= sp.lotag <= 45)
        vs = sum(1 for sp in m.sprites if sp.picnum in VIEWSCREENS)
        cam = sum(1 for sp in m.sprites if sp.picnum in CAMERAS)
        clouds = sum(1 for s in m.sectors if (s.ceilingstat & 1) and s.ceilingpicnum == CLOUDYSKIES)
        water = sum(1 for s in m.sectors if s.lotag == 2)
        slime = sum(1 for s in m.sectors if s.ceilingpicnum in FLOORSLIME)
        st = len(overlaps(m))
        for sp in m.sprites:
            if sp.picnum == SE:
                se_lotags[sp.lotag] += 1
                se_maps[sp.lotag].add(name)
        row = dict(mirrors=mir, fof=fof, vs=vs, cam=cam, clouds=clouds, water=water, slime=slime, stacked=st,
                   sectors=len(m.sectors), walls=len(m.walls), sprites=len(m.sprites))
        for k, v in row.items():
            tot[k] += v
            if v:
                tot[k + "_maps"] += 1
        print(name, len(m.sectors), len(m.walls), len(m.sprites), mir, fof, vs, cam, clouds, water, slime, st)
    print("totals", dict(tot))
    print("SE lotags (count, maps):", {k: (se_lotags[k], len(se_maps[k])) for k in sorted(se_lotags)})
    fl = [0]
    for name, m in dd.maps(g):
        fl[0] += sum(1 for s in m.sectors if s.floorpicnum == FOFTILE or s.ceilingpicnum == FOFTILE)
    print("sectors showing tile 13:", fl[0])


def sky():
    g = dd.Grp()
    art = dd.Art(g)
    print("map last_parallax_ceiling tile pskyoff(8) yscale_if_new_game tiles_used")
    for name, m in dd.maps(g):
        par = [s.ceilingpicnum for s in m.sectors if s.ceilingstat & 1]
        if not par:
            print(name, "none")
            continue
        last = par[-1]
        offs = [SKY_OFFSETS.get(last, {}).get(k, 0) for k in range(8)]
        scale = 65536 if CLOUDYOCEAN in par else (17408 if last == LA else 32768)
        used = sorted(set(par))
        print(name, last, art.size(last), offs, scale, used)


def tiles():
    art = dd.Art()
    for k, t in NAMED_TILES.items():
        print("%-20s %5d size %s offsets %s anim %s" % (k, t, art.size(t), art.offsets(t), art.anim(t)))
    for name, first, n in (("digital numbers", 2472, 10), ("three-by-five", 3010, 12), ("inventory icons", 2458, 14)):
        print(name, [(first + i, art.size(first + i)) for i in range(n)])


def palettes():
    """PALETTE.DAT and LOOKUP.DAT: base palette, shade count, lookups, the five extra palettes."""
    import hashlib
    g = dd.Grp()
    pal = dd.read_file("PALETTE.DAT", g)
    base = pal[:768]
    shades = int.from_bytes(pal[768:770], "little")
    print("PALETTE.DAT bytes", len(pal), "shades", shades, "translucency bytes", len(pal) - 770 - shades * 256,
          "max channel", max(base))

    def mean(p):
        return tuple(round(sum(p[i * 3 + c] for i in range(256)) * 4 / 256, 1) for c in range(3))
    print("base mean RGB (x4)", mean(base))
    lk = dd.read_file("LOOKUP.DAT", g)
    n = lk[0]
    p = 1
    idx = []
    for _ in range(n):
        idx.append(lk[p])
        p += 257
    print("LOOKUP.DAT bytes", len(lk), "lookups", n, "pal numbers", idx)
    for k, name in enumerate(("water", "slime", "title", "3D Realms", "ending")):
        q = lk[p + 768 * k:p + 768 * (k + 1)]
        print("%-10s mean RGB (x4) %s sha1 %s max %d" % (name, mean(q), hashlib.sha1(q).hexdigest()[:12], max(q)))
        if k < 2:
            fit(base, q, name)
    print("trailing bytes", len(lk) - p - 5 * 768)


def fit(base, pal, name):
    """Best blended rectangle out = (1 - a) base + a C over the 256 entries (8-bit units), and the error without it."""
    b = [v * 4 for v in base]
    t = [v * 4 for v in pal]
    best = None
    for a256 in range(0, 257, 4):
        a = a256 / 256
        if a == 0:
            c = (0, 0, 0)
        else:
            c = tuple(min(255, max(0, round(sum(t[i * 3 + ch] - (1 - a) * b[i * 3 + ch] for i in range(256)) / 256 / a)))
                      for ch in range(3))
        err = sum(((1 - a) * b[i * 3 + ch] + a * c[ch] - t[i * 3 + ch]) ** 2 for i in range(256) for ch in range(3))
        rms = (err / 768) ** 0.5
        if best is None or rms < best[0]:
            best = (rms, a256, c)
        if a256 == 0:
            none = rms
    print("  %s rectangle: colour %s alpha %d/256 rms %.1f (no correction %.1f)" % (name, best[2], best[1], best[0], none))


def write_png(path, w, h, rgb_rows):
    """rgb_rows: h byte strings of 3 * w bytes."""
    import struct as st
    import zlib

    def chunk(tag, data):
        c = st.pack(">I", len(data)) + tag + data
        return c + st.pack(">I", zlib.crc32(tag + data) & 0xffffffff)
    raw = b"".join(b"\0" + r for r in rgb_rows)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", st.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def png(pix, pal, w, h, out):
    """An oracle picture (.pix, 8-bit indices; .rgb/.frgb, 256 x 8-bit RGB) as a PNG."""
    w, h = int(w), int(h)
    p = open(pix, "rb").read()
    c = open(pal, "rb").read()
    lut = [c[3 * i:3 * i + 3] for i in range(256)]
    write_png(out, w, h, [b"".join(lut[v] for v in p[y * w:(y + 1) * w]) for y in range(h)])


# ---------------------------------------------------------------- picture fixtures

def mirror_pose(m, w, dist=768):
    """In front of mirror wall w, facing it, eye 40 units above the floor of the wall's sector."""
    a, b = m.walls[w], m.walls[m.walls[w].point2]
    mx, my = (a.x + b.x) // 2, (a.y + b.y) // 2
    dx, dy = b.x - a.x, b.y - a.y
    n = max(abs(dx), abs(dy))
    x, y = mx - dy * dist // n, my + dx * dist // n   # the sector is on the right of the wall (y down)
    s = m.wallsect[w]
    import math
    ang = int(round(math.atan2(my - y, mx - x) * 1024 / math.pi)) & 2047
    return x, y, m.sectors[s].floorz - EYE, ang, s


def front_pose(m, i, dist=512):
    """In front of wall sprite i (along its `ang`), facing it."""
    import math
    sp = m.sprites[i]
    x = sp.x + int(dist * math.cos(sp.ang * math.pi / 1024))
    y = sp.y + int(dist * math.sin(sp.ang * math.pi / 1024))
    secs = [t for t in range(len(m.sectors)) if inside(m, x, y, t)]
    s = secs[0]
    return x, y, m.sectors[s].floorz - EYE, (sp.ang + 1024) & 2047, s


def pic_jobs(tmp):
    """{set: [(job name, lines)]}; input files are written into tmp."""
    g = dd.Grp()
    e1l1 = dd.Map(g.read("E1L1.MAP"))
    tap = os.path.join(tmp, "open.txt")
    with open(tap, "w") as f:
        f.write("1 0 0 0 0 %d\n1 0 0 0 0 0\n1 0 0 0 0 %d\n" % (OPEN, OPEN))
    shot = os.path.join(tmp, "fire.txt")
    with open(shot, "w") as f:
        f.write("25 0 0 0 0 %d\n10 0 0 0 0 0\n" % FIRE)
    sx, sy, sa, ss = e1l1.x, e1l1.y, e1l1.ang, e1l1.sect
    mx, my, mz, ma, ms = mirror_pose(e1l1, 355)
    vx, vy, vz, va, vs = front_pose(e1l1, 608)
    start = ["skill 3", "god 1"]
    jobs = collections.OrderedDict()
    a = start + ["map 1 1", "viewstate start"]
    for w, h in SIZES:
        a.append("picplayer start-%dx%d %d %d" % (w, h, w, h))
    for ssz in (0, 4, 8, 12):
        a.append("pic2d hud-s%d-320x200 320 200 %d" % (ssz, ssz))
    for hz in (100, 200, 299):
        for w, h in SIZES:
            a.append("pic sky-h%d-%dx%d %d %d %d %d f%d %d %d %d" % (hz, w, h, w, h, sx, sy, EYE, sa, hz, ss))
    for w, h in SIZES:
        a.append("pic mirror-%dx%d %d %d %d %d f%d %d 100 %d" % (w, h, w, h, mx, my, EYE, ma, ms))
    a += ["place %d %d %d %d 100 %d" % (mx, my, mz, ma, ms), "viewstate mirror", "hitwall 355 %d" % RPG]
    for w, h in SIZES:
        a.append("pic mirror-broken-%dx%d %d %d %d %d f%d %d 100 %d" % (w, h, w, h, mx, my, EYE, ma, ms))
    a.append("viewstate mirror-broken")
    jobs["e1l1"] = [("main", a)]
    b = start + ["map 1 1", "place %d %d %d %d 100 %d" % (vx, vy, vz, va, vs), "viewstate screen-before",
                 "input %s" % tap, "run 1", "viewstate open-1", "run 3", "viewstate camera",
                 "picplayer camera-320x200 320 200", "pic2d camera-hud-320x200 320 200 8",
                 "place %d %d %d %d 100 %d" % (vx, vy, vz, va, vs), "run 30", "viewstate screen-near",
                 "pic2d screen-320x200 320 200 8", "viewstate screen-drawn", "dumptile screen-tile 9211"]
    jobs["e1l1"].append(("screen", b))
    c = start + ["map 1 1", "input %s" % shot, "run 24", "viewstate shot-24", "run 1", "viewstate shot-25",
                 "pic2d shot-320x200 320 200 8", "viewstate shot-after"]
    jobs["e1l1"].append(("shot", c))
    c = start + ["map 1 1", "input %s" % shot, "run 35", "viewstate nodraw-35",
                 "pic2d nodraw-320x200 320 200 8", "viewstate nodraw-after"]
    jobs["e1l1"].append(("nodraw", c))
    jobs["e2l1"] = [("main", start + ["map 2 1", "viewstate start"] +
                     ["pic sky-h299-%dx%d %d %d %d %d f%d %d 299 %d" % (w, h, w, h, *_start(g, "E2L1"), EYE, *_start_as(g, "E2L1"))
                      for w, h in SIZES])]
    jobs["e4l9"] = [("carry", start + ["map 4 9", "viewstate e4l9", "nextmap 4 10", "viewstate e4l10-after-e4l9",
                                       "picplayer e4l10-after-e4l9-320x200 320 200"]),
                    ("fresh", start + ["map 4 10", "viewstate e4l10-new-game", "picplayer e4l10-new-game-320x200 320 200"])]
    jobs["e4l1"] = [("clouds", start + ["map 4 1", "run 30", "viewstate clouds-0", "pic2d clouds-a-320x200 320 200 8",
                                        "viewstate clouds-1", "run 8", "pic2d clouds-b-320x200 320 200 8",
                                        "viewstate clouds-2"])]
    return jobs


def _start(g, name):
    m = dd.Map(g.read(name + ".MAP"))
    return m.x, m.y


def _start_as(g, name):
    m = dd.Map(g.read(name + ".MAP"))
    return m.ang, m.sect


def pics(out=None):
    """Run the picture jobs into fixtures/duke/pic/<set>/ (PNG per picture, .view, .pose, .tile)."""
    out = out or PIC_OUT
    os.makedirs(PIC_TMP, exist_ok=True)
    tmp = os.path.join(PIC_TMP, "run-%d" % os.getpid())
    os.makedirs(tmp, exist_ok=True)
    man = dict(oracle=dd.vault_build_info(VAULT), data=dict(grp_sha256=dd.sha256_file(os.path.join(dd.DATA, "DUKE3D.GRP"))),
               layout="docs/specs/duke-view.md 14", sets={})
    try:
        for st, jl in pic_jobs(tmp).items():
            dst = os.path.join(out, st)
            os.makedirs(dst, exist_ok=True)
            for name, lines in jl:
                d = os.path.join(tmp, st, name)
                ok, _ = dd.run_job(lines, d, "dview-%s-%s" % (st, name), VAULT)
                if not ok:
                    raise SystemExit("view.py: job %s/%s ended" % (st, name))
                for fn in sorted(os.listdir(d)):
                    base, ext = os.path.splitext(fn)
                    src = os.path.join(d, fn)
                    if ext == ".pix":
                        w, h = (int(v) for v in base.rsplit("-", 1)[1].split("x"))
                        png(src, os.path.join(d, base + ".rgb"), w, h, os.path.join(dst, base + ".png"))
                        if os.path.exists(os.path.join(d, base + ".frgb")):
                            png(src, os.path.join(d, base + ".frgb"), w, h, os.path.join(dst, base + "-tinted.png"))
                    elif ext in (".view", ".pose", ".tile", ".rgb"):
                        shutil.copyfile(src, os.path.join(dst, fn))
        for st in sorted(os.listdir(out)):
            files = {}
            for fn in sorted(os.listdir(os.path.join(out, st))):
                p = os.path.join(out, st, fn)
                files[fn] = dict(bytes=os.path.getsize(p), sha256=dd.sha256_file(p))
            man["sets"][st] = files
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    if out == PIC_OUT:
        os.makedirs(os.path.dirname(PIC_MANIFEST), exist_ok=True)
        with open(PIC_MANIFEST, "w") as f:
            json.dump(man, f, indent=1, sort_keys=True)
            f.write("\n")
    return man


def pics_verify():
    """Capture again into scratch and compare every file with the fixtures."""
    scratch = os.path.join(PIC_TMP, "verify-%d" % os.getpid())
    try:
        b = pics(scratch)["sets"]
        a = json.load(open(PIC_MANIFEST))["sets"]
        bad = [(s, f) for s in a for f in a[s] if b.get(s, {}).get(f) != a[s][f]]
        bad += [(s, f) for s in b for f in b[s] if f not in a.get(s, {})]
        for s, f in bad:
            print("DIFFERENT %s/%s" % (s, f))
        print("pictures: %d files, %d differ" % (sum(len(v) for v in a.values()), len(bad)))
    finally:
        shutil.rmtree(scratch, ignore_errors=True)


def read_png(path):
    """(w, h, rows of RGB triples) of an 8-bit RGB PNG written by write_png."""
    import struct as st
    import zlib
    b = open(path, "rb").read()
    pos, idat, w, h = 8, b"", 0, 0
    while pos < len(b):
        n = st.unpack(">I", b[pos:pos + 4])[0]
        tag, c = b[pos + 4:pos + 8], b[pos + 8:pos + 8 + n]
        if tag == b"IHDR":
            w, h = st.unpack(">II", c[:8])
        elif tag == b"IDAT":
            idat += c
        pos += 12 + n
    raw = zlib.decompress(idat)
    return w, h, [[raw[y * (3 * w + 1) + 1 + 3 * x:y * (3 * w + 1) + 4 + 3 * x] for x in range(w)] for y in range(h)]


def skyshift():
    """Rows the picture moves down between horiz 100 and 200 / 299 (pic/e1l1/sky-*), against the rule
    shift = (rows per horiz unit) * (horiz - 100) * parallaxyscale / 65536 with the map's scale."""
    d = os.path.join(PIC_OUT, "e1l1")
    scale = 17408
    for size, per in (("320x200", 1.0), ("640x480", 2.4)):
        w, h, a = read_png(os.path.join(d, "sky-h100-%s.png" % size))
        for hz in (200, 299):
            _, _, b = read_png(os.path.join(d, "sky-h%d-%s.png" % (hz, size)))
            best = None
            for s in range(h // 2):
                m = sum(a[y - s][x] == b[y][x] for y in range(s, h) for x in range(0, w, 2))
                if best is None or m > best[1]:
                    best = (s, m)
            print("%s horiz %d: best shift %d rows (predicted %.2f)" % (size, hz, best[0],
                                                                         per * (hz - 100) * scale / 65536))


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "png":
        png(*sys.argv[2:])
    else:
        {"survey": survey, "sky": sky, "tiles": tiles, "palettes": palettes, "pics": pics,
         "verify": pics_verify, "skyshift": skyshift}[sys.argv[1] if len(sys.argv) > 1 else "survey"]()
