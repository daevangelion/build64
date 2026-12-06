#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Shadow Warrior view facts and picture fixtures (dirty side only; enters the
vault through `podman unshare`). For docs/specs/sw-view.md and sw-cook.md.

  view.py survey             data facts over the map files of the three games
                             (openings, view markers, overrides, mirrors and
                             cameras, skies, voxel and lock scripts, slab sprites)
  view.py shift              the map-start group shift of every map, the second-pass
                             check, and the shifted world against the tick-0
                             snapshots of fixtures/sw
  view.py pics [--oracle D]  posed pictures (job commands `pic`, patch 0010) of the
                             sets in PICS -> $B64_WORK/fixtures/sw/pic/<set>/ and
                             manifest/pic.json, with the world they were drawn from
                             (snapshot at the same map start, before any picture) in
                             snap/<set>/pic-t0.snap; D (default ~/.build64-dirty/oracle-sw)
                             is a built oracle tree carrying patches 0001, 0002 and 0010
  view.py check              re-read the picture fixtures against the manifest
  view.py sky                the sky's vertical shift against the world's on the
                             sky pictures

Readers: GRP, ART headers, version-7 MAP files (layouts of the Build engine's
public format notes); snapshots through swfix.py.
"""
import collections
import copy
import hashlib
import json
import os
import shutil
import struct
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import capture  # noqa: E402
import swfix  # noqa: E402

WORK = capture.WORK
DATA = capture.DATA
FIX = capture.FIX
TMP = os.path.join(WORK, "tmp", "oracle-sw-view")

ST1 = 2307
OPEN, OPEN2, PLACE, PLACE2 = 2356, 2357, 341, 342
MIRROR, MIRRORLABEL, CAMSPRITE = 340, 6000, 3830
TAG = dict(bound_base=202, bound_offset=203, thru_ceiling=120, thru_floor=121, level1=110, level6=115,
           override=136, slope_dont_draw=99, parallax_level=46, plax_glob_z=90, mirror_cam=1000,
           warp_copy1=87, warp_copy2=88)
MAGIC_MIRROR_LOTAG = 306

SECF = ("wallptr", "wallnum", "ceilingz", "floorz", "ceilingstat", "floorstat", "ceilingpicnum", "ceilingheinum",
        "ceilingshade", "ceilingpal", "ceilingxpanning", "ceilingypanning", "floorpicnum", "floorheinum",
        "floorshade", "floorpal", "floorxpanning", "floorypanning", "visibility", "filler", "lotag", "hitag", "extra")
WALF = ("x", "y", "point2", "nextwall", "nextsector", "cstat", "picnum", "overpicnum", "shade", "pal", "xrepeat",
        "yrepeat", "xpanning", "ypanning", "lotag", "hitag", "extra")
SPRF = ("x", "y", "z", "cstat", "picnum", "shade", "pal", "clipdist", "filler", "xrepeat", "yrepeat", "xoffset",
        "yoffset", "sectnum", "statnum", "ang", "owner", "xvel", "yvel", "zvel", "lotag", "hitag", "extra")
SECS, WALS, SPRS = "<hhiihhhhbBBBhhbBBBBBhhh", "<iihhhhhhbBBBBBhhh", "<iiihhbBBBBBbbhhhhhhhhhh"


def die(msg):
    sys.stderr.write("view.py: %s\n" % msg)
    sys.exit(1)


# ---------------------------------------------------------------- data

def grp(path):
    f = open(path, "rb").read()
    if f[:12] != b"KenSilverman":
        die("%s: not a GRP file" % path)
    n = struct.unpack_from("<I", f, 12)[0]
    off, d = 16 + 16 * n, {}
    for i in range(n):
        name, size = struct.unpack_from("<12sI", f, 16 + 16 * i)
        d[name.rstrip(b"\0").decode("latin1").upper()] = f[off:off + size]
        off += size
    return d


def loose(path):
    return {fn.upper(): open(os.path.join(path, fn), "rb").read() for fn in os.listdir(path)
            if os.path.isfile(os.path.join(path, fn))}


_games = {}


def game_files(game):
    """{NAME: bytes} of a game's files: sw SW.GRP; wt WT.GRP; td SW.GRP with dragon/ over it."""
    if game not in _games:
        if game == "wt":
            _games[game] = grp(os.path.join(DATA, "WT.GRP"))
        else:
            d = dict(game_files("sw")) if game == "td" else grp(os.path.join(DATA, "SW.GRP"))
            if game == "td":
                d.update(loose(os.path.join(DATA, "dragon")))
            _games[game] = d
    return _games[game]


def art(game):
    """tile -> (xsize, ysize, picanm) over the game's TILESnnn.ART files."""
    t = {}
    files = game_files(game)
    for k in sorted(files):
        if not (k.startswith("TILES") and k.endswith(".ART")):
            continue
        a = files[k]
        _, _, s, e = struct.unpack_from("<4i", a, 0)
        n = e - s + 1
        xs = struct.unpack_from("<%dh" % n, a, 16)
        ys = struct.unpack_from("<%dh" % n, a, 16 + 2 * n)
        pa = struct.unpack_from("<%dI" % n, a, 16 + 4 * n)
        for i in range(n):
            t[s + i] = (xs[i], ys[i], pa[i])
    return t


def parse_map(b, name):
    ver, x, y, z, ang, sect = struct.unpack_from("<iiiihh", b, 0)
    if ver != 7:
        die("%s: map version %d" % (name, ver))
    o = 20
    tables = []
    for fields, fmt in ((SECF, SECS), (WALF, WALS), (SPRF, SPRS)):
        n = struct.unpack_from("<H", b, o)[0]
        o += 2
        size = struct.calcsize(fmt)
        tables.append([dict(zip(fields, struct.unpack_from(fmt, b, o + size * i))) for i in range(n)])
        o += size * n
    if o != len(b):
        die("%s: %d bytes after the sprites" % (name, len(b) - o))
    return dict(start=[x, y, z, ang, sect], S=tables[0], W=tables[1], P=tables[2])


def maps():
    """{'game:FILE.MAP': map} of every map file of the three games (td: its own 16)."""
    out = {}
    for game in ("sw", "wt"):
        for k, v in game_files(game).items():
            if k.endswith(".MAP"):
                out["%s:%s" % (game, k)] = parse_map(v, k)
    for k, v in loose(os.path.join(DATA, "dragon")).items():
        if k.endswith(".MAP"):
            out["td:%s" % k] = parse_map(v, k)
    return out


def sector_of_wall(S, w):
    for s, sec in enumerate(S):
        if sec["wallptr"] <= w < sec["wallptr"] + sec["wallnum"]:
            return s
    return -1


# ---------------------------------------------------------------- the group shift

def combine(m):
    """The map-start group shift (docs/specs/sw-cook.md 2) applied to m in place.
    Returns (markers {lotag: sprite}, groups [dict])."""
    S, W, P = m["S"], m["W"], m["P"]
    bound = {}
    # the game walks status list 0, which after the load holds the sprites in
    # descending index order; a later marker of the same lotag replaces an earlier
    for i in range(len(P) - 1, -1, -1):
        sp = P[i]
        if sp["statnum"] == 0 and sp["picnum"] == ST1 and sp["hitag"] in (TAG["bound_base"], TAG["bound_offset"]):
            if not 0 <= sp["lotag"] < 32:
                die("bound marker %d: lotag %d" % (i, sp["lotag"]))
            bound[sp["lotag"]] = i
    groups, base = [], 0
    for lt in range(32):
        if lt not in bound:
            continue
        o = P[bound[lt]]
        if o["hitag"] == TAG["bound_base"]:
            base = lt
            continue
        if base not in bound:
            die("bound marker lotag %d: no base marker at lotag %d" % (lt, base))
        b = P[bound[base]]
        dx, dy = b["x"] - o["x"], b["y"] - o["y"]
        lst, k = [o["sectnum"]], 0
        while k < len(lst):
            s = lst[k]
            k += 1
            for w in range(S[s]["wallptr"], S[s]["wallptr"] + S[s]["wallnum"]):
                W[w]["x"] += dx
                W[w]["y"] += dy
                ns = W[w]["nextsector"]
                if ns >= 0 and ns not in lst:
                    lst.append(ns)
        members = set(lst)
        nspr = 0
        for sp in P:
            if sp["sectnum"] in members:
                sp["x"] += dx
                sp["y"] += dy
                nspr += 1
        moved_start = m["start"][4] in members
        if moved_start:
            m["start"][0] += dx
            m["start"][1] += dy
        groups.append(dict(lotag=lt, base_lotag=base, base_sprite=bound[base], offset_sprite=bound[lt], dx=dx, dy=dy,
                           sectors=len(lst), walls=sum(S[s]["wallnum"] for s in lst), sprites=nspr,
                           start_moved=moved_start, base_in_group=b["sectnum"] in members))
    return bound, groups


def cmd_shift():
    allm = maps()
    print("map: groups (lotag dx dy sectors walls sprites start), second pass moves anything")
    nmaps = ngroups = 0
    for name in sorted(allm):
        m = copy.deepcopy(allm[name])
        bound, groups = combine(m)
        if not bound:
            continue
        m2 = copy.deepcopy(m)
        _, again = combine(m2)
        nmaps += 1
        ngroups += len(groups)
        print("%-18s markers %d second-pass-moves %s" % (name, len(bound), any(g["dx"] or g["dy"] for g in again)))
        for g in groups:
            print("    lotag %2d base %2d dx %7d dy %7d sectors %3d walls %4d sprites %4d start %d base-in-group %d" %
                  (g["lotag"], g["base_lotag"], g["dx"], g["dy"], g["sectors"], g["walls"], g["sprites"],
                   g["start_moved"], g["base_in_group"]))
    print("%d maps with markers, %d groups" % (nmaps, ngroups))
    # against the oracle's tick-0 snapshots
    for setname, key in (("swbullet", "sw:$BULLET.MAP"), ("wtwhirl", "wt:$WHIRL.MAP"), ("tdwhirl", "td:$WHIRL.MAP"),
                         ("dmtank", "sw:TANK.MAP")):
        run = "duel" if setname == "dmtank" else "walk"
        path = os.path.join(FIX, "snap", setname, run + "-t0.snap")
        h, live, S, W, P = read_snap_tables(path)
        m0 = allm[key]
        m = copy.deepcopy(m0)
        bound, _ = combine(m)
        moved = [w for w in range(len(m0["W"])) if (m0["W"][w]["x"], m0["W"][w]["y"]) != (m["W"][w]["x"], m["W"][w]["y"])]
        moved_ok = sum(1 for w in moved if (m["W"][w]["x"], m["W"][w]["y"]) == (W[w]["x"], W[w]["y"]))
        rest = [w for w in range(len(W)) if w not in set(moved) and (m0["W"][w]["x"], m0["W"][w]["y"]) != (W[w]["x"], W[w]["y"])]
        rest_sects = sorted({sector_of_wall(m0["S"], w) for w in rest})
        mspr = [i for i in range(len(m0["P"])) if (m0["P"][i]["x"], m0["P"][i]["y"]) != (m["P"][i]["x"], m["P"][i]["y"])]
        same = [i for i in mspr if P[i]["statnum"] < 1024 and P[i]["picnum"] == m["P"][i]["picnum"]]
        same_xy = sum(1 for i in same if (P[i]["x"], P[i]["y"]) == (m["P"][i]["x"], m["P"][i]["y"]))
        markers_live = [i for i in bound.values() if P[i]["statnum"] < 1024 and P[i]["picnum"] == ST1 and
                        P[i]["hitag"] in (TAG["bound_base"], TAG["bound_offset"])]
        print("%s t0: walls shifted %d, equal to the snapshot %d; other walls differing %d (sectors %s); "
              "sprites shifted %d, still the same picture %d, equal %d; markers still live %d" %
              (setname, len(moved), moved_ok, len(rest), rest_sects[:12], len(mspr), len(same), same_xy,
               len(markers_live)))


def read_snap_tables(path):
    d = open(path, "rb").read()
    h, live = swfix.read_snap(d, path)
    o = 4 + 19 * 4
    ns, nw, npool = h["numsectors"], h["numwalls"], h["pool"]
    S = [dict(zip(SECF, struct.unpack_from(SECS, d, o + 40 * i))) for i in range(ns)]
    o += 40 * ns
    W = [dict(zip(WALF, struct.unpack_from(WALS, d, o + 32 * i))) for i in range(nw)]
    o += 32 * nw
    P = [dict(zip(SPRF, struct.unpack_from(SPRS, d, o + 44 * i))) for i in range(npool)]
    return h, live, S, W, P


# ---------------------------------------------------------------- survey

def mirrors_of(m):
    S, W, P = m["S"], m["W"], m["P"]
    out, n = [], 0
    for i, w in enumerate(W):
        s = w["nextsector"]
        if s >= 0 and w["overpicnum"] == MIRROR and w["cstat"] & 32:
            if S[s]["floorstat"] & 1:
                out.append(dict(wall=i, skipped=True))
                continue
            rec = dict(wall=i, n=n, behind=s, magic=w["lotag"] == MAGIC_MIRROR_LOTAG, tv=False, cams=0, campics=0)
            if rec["magic"]:
                cams = [j for j, sp in enumerate(P) if sp["hitag"] == TAG["mirror_cam"] and sp["lotag"] == w["hitag"]]
                rec["cams"] = len(cams)
                rec["tv"] = any(P[j]["extra"] & 64 for j in cams)  # SPRX_BOOL1
                rec["campics"] = sum(1 for sp in P if CAMSPRITE <= sp["picnum"] < CAMSPRITE + 8 and
                                     sp["hitag"] == w["hitag"])
            out.append(rec)
            n += 1
    return out


def cmd_survey():
    allm = maps()
    arts = {g: art(g) for g in ("sw", "wt", "td")}
    print("tiles: " + "; ".join("%s %s" % (g, " ".join("%d=%dx%d" % (t, *arts[g].get(t, (-1, -1, 0))[:2])
                                                       for t in (PLACE, PLACE2, OPEN, OPEN2, MIRROR, CAMSPRITE,
                                                                 MIRRORLABEL)))
                                for g in arts))
    tot = collections.Counter()
    for name in sorted(allm):
        m = copy.deepcopy(allm[name])
        bound, _ = combine(m)
        S, W, P = m["S"], m["W"], m["P"]
        st1 = [(i, sp) for i, sp in enumerate(P) if sp["picnum"] == ST1 and i not in bound.values()]
        thru = collections.defaultdict(dict)
        for i, sp in st1:
            if sp["hitag"] in (TAG["thru_ceiling"], TAG["thru_floor"]):
                thru[sp["lotag"]][sp["hitag"]] = sp
        pairs = {lt: d for lt, d in thru.items() if len(d) == 2}
        disp = sorted((lt, d[121]["x"] - d[120]["x"], d[121]["y"] - d[120]["y"]) for lt, d in pairs.items())
        levels = [(sp["hitag"], sp["lotag"], sp["ang"], sp["sectnum"]) for i, sp in st1
                  if TAG["level1"] <= sp["hitag"] <= TAG["level6"]]
        level_lotags = {lt for _, lt, a, _ in levels if a != 1536}
        fafsects = {s for *_, s in levels} | {sp["sectnum"] for d in thru.values() for sp in d.values()}
        surf = collections.Counter()
        for s, sec in enumerate(S):
            for k in ("ceiling", "floor"):
                p = sec[k + "picnum"]
                if p in (PLACE, PLACE2, OPEN, OPEN2):
                    surf["%s %d %s" % (k, p, "faf" if s in fafsects else "plain")] += 1
        walls = collections.Counter(w["picnum"] for w in W if w["picnum"] in (PLACE, PLACE2, OPEN, OPEN2))
        overs = [sp for i, sp in st1 if sp["hitag"] == TAG["override"]]
        slope = sum(1 for i, sp in st1 if sp["hitag"] == TAG["slope_dont_draw"])
        warpc = sum(1 for i, sp in st1 if sp["hitag"] in (TAG["warp_copy1"], TAG["warp_copy2"]))
        mir = [r for r in mirrors_of(allm[name]) if not r.get("skipped")]
        plx = [(sp["lotag"], sp["ang"]) for i, sp in st1 if sp["hitag"] == TAG["parallax_level"]]
        glz = [(sp["lotag"], sp["clipdist"]) for i, sp in st1 if sp["hitag"] == TAG["plax_glob_z"]]
        sky = collections.Counter(sec[k + "picnum"] for sec in S for k in ("ceiling", "floor")
                                  if sec[k + "stat"] & 1 and sec[k + "picnum"] not in (PLACE, OPEN))
        slab = sum(1 for sp in allm[name]["P"] if sp["cstat"] & 48 == 48)
        print("%s" % name)
        print("    openings %s walls %s" % (dict(sorted(surf.items())), dict(sorted(walls.items()))))
        print("    view pairs %s unpaired %s level sprites %d (lotags pointing down %s) overrides %d %s "
              "slope-dont-draw %d warp-copy %d" %
              (disp, sorted(lt for lt in thru if lt not in pairs), len(levels), sorted(level_lotags), len(overs),
               sorted(collections.Counter((sp["lotag"], sp["clipdist"], (sp["zvel"] >> 8) & 255) for sp in overs)
                      .items()), slope, warpc))
        print("    mirrors %d (magic %d, tv %d) sky sprites %s glob-z %s sky tiles %s slab sprites %d" %
              (len(mir), sum(r["magic"] for r in mir), sum(r["tv"] for r in mir), plx, glz,
               {t: (n, arts[name[:2]].get(t, (-1, -1))[:2]) for t, n in sorted(sky.items())}, slab))
        tot["maps"] += 1
        tot["mirrors"] += len(mir)
        tot["magic"] += sum(r["magic"] for r in mir)
        tot["tv"] += sum(r["tv"] for r in mir)
        tot["max_mirrors"] = max(tot["max_mirrors"], len(mir))
        tot["overrides"] += len(overs)
        tot["slab"] += slab
        tot["pairs"] += len(pairs)
        tot["displaced_pairs"] += sum(1 for _, dx, dy in disp if dx or dy)
        tot["sky_scale_set"] += sum(1 for _, a in plx if a > 2048)
    print("totals: %s" % dict(tot))
    for game in ("sw", "wt", "td"):
        files = game_files(game)
        vox = [l.split() for l in files["SWVOXFIL.TXT"].decode("latin1").splitlines() if l.strip() and
               not l.strip().startswith("#")]
        kvx = {}
        for t, n, f in vox:
            b = files[f.upper()]
            kvx[f.upper()] = struct.unpack_from("<7i", b, 0)
        off = [f for f, h in kvx.items() if h[6] != h[3] * 128]
        lock = [l.split() for l in files["SWPLOCK.TXT"].decode("latin1").splitlines() if l.strip() and
                not l.strip().startswith("#")]
        used = collections.Counter()
        for name, m in allm.items():
            if name.startswith(game + ":"):
                for sp in m["P"]:
                    if str(sp["picnum"]) in {t for t, _, _ in vox}:
                        used[bool(sp["cstat"] & 128)] += 1
        print("%s: SWVOXFIL %d lines, voxel numbers %d..%d, %d distinct files, zpivot != zsiz/2 in %d (%s); "
              "map sprites with a voxel tile: centred %d, not centred %d; SWPLOCK %d lines, %d to 6145, "
              "%d to another tile; same scripts as sw: %s" %
              (game, len(vox), min(int(n) for _, n, _ in vox), max(int(n) for _, n, _ in vox), len(kvx), len(off),
               " ".join(sorted(off)), used[True], used[False], len(lock), sum(1 for l in lock if l[1] == "6145"),
               sum(1 for l in lock if l[1] != "6145"),
               files["SWVOXFIL.TXT"] == game_files("sw")["SWVOXFIL.TXT"] and
               files["SWPLOCK.TXT"] == game_files("sw")["SWPLOCK.TXT"]))


# ---------------------------------------------------------------- pictures

# (set, game, map argument, [(pose, tick, x, y, z, ang, horiz, sect) or (pose, tick, "player")], why)
PICS = [
    ("bullet", "sw", "1", [
        ("start", 0, "player"),
        ("water-above", 0, -48640, 61500, 1536, 1536, 0, 238),
        ("water-below", 0, -48640, 61500, 40000, 1536, 200, 149),
        ("mirror", 0, -68992, 42768, 1536, 512, 100, 138),
        ("tvcam", 0, -55040, 59536, 45568, 512, 100, 278),
        ("voxel-key", 0, -62176, 43616, 15872, 512, 60, 400),
        ("voxel-shotgun", 0, -25216, 52112, -3808, 1536, 70, 144),
        ("sky-h100", 0, -70000, 70000, -6656, 1280, 100, 377),
        ("sky-h200", 0, -70000, 70000, -6656, 1280, 200, 377),
        ("sky-h299", 0, -70000, 70000, -6656, 1280, 299, 377),
    ], "Shadow Warrior level 1 ($BULLET.MAP): the pool (view through a floor and a ceiling with a water "
       "override), a wall mirror, a TV camera, voxel pickups, the sky at three pitches"),
    ("tdtank", "td", "6", [
        ("shaft-up", 0, -14336, 512, -14848, 0, 299, 249),
        ("shaft-down", 0, -14336, 512, -68096, 0, 0, 146),
    ], "Twin Dragon level 6 ($TANK.MAP of dragon/): a dry shaft between two levels, from below and from above"),
    ("shrine", "sw", "3", [
        ("window", 0, -52608, -88336, -209408, 1536, 100, 208),
    ], "Shadow Warrior level 3 ($SHRINE.MAP): magic mirror 2 (wall 1628), a window onto another place"),
]
SIZES = ((320, 200), (640, 480))
POSE_COLUMNS = ("file", "tick", "width", "height", "x", "y", "z", "ang", "horiz", "sect", "viewingrange",
                "yxaspect", "visibility", "palette")


def png_indexed(w, h, pix, rgb):
    """PNG, 8 bits, colour type 3, chunks IHDR PLTE IDAT IEND, filter 0 (OF 6)."""
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    raw = b"".join(b"\0" + pix[y * w:(y + 1) * w] for y in range(h))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0)) +
            chunk(b"PLTE", rgb) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def read_png_indexed(data, name):
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        die("%s: not a PNG" % name)
    p, chunks = 8, []
    while p < len(data):
        n = struct.unpack_from(">I", data, p)[0]
        t, body = data[p + 4:p + 8], data[p + 8:p + 8 + n]
        if struct.unpack_from(">I", data, p + 8 + n)[0] != zlib.crc32(t + body) & 0xffffffff:
            die("%s: chunk %s CRC" % (name, t))
        chunks.append((t, body))
        p += 12 + n
    if [t for t, _ in chunks] != [b"IHDR", b"PLTE", b"IDAT", b"IEND"]:
        die("%s: chunks %s" % (name, [t for t, _ in chunks]))
    w, h, depth, ctype, _, _, il = struct.unpack(">IIBBBBB", chunks[0][1])
    if (depth, ctype, il) != (8, 3, 0) or len(chunks[1][1]) != 768:
        die("%s: not 8-bit indexed with a 256-colour palette" % name)
    raw = zlib.decompress(chunks[2][1])
    if len(raw) != h * (w + 1) or any(raw[y * (w + 1)] for y in range(h)):
        die("%s: rows are not filter 0" % name)
    return w, h, b"".join(raw[y * (w + 1) + 1:(y + 1) * (w + 1)] for y in range(h)), chunks[1][1]


def oracle_build(odir):
    txt = capture.vault("cat %s/BUILD.txt" % odir)
    b = {"dir": odir, "patches": {}}
    for line in txt.splitlines():
        k, _, v = line.partition(" ")
        if k == "patch":
            a, c = v.split()
            b["patches"][a] = c
        elif k == "submodule":
            b.setdefault("submodules", {})[v.split()[0]] = v.split()[1]
        else:
            b[k] = v
    b["binary_sha256"] = capture.vault("sha256sum < %s/jfsw/sw" % odir).split()[0]
    pdir = os.path.join(HERE, "..", "patches", "sw")
    repo = {n: capture.sha256_file(os.path.join(pdir, n)) for n in os.listdir(pdir) if n.endswith(".patch")}
    # the pictures need the exporters (0001), the palette (0002) and the picture commands (0010);
    # every patch the oracle carries must be the repository's
    for name, h in b["patches"].items():
        if repo.get(name) != h:
            die("the oracle in %s carries %s, not as in the repository" % (odir, name))
    for prefix in ("0001-", "0002-", "0010-"):
        if not any(n.startswith(prefix) for n in b["patches"]):
            die("the oracle in %s lacks patch %s" % (odir, prefix))
    b["repository_patches_not_built"] = sorted(set(repo) - set(b["patches"]))
    return b


def cmd_pics(odir):
    build = oracle_build(odir)
    files, sets = [], []
    for setname, game, mapsel, poses, why in PICS:
        tmp = tempfile.mkdtemp(dir=os.makedirs(TMP, exist_ok=True) or TMP, prefix=setname + "-")
        lines = ["out %s" % tmp, "map %s" % mapsel, "snapshot pic-t0"]  # before drawing changes the tables
        for pose in poses:
            if pose[0 + 2] != "player" and pose[1] != 0:
                die("%s: only tick-0 poses" % pose[0])
            for w, h in SIZES:
                nm = "%s-%dx%d" % (pose[0], w, h)
                if pose[2] == "player":
                    lines.append("picplayer %s %d %d" % (nm, w, h))
                else:
                    lines.append("pic %s %d %d %d %d %d %d %d %d" % ((nm, w, h) + tuple(pose[2:])))
        job = os.path.join(tmp, "job.txt")
        with open(job, "w") as f:
            f.write("".join(l + "\n" for l in lines))
        capture.vault("sh %s/run-job.sh %s view-%s-%d" % (odir, job, setname, os.getpid()),
                      env={"B64_SW_GAME": game, "B64_WORK": WORK})
        for bad in ("FAILED.txt", "ABORTED.txt"):
            if os.path.exists(os.path.join(tmp, bad)):
                die("%s: %s" % (setname, open(os.path.join(tmp, bad)).read().strip()))
        dest = os.path.join(FIX, "pic", setname)
        if os.path.isdir(dest):
            shutil.rmtree(dest)
        os.makedirs(dest)
        rows, palettes = [], {}
        for pose in poses:
            for w, h in SIZES:
                nm = "%s-%dx%d" % (pose[0], w, h)
                pix = open(os.path.join(tmp, nm + ".pix"), "rb").read()
                rgb = open(os.path.join(tmp, nm + ".rgb"), "rb").read()
                if len(pix) != w * h or len(rgb) != 768:
                    die("%s: sizes" % nm)
                pid = hashlib.sha256(rgb).hexdigest()[:8]
                palettes[pid] = rgb
                with open(os.path.join(dest, nm + ".png"), "wb") as f:
                    f.write(png_indexed(w, h, pix, rgb))
                shutil.copy(os.path.join(tmp, nm + ".view"), os.path.join(dest, nm + ".view"))
                pz = dict(l.split() for l in open(os.path.join(tmp, nm + ".pose")))
                rows.append(" ".join([nm + ".png"] + [pz[k] for k in ("tick", "width", "height", "x", "y", "z", "ang",
                                                                      "horiz", "sect", "viewingrange", "yxaspect",
                                                                      "visibility")] + ["palette-%s.rgb" % pid]))
                sky = {k: int(pz[k]) for k in ("parallaxyscale", "parallaxtype", "pskybits")}
        for pid, rgb in palettes.items():
            with open(os.path.join(dest, "palette-%s.rgb" % pid), "wb") as f:
                f.write(rgb)
        with open(os.path.join(dest, "poses.txt"), "w") as f:
            f.write("# %s\n" % why)
            f.write("# game %s, map %s, tick 0; horiz 100 = level (Shadow Warrior's own scale); ang 0..2047\n" %
                    (game, mapsel))
            f.write("# sky at these poses: parallaxtype %d, pskybits %d, parallaxyscale %d\n" %
                    (sky["parallaxtype"], sky["pskybits"], sky["parallaxyscale"]))
            f.write(" ".join(POSE_COLUMNS) + "\n")
            f.write("".join(r + "\n" for r in rows))
        for fn in sorted(os.listdir(dest)):
            p = os.path.join(dest, fn)
            files.append(dict(path=os.path.relpath(p, FIX), bytes=os.path.getsize(p), sha256=capture.sha256_file(p)))
        snap = open(os.path.join(tmp, "pic-t0.snap"), "rb").read()
        h, _ = swfix.read_snap(snap, "%s/pic-t0.snap" % setname)
        if h["tick"] != 0 or h["totalclock"] != 0:
            die("%s: snapshot not at tick 0" % setname)
        sdir = os.path.join(FIX, "snap", setname)
        os.makedirs(sdir, exist_ok=True)
        sp = os.path.join(sdir, "pic-t0.snap")
        with open(sp, "wb") as f:
            f.write(snap)
        files.append(dict(path=os.path.relpath(sp, FIX), bytes=len(snap), sha256=hashlib.sha256(snap).hexdigest()))
        sets.append(dict(set=setname, game=game, map=mapsel, poses=[p[0] for p in poses], why=why))
        shutil.rmtree(tmp)
        print("%s: %d pictures" % (setname, 2 * len(poses)), flush=True)
    man = dict(format=1, kind="pictures", oracle=build, sets=sets,
               data={g: capture.data_files(g) for g in sorted({s[1] for s in PICS})},
               settings=dict(passes=16, clear_colour=0, smoothratio=65536, sizes=[list(s) for s in SIZES],
                             renderer="classic 8-bit software renderer, the game's drawscreen 3D part"),
               captures=[dict(kind="pictures", files=files)])
    with open(os.path.join(FIX, "manifest", "pic.json"), "w") as f:
        json.dump(man, f, indent=1, sort_keys=True)
        f.write("\n")


def cmd_check():
    man = json.load(open(os.path.join(FIX, "manifest", "pic.json")))
    n = 0
    for ent in man["captures"][0]["files"]:
        p = os.path.join(FIX, ent["path"])
        data = open(p, "rb").read()
        if len(data) != ent["bytes"] or hashlib.sha256(data).hexdigest() != ent["sha256"]:
            die("%s: size or hash differs from the manifest" % ent["path"])
        if p.endswith(".png"):
            read_png_indexed(data, ent["path"])
        elif p.endswith(".snap"):
            h, _ = swfix.read_snap(data, ent["path"])
            if h["tick"] != 0:
                die("%s: not tick 0" % ent["path"])
        n += 1
    for s in man["sets"]:
        d = os.path.join(FIX, "pic", s["set"])
        rows = [l.split() for l in open(os.path.join(d, "poses.txt")) if not l.startswith("#")]
        if tuple(rows[0]) != POSE_COLUMNS or len(rows) - 1 != 2 * len(s["poses"]):
            die("%s/poses.txt: columns or rows" % s["set"])
        for r in rows[1:]:
            w, h, pix, rgb = read_png_indexed(open(os.path.join(d, r[0]), "rb").read(), r[0])
            if (w, h) != (int(r[2]), int(r[3])) or open(os.path.join(d, r[13]), "rb").read() != rgb:
                die("%s: size or palette disagrees with poses.txt" % r[0])
    print("check: %d picture files verified" % n)


def cmd_sky():
    """The sky of the `sky-*` poses predicted from the sky tile (sw-view.md 6)
    and compared with the oracle's pictures pixel by pixel, for the vertical
    scale 8192 against 65536 and for column angles by the arctangent against
    linear in the column. Counts are pixels of the whole picture whose index
    equals the prediction (the world in front of the sky never does)."""
    d = os.path.join(FIX, "pic", "bullet")
    m = copy.deepcopy(maps()["sw:$BULLET.MAP"])
    combine(m)
    pose = [p for p in PICS[0][3] if p[0] == "sky-h100"][0]
    sec = m["S"][pose[7]]
    tiles = game_files("sw")
    pic = sec["ceilingpicnum"]
    xs, ys = art("sw")[pic][:2]
    for k in sorted(tiles):  # locate the tile's pixels
        if k.startswith("TILES") and k.endswith(".ART"):
            a = tiles[k]
            _, _, s, e = struct.unpack_from("<4i", a, 0)
            if s <= pic <= e:
                n = e - s + 1
                sx = struct.unpack_from("<%dh" % n, a, 16)
                sy = struct.unpack_from("<%dh" % n, a, 16 + 2 * n)
                off = 16 + 8 * n + sum(sx[i] * sy[i] for i in range(pic - s))
                texels = a[off:off + xs * ys]
    pl = open(os.path.join(WORK, "data", "sw-derived", "palookup.bin"), "rb").read()
    lookup = pl[10:10 + 256 * struct.unpack_from("<H", pl, 4)[0]]  # pal 0, the first table
    lw = xs.bit_length() - 1  # 512 wide
    k = 11 - lw - 1           # pskybits 1
    shift = 32 - ((ys - 1).bit_length())
    import math
    for w, h in SIZES:
        yxaspect = 65536 if (w, h) == (320, 200) else (h * 320 * 65536) // (w * 200)
        xdimenscale = w * yxaspect // 320
        xdimscale = 320 * ((65536 * 65536) // yxaspect) // w
        for hz in (100, 200, 299):
            _, _, pix, _ = read_png_indexed(open(os.path.join(d, "sky-h%d-%dx%d.png" % (hz, w, h)), "rb").read(), hz)
            horizon = ((hz - 100) * xdimenscale >> 16) + h // 2
            res = []
            for scale in (8192, 65536):
                sky_row = ((horizon - h // 2) * scale >> 16) + h // 2
                for mode in ("atan", "linear"):
                    same = 0
                    for x in range(w):
                        if mode == "atan":
                            ra = int(math.floor(math.atan2(x - w / 2, w / 2) * 1024 / math.pi))
                        else:
                            ra = (x - w // 2) * 256 // (w // 2)
                        col = ((((ra + pose[5]) & 2047) >> k) + sec["ceilingxpanning"]) & (xs - 1)
                        for y in range(h):
                            v = (((ys // 2) << shift) + (sec["ceilingypanning"] << 24) +
                                 xdimscale * (8 << (shift - 19)) * (y - sky_row + 1)) >> shift
                            if 0 <= v < ys and lookup[2 * 256 + texels[col * ys + v]] == pix[y * w + x]:
                                same += 1
                    res.append("scale %d %s %d" % (scale, mode, same))
            print("%dx%d horiz %d (%d pixels): %s" % (w, h, hz, w * h, "; ".join(res)), flush=True)


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return
    cmd = argv[0]
    if cmd == "survey":
        cmd_survey()
    elif cmd == "shift":
        cmd_shift()
    elif cmd == "pics":
        odir = "~/.build64-dirty/oracle-sw"
        if len(argv) == 3 and argv[1] == "--oracle":
            odir = argv[2]
        cmd_pics(odir)
    elif cmd == "check":
        cmd_check()
    elif cmd == "sky":
        cmd_sky()
    else:
        die("unknown command %s" % cmd)


if __name__ == "__main__":
    main(sys.argv[1:])
