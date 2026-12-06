#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Shadow Warrior front-end facts and picture fixtures (dirty side only; enters
the vault through `podman unshare`). For docs/specs/sw-ui.md.

  ui.py survey               the front end's tiles in the three games: the three
                             fonts (glyph sizes, offsets, draw origin), the
                             pictures, and whether each tile's pixels are the
                             same in Shadow Warrior, Twin Dragon and Wanton
                             Destruction
  ui.py pics [--oracle D]    front-end pictures (job command `uipic`, patch 0060)
                             -> $B64_WORK/fixtures/sw/ui/<game>/ and manifest.json
                             there; D (default ~/.build64-dirty/oracle-sw) is a
                             built oracle directory (jfsw/sw, run-job.sh, BUILD.txt)
                             carrying patches 0001, 0002, 0010 and 0060

Readers: GRP and ART (view.py).
"""
import hashlib
import json
import os
import shutil
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import capture  # noqa: E402
import view  # noqa: E402

WORK = capture.WORK
FIX = os.path.join(capture.FIX, "ui")
TMP = os.path.join(WORK, "tmp", "oracle-sw-ui")
GAMES = ("sw", "td", "wt")

# The three fonts: (name, first tile, characters) as the game indexes them.
FONTS = (
    ("menu", 4608, [chr(c) for c in range(33, 127)]),
    ("small", 2930, [chr(c) for c in range(33, 127)]),
    ("large", 3706, [chr(c) for c in range(ord("A"), ord("Z") + 1)] + [chr(c) for c in range(ord("0"), ord("9") + 1)]),
)
PICTURES = (2324, 2325, 2366, 2427, 2870, 4607, 5114, 5120, 5121, 5136, 5151, 5111, 5118, 2918, 2919, 2922, 2924,
            2816, 2817, 2846, 2847, 2848, 2849, 2819, 2820, 2821, 2822, 2823, 2826, 2873, 2874)


def die(msg):
    sys.stderr.write("ui.py: %s\n" % msg)
    sys.exit(1)


def signed8(v):
    return v - 256 if v > 127 else v


def tiles(game):
    """tile -> (w, h, picanm, pixel bytes) over the game's ART files, later files over earlier."""
    out = {}
    files = view.game_files(game)
    for k in sorted(files):
        if not (k.startswith("TILES") and k.endswith(".ART")):
            continue
        a = files[k]
        _, _, s, e = struct.unpack_from("<4i", a, 0)
        n = e - s + 1
        xs = struct.unpack_from("<%dh" % n, a, 16)
        ys = struct.unpack_from("<%dh" % n, a, 16 + 2 * n)
        pa = struct.unpack_from("<%dI" % n, a, 16 + 4 * n)
        p = 16 + 8 * n
        for i in range(n):
            size = xs[i] * ys[i]
            out[s + i] = (xs[i], ys[i], pa[i], a[p:p + size])
            p += size
    return out


def describe(t):
    w, h, pa, pix = t
    xo, yo = signed8((pa >> 8) & 255), signed8((pa >> 16) & 255)
    return dict(w=w, h=h, xoff=xo, yoff=yo, anim_frames=pa & 63, anim_type=(pa >> 6) & 3, anim_speed=(pa >> 24) & 15,
                # top-left of the tile relative to the drawing point when drawn without the
                # corner bit (rotatesprite at zoom 1): -(w/2 + xoff), -(h/2 + yoff)
                centre_origin=[-((w >> 1) + xo), -((h >> 1) + yo)],
                sha=hashlib.sha256(pix).hexdigest()[:12])


def cmd_survey():
    sets = {g: tiles(g) for g in GAMES}
    rep = {"fonts": {}, "pictures": {}}
    for name, first, chars in FONTS:
        rows = []
        for i, ch in enumerate(chars):
            d = {g: describe(sets[g].get(first + i, (0, 0, 0, b""))) for g in GAMES}
            same = len({json.dumps(v, sort_keys=True) for v in d.values()}) == 1
            rows.append(dict(char=ch, tile=first + i, same_in_all=same, **d["sw"]))
        rep["fonts"][name] = rows
        heights = sorted({r["h"] for r in rows})
        origins = sorted({tuple(r["centre_origin"]) for r in rows})
        print("font %s: tiles %d..%d, heights %s, all games equal %s, centre-drawn origins %s" %
              (name, first, first + len(chars) - 1, heights, all(r["same_in_all"] for r in rows), origins))
        print("  " + " ".join("%s:%d" % (r["char"], r["w"]) for r in rows))
    for t in PICTURES:
        d = {g: describe(sets[g].get(t, (0, 0, 0, b""))) for g in GAMES}
        rep["pictures"][t] = d
        same = {g: d[g]["sha"] == d["sw"]["sha"] for g in GAMES}
        s = d["sw"]
        print("tile %d: %dx%d offs (%d,%d) anim %d/%d/%d centre-origin %s same-as-sw %s" %
              (t, s["w"], s["h"], s["xoff"], s["yoff"], s["anim_frames"], s["anim_type"], s["anim_speed"],
               s["centre_origin"], same))
    a = sets["sw"][2870]
    print("cursor animation 2870..%d:" % (2870 + (a[2] & 63)),
          " ".join("%dx%d" % sets["sw"][2870 + k][:2] for k in range((a[2] & 63) + 1)))
    os.makedirs(TMP, exist_ok=True)
    with open(os.path.join(TMP, "survey.json"), "w") as f:
        json.dump(rep, f, indent=1, sort_keys=True)
    print("survey: %s" % os.path.join(TMP, "survey.json"))


# Pictures per game: (name, map or None, ticks run, uipic arguments). A job is
# one map (or none); `bonus` ends a job, so it comes last.
SIZES = ((320, 200), (640, 480))
JOBS = {
    "sw": [
        (None, 0, ["logo", "title", "menu main 0", "menu episode 0", "menu skill 2", "menu options 0",
                   "menu sound 0", "menu load 0", "loading 1"]),
        ("1", 100, ["pause main 0", "message You_need_a_RED_key_for_this_door.", "bonus"]),
    ],
    "td": [
        (None, 0, ["title", "menu main 0", "menu episode 1", "loading 5"]),
    ],
    "wt": [
        (None, 0, ["logo", "title", "menu main 0", "menu episode 1", "loading 5"]),
        ("5", 100, ["bonus"]),
    ],
}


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
    for name, h in b["patches"].items():
        if repo.get(name) != h:
            die("the oracle in %s carries %s, not as in the repository" % (odir, name))
    for prefix in ("0001-", "0002-", "0010-", "0060-"):
        if not any(n.startswith(prefix) for n in b["patches"]):
            die("the oracle in %s lacks patch %s" % (odir, prefix))
    return b


def pic_name(spec, w, h):
    return "%s-%dx%d" % (spec.replace(" ", "-"), w, h)


def cmd_pics(odir):
    build = oracle_build(odir)
    files, shots = [], []
    for game, jobs in JOBS.items():
        dest = os.path.join(FIX, game)
        if os.path.isdir(dest):
            shutil.rmtree(dest)
        os.makedirs(dest)
        for k, (mapsel, ticks, specs) in enumerate(jobs):
            tmp = tempfile.mkdtemp(dir=os.makedirs(TMP, exist_ok=True) or TMP, prefix="%s-%d-" % (game, k))
            lines = ["out %s" % tmp]
            if mapsel:
                # god: no damage, so no damage tint in the palette of the in-game pictures
                lines += ["map %s" % mapsel, "god 1", "run %d" % ticks]
            for spec in specs:
                for w, h in SIZES:
                    if mapsel and (w, h) != SIZES[-1]:
                        continue  # after a map: one frame size (the game's full frame does not survive a mode change)
                    lines.append("uipic %s %d %d %s" % (pic_name(spec, w, h), w, h, spec))
            job = os.path.join(tmp, "job.txt")
            with open(job, "w") as f:
                f.write("".join(l + "\n" for l in lines))
            capture.vault("sh %s/run-job.sh %s ui-%s-%d-%d" % (odir, job, game, k, os.getpid()),
                          env={"B64_SW_GAME": game, "B64_WORK": WORK})
            for bad in ("FAILED.txt", "ABORTED.txt"):
                if os.path.exists(os.path.join(tmp, bad)):
                    die("%s job %d: %s" % (game, k, open(os.path.join(tmp, bad)).read().strip()))
            for spec in specs:
                for w, h in SIZES:
                    nm = pic_name(spec, w, h)
                    if not os.path.exists(os.path.join(tmp, nm + ".pix")):
                        continue
                    pix = open(os.path.join(tmp, nm + ".pix"), "rb").read()
                    rgb = open(os.path.join(tmp, nm + ".rgb"), "rb").read()
                    if len(pix) != w * h or len(rgb) != 768:
                        die("%s: sizes" % nm)
                    with open(os.path.join(dest, nm + ".png"), "wb") as f:
                        f.write(view.png_indexed(w, h, pix, rgb))
                    shutil.copy(os.path.join(tmp, nm + ".ui"), os.path.join(dest, nm + ".ui"))
                    shots.append(dict(game=game, picture=nm + ".png", screen=spec, map=mapsel, ticks=ticks))
            shutil.rmtree(tmp)
        for fn in sorted(os.listdir(dest)):
            p = os.path.join(dest, fn)
            files.append(dict(path=os.path.relpath(p, FIX), bytes=os.path.getsize(p), sha256=capture.sha256_file(p)))
        print("%s: %d files" % (game, len(os.listdir(dest))), flush=True)
    man = dict(format=1, kind="front-end pictures", oracle=build, pictures=shots,
               data={g: capture.data_files(g) for g in GAMES},
               settings=dict(sizes=[list(s) for s in SIZES], totalclock=0,
                             renderer="classic 8-bit software renderer, the game's own front-end drawing"),
               files=files)
    with open(os.path.join(FIX, "manifest.json"), "w") as f:
        json.dump(man, f, indent=1, sort_keys=True)
        f.write("\n")


def main():
    a = sys.argv[1:]
    if a[:1] == ["survey"]:
        cmd_survey()
    elif a[:1] == ["pics"]:
        odir = a[a.index("--oracle") + 1] if "--oracle" in a else "~/.build64-dirty/oracle-sw"
        cmd_pics(odir)
    else:
        die("usage: ui.py survey | pics [--oracle D]")


if __name__ == "__main__":
    main()
