#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Duke Nukem 3D front-end facts from the player's data (dirty side). For
docs/specs/duke-ui.md: every [data] number of that spec is printed here.

  ui.py survey    fonts (glyph tiles, sizes, advance rules), cursor and picture
                  tiles, the palettes of LOOKUP.DAT, free tile ranges, the CON
                  names (episodes, skills, levels with par and 3D Realms times as
                  the game computes them), the message quotes, the menu sounds'
                  files, the cutscene (ANM) and demo headers, worked text widths
  ui.py check     the pixel checks behind the spec's [oracle] positions: tiles
                  and texts drawn at the stated places with the stated shade and
                  pal lookups, compared with the picture fixtures (pixels equal /
                  the drawing's opaque pixels; "exact" checks must be all equal,
                  the others are partly covered by later drawing)
  ui.py pics [--vault D] [--out DIR]
                  front-end pictures from the oracle (job commands `uipic` and
                  `uiseq`, patch 0060) -> $B64_WORK/fixtures/duke/ui/ and
                  $B64_WORK/fixtures/duke/manifest/ui.json; D (relative to $HOME,
                  default .build64-dirty/notes/SpecDuke2/ui/oracle-duke) is a
                  built oracle carrying 0001-0004 and 0060. --out DIR writes the
                  pictures and manifest.json to DIR instead (a second run to
                  compare byte for byte)

Reads $B64_WORK/data/duke (dukedata.py); survey prints only.
"""
import collections
import json
import re
import shutil
import struct
import sys
import os
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dukedata as dd  # noqa: E402

SMALL = 2822          # first glyph of the small font ('!'), 94 glyphs to '~'
SMALL_LAST = 2915
MINI = 3072           # first glyph of the mini font ('!')
BIG = {"-": 2929, ".": 3002, ",": 3003, "!": 3004, "?": 3005, ";": 3006, ":": 3007, "'": 3022}
BIG.update({str(d): 2930 + d for d in range(10)})
BIG.update({chr(65 + i): 2940 + i for i in range(26)})
BIG_LOWER = 2966      # a second set (lower case 2966-2991, digits 2992-3001) the menus never draw
CURSOR = list(range(2813, 2822))   # spinning-nuke frames 2813-2819, then the two list cursors
PICTURES = {
    1141: "tiled menu background", 2445: "help page 2", 2456: "menu screen", 2457: "menu title bar",
    2465: "frag bar", 2489: "slider bar", 2490: "slider knob", 2492: "3D Realms screen", 2493: "title screen",
    2494: "save window border 1", 2495: "save text box", 2496: "save window border 2", 2497: "DUKE NUKEM",
    2498: "3D", 2499: "menu logo", 2501: "Atomic logo set +0", 2502: "Atomic logo set +1 (title)",
    2503: "Atomic logo set +2 (menus)", 2504: "credits 1", 2505: "credits 2", 2506: "credits 3",
    3240: "end of level (E1, E3, E4)", 3241: "figure idle 1", 3242: "figure idle 2", 3243: "figure exit 1",
    3244: "figure exit 2", 3245: "end of level (E2)", 3246: "E2 figure idle 1", 3247: "E2 figure idle 2",
    3248: "E2 figure exit 1", 3249: "E2 figure exit 2", 3260: "E1 victory", 3261: "victory breathe 1",
    3262: "victory breathe 2", 3263: "victory boss 1", 3264: "victory boss 2", 3265: "victory boss 3",
    3266: "victory boss 4", 3267: "victory boss 5", 3268: "victory boss 6", 3270: "ordering 1",
    3280: "help page 1", 3281: "loading screen", 3290: "shareware end 2", 3291: "shareware end 1",
    3292: "E1 end picture", 3293: "E2 end picture", 3026: "blank",
}
PALETTES = ("water", "slime", "title", "drealms", "ending")
PALETTE_PICTURES = {"title": [2493, 2497, 2498, 2502], "drealms": [2492], "ending": list(range(3260, 3269))}
# Sound numbers the front end plays (docs/specs/duke-ui.md 3), the last 17 the menu-opening cycle in its order.
SOUNDS = (0, 2, 243, 227, 195, 107, 226, 14, 244, 213, 169, 196, 197, 199, 249, 230, 56, 109, 69,
          17, 38, 200, 6, 69, 0, 1, 2, 3, 109, 156, 9, 13, 14, 213, 7, 219)
ANMS = ("LOGO.ANM", "CINEOV2.ANM", "CINEOV3.ANM", "RADLOGO.ANM", "DUKETEAM.ANM", "VOL41A.ANM", "VOL42A.ANM",
        "VOL43A.ANM", "VOL4E1.ANM", "VOL4E2.ANM", "VOL4E3.ANM")
BIG_TEXTS = ("NEW GAME", "OPTIONS", "LOAD GAME", "HELP", "CREDITS", "QUIT", "SAVE GAME", " HELP", "QUIT TO TITLE",
             "QUIT GAME", "SELECT AN EPISODE", "SELECT SKILL", "GAME OPTIONS", "SOUND OPTIONS", "VIDEO SETTINGS",
             "INPUT SETTINGS", "PARENTAL LOCK", "SOUNDS", "LOAD GAME", "SAVE GAME", "ENTERING", "COMPLETED",
             "LOADING...", "EMPTY", "USER MAP", "START GAME", "GAME TYPE", "FR. FIRE", "MARKERS", "MONSTERS",
             "ENTERING USER MAP", "THANKS TO ALL OUR", "LOOK FOR A DUKE NUKEM 3D", "3D REALMS' TIME:")
SMALL_TEXTS = ("PRESS ANY KEY TO CONTINUE", "Your Time:", "Par Time:", "3D Realms' Time:", "Your Best Time:",
               "Enemies Killed:", "Enemies Left:", "Secrets Found:", "Secrets Missed:", "MULTIPLAYER TOTALS",
               "Are you sure you want to quit?", "(Y/N)", "EPISODE: 1  / LEVEL: 1  / SKILL: 2 ",
               "DUKEMATCH (NO SPAWN)", "COOPERATIVE PLAY")


def small_width(art, t):
    """The small font's advance as the game measures it: space 5, digits 8, else the tile width;
    the text ends at the first character outside 33..126."""
    w = 0
    for ch in t:
        if ch == " ":
            w += 5
            continue
        c = ord(ch)
        if c < 33 or c > 126:
            break
        w += 8 if ch.isdigit() else art.size(SMALL + c - 33)[0]
    return w


def big_glyph(ch, measuring):
    """Tile of a big-font character (lower case folded), or None (advance 5, nothing drawn).
    The measuring pass maps ':' to the ';' tile."""
    ch = ch.upper()
    if measuring and ch == ":":
        return BIG[";"]
    return BIG.get(ch)


def big_text(art, t):
    """(drawn width, x the centred form starts at) of a big-font text."""
    drawn = sum(5 if big_glyph(c, False) is None else art.size(big_glyph(c, False))[0] for c in t)
    measure = sum(5 if big_glyph(c, True) is None else art.size(big_glyph(c, True))[0] - 1 for c in t)
    return drawn, (320 - measure - 10) >> 1


def con_time(s):
    """A definelevelname time field as the game converts it: digit arithmetic on 5 characters, in
    ticks of which 26 make a displayed second."""
    d = [ord(c) - 48 for c in s[:5]]
    return (d[0] * 10 + d[1]) * 26 * 60 + (d[3] * 10 + d[4]) * 26


def shown(ticks, pad=2):
    return "%0*d:%02d" % (pad, ticks // (26 * 60), (ticks // 26) % 60)


def anm_header(b):
    return dict(magic=b[0:4].decode(), records=struct.unpack_from("<I", b, 8)[0], kind=b[16:20].decode(),
                size=struct.unpack_from("<HH", b, 20), frames=struct.unpack_from("<I", b, 64)[0],
                fps=struct.unpack_from("<H", b, 68)[0])


def survey():
    grp = dd.Grp()
    art = dd.Art(grp)
    print("GRP: %d entries" % len(grp.order))
    for name in ("GAME.CON", "DEFS.CON", "USER.CON", "PALETTE.DAT", "TABLES.DAT", "DEMO1.DMO", "DEMO2.DMO",
                 "DEMO3.DMO"):
        print("  loose %s equals the GRP's: %s" % (name, dd.read_file(name, grp) == grp.read(name)))

    # Fonts
    print("small font: tiles %d..%d ('!'..'~')" % (SMALL, SMALL_LAST))
    rows = [(chr(33 + i), art.size(SMALL + i)) for i in range(94)]
    print("  widths: " + " ".join("%s%d" % (c, s[0]) for c, s in rows))
    hs = collections.Counter(s[1] for _, s in rows)
    print("  heights: %s; not 7: %s" % (sorted(hs.items()), " ".join("%s%d" % (c, s[1]) for c, s in rows if s[1] != 7)))
    print("  tile before the font (%d): %dx%d" % (SMALL - 1, *art.size(SMALL - 1)))
    print("big font (menu texts): " + " ".join("%s:%d=%d" % (c, t, art.size(t)[0]) for c, t in BIG.items()))
    print("  heights: %s" % sorted(collections.Counter(art.size(t)[1] for t in BIG.values()).items()))
    lo = [art.size(t) for t in range(BIG_LOWER, BIG_LOWER + 36)]
    print("  second set %d..%d: heights %s, widths %s" % (BIG_LOWER, BIG_LOWER + 35,
          sorted({s[1] for s in lo}), sorted({s[0] for s in lo})))
    mini = [(chr(33 + i), art.size(MINI + i)) for i in range(94)]
    print("mini font: tiles %d..%d" % (MINI, MINI + 93))
    print("  sizes: " + " ".join("%s%dx%d" % (c, s[0], s[1]) for c, s in mini if s != (0, 0)))
    print("  empty glyphs: %s" % "".join(c for c, s in mini if s == (0, 0)))
    print("  widest %d, tallest %d" % (max(s[0] for _, s in mini), max(s[1] for _, s in mini)))
    print("status-bar digits 2472..2481: %s; 3x5 digits 3010..3021: %s" % (
        sorted({art.size(t) for t in range(2472, 2482)}), [art.size(t) for t in range(3010, 3022)]))

    # Cursor and pictures
    for t in CURSOR:
        print("cursor tile %d: %dx%d offsets %s picanm frames/type/speed %s" % (t, *art.size(t), art.offsets(t), art.anim(t)))
    for t, what in sorted(PICTURES.items()):
        print("picture %d (%s): %dx%d offsets %s anim %s" % (t, what, *art.size(t), art.offsets(t), art.anim(t)))
    for back, first in ((3240, 3241), (3245, 3246)):
        bp, bh = art.pixels(back, grp), art.size(back)[1]
        for t in range(first, first + 4):
            w, h = art.size(t)
            fp = art.pixels(t, grp)
            opaque = sum(fp[x * h + y] != 255 for x in range(w) for y in range(h))
            same = sum(fp[x * h + y] == bp[(199 + x) * bh + 31 + y] for x in range(w) for y in range(h))
            print("figure %d at (199, 31) over %d: %d of %d pixels opaque, %d equal to the picture's own" % (
                t, back, opaque, w * h, same))

    # Tile space
    last = max(art.sx)
    runs, start = [], None
    for t in range(last + 2):
        empty = art.size(t) == (0, 0)
        if empty and start is None:
            start = t
        if not empty and start is not None:
            if t - start >= 96:
                runs.append((start, t - 1))
            start = None
    print("ART tiles 0..%d; empty runs of 96 or more: %s" % (last, runs))

    # Palettes
    lk = dd.read_file("LOOKUP.DAT", grp)
    n = lk[0]
    print("LOOKUP.DAT: %d bytes, %d lookups (pal %s), then 5 palettes" % (
        len(lk), n, [lk[1 + 257 * i] for i in range(n)]))
    base = dd.read_file("PALETTE.DAT", grp)[:768]
    p0 = 1 + 257 * n
    pals = {nm: lk[p0 + 768 * i:p0 + 768 * (i + 1)] for i, nm in enumerate(PALETTES)}
    for nm in PALETTES:
        print("  palette %s: %d of 768 bytes differ from PALETTE.DAT" % (nm, sum(a != b for a, b in zip(pals[nm], base))))
    for nm, ts in PALETTE_PICTURES.items():
        used = set()
        for t in ts:
            used |= set(art.pixels(t, grp)) - {255}
        differ = [i for i in used if pals[nm][3 * i:3 * i + 3] != base[3 * i:3 * i + 3]]
        worst = 0
        for i in used:
            c = pals[nm][3 * i:3 * i + 3]
            worst = max(worst, min(sum((c[k] - base[3 * j + k]) ** 2 for k in range(3)) for j in range(255)))
        print("  tiles %s in the %s palette: %d colours used, %d differ from the game palette, "
              "nearest game colour off by up to %d (sum of squares, 6-bit)" % (ts, nm, len(used), len(differ), worst))

    # CON names
    lines = dd.con_lines(grp=grp)
    vols, skills, levels, quotes, snd = {}, {}, {}, {}, {}
    for _, line in lines:
        p = line.split()
        if not p:
            continue
        k = p[0].lower()
        if k == "definevolumename":
            vols[int(p[1])] = line.split(None, 2)[2].strip().upper()
        elif k == "defineskillname":
            skills[int(p[1])] = line.split(None, 2)[2].strip().upper()
        elif k == "definelevelname":
            m = re.match(r"\s*\S+\s+(\d+)\s+(\d+)\s+(\S+) +(\S{5}) +(\S{5}) +(.*)$", line)
            levels[(int(m.group(1)), int(m.group(2)))] = (m.group(3), m.group(4), m.group(5), m.group(6).upper())
        elif k == "definequote":
            m = re.match(r"\s*\S+\s+(\d+) *(.*)$", line)
            quotes[int(m.group(1))] = m.group(2)
        elif k == "definesound":
            snd[p[1]] = p[2]   # by its name in the script; numbered through the script's defines below
    print("episodes: %s" % "; ".join("%d %s" % kv for kv in sorted(vols.items())))
    print("skills: %s" % "; ".join("%d %s" % kv for kv in sorted(skills.items())))
    print("levels (%d): volume level file (map in the GRP) | par field -> ticks -> shown, shown seconds | "
          "3D Realms field -> ticks -> shown, shown seconds | name" % len(levels))
    have = set(grp.names("MAP"))
    for (v, l), (f, par, des, name) in sorted(levels.items()):
        pt, dt = con_time(par), con_time(des)
        pad = max(2, len(str(max(pt, dt) // (26 * 60))))
        print("  %d %2d %-10s %-3s | %s %6d %s %4d | %s %6d %s %4d | %s" % (
            v, l, f, "yes" if f.upper() in have else "no", par, pt, shown(pt, pad), pt // 26,
            des, dt, shown(dt, pad), dt // 26, name))
    print("  longest level name %d characters" % max(len(x[3]) for x in levels.values()))
    for t in list(vols.values()) + list(skills.values()):
        missing = sorted({c for c in t if c != " " and big_glyph(c, False) is None})
        if missing:
            print("  %r: characters without a big-font glyph %s" % (t, missing))
    print("quotes: %d (ids %d..%d), longest %d characters, over 31: %d, over 40: %d, mixed case: %d" % (
        len(quotes), min(quotes), max(quotes), max(len(q) for q in quotes.values()),
        sum(len(q) > 31 for q in quotes.values()), sum(len(q) > 40 for q in quotes.values()),
        sum(q != q.upper() for q in quotes.values())))
    print("  characters: %s" % "".join(sorted(set("".join(quotes.values())))))
    widest = sorted(((small_width(art, q), k, q) for k, q in quotes.items()), reverse=True)[:3]
    print("  widest (small font): %s" % "; ".join("%d px #%d %r" % w for w in widest))
    print("  run-time-filled ids 26, 115, 116, 122: %s" % [quotes.get(k) for k in (26, 115, 116, 122)])

    # Sounds
    defs = dd.con_defines(grp)
    files = {defs[k] if k in defs else int(k): f for k, f in snd.items()}
    print("sounds (number file): " + "; ".join("%d %s" % (s, files.get(s, "-")) for s in SOUNDS[:19]))
    print("menu-opening cycle: " + ", ".join("%d %s" % (s, files.get(s, "-")) for s in SOUNDS[19:]))

    # Cutscenes and demos
    for a in ANMS:
        h = anm_header(grp.read(a))
        print("anm %s: %s %s %dx%d, %d frames, %d frames/s in the header, %d bytes" % (
            a, h["magic"], h["kind"], h["size"][0], h["size"][1], h["frames"], h["fps"], len(grp.read(a))))
    for d in ("DEMO1.DMO", "DEMO2.DMO", "DEMO3.DMO"):
        b = dd.read_file(d, grp)
        cnt, ver = struct.unpack_from("<iB", b, 0)
        print("demo %s: %d inputs, version byte %d, volume %d level %d skill %d" % (d, cnt, ver, b[5], b[6], b[7]))

    # Worked widths
    for t in BIG_TEXTS + tuple(vols.values()) + tuple(skills.values()):
        w, x = big_text(art, t)
        print("big %-26r drawn width %3d, centred form starts at x %3d" % (t, w, x))
    for t in SMALL_TEXTS:
        w = small_width(art, t)
        print("small %-38r width %3d, centred at x %3d" % (t, w, 160 - (w >> 1)))


VAULT = ".build64-dirty/notes/SpecDuke2/ui/oracle-duke"
PATCHES_NEEDED = ("0001-", "0002-", "0003-", "0004-", "0060-")
SIZES = ((320, 200), (640, 480))
SEQ = "0 150 235 300 400 979"


def jobs():
    """(job name, job lines, the outputs' base names). uiseq ends its job."""
    out = []
    menus = (("menu-main-0", "menu 0 0"), ("menu-episode-0", "menu 100 0"), ("menu-skill-1", "menu 110 1"),
             ("menu-options-0", "menu 200 0"), ("menu-sound-0", "menu 700 0"), ("menu-load-0", "menu 300 0"),
             ("menu-quit", "menu 500 0"), ("menu-help-0", "menu 400 0"), ("menu-credits-0", "menu 990 0"),
             ("loading-1-1", "loading 1 1"), ("loading-2-1", "loading 2 1"), ("loading-4-1", "loading 4 1"))
    lines, names = [], []
    for nm, spec in menus:
        for w, h in SIZES:
            lines.append("uipic %s-%dx%d %d %d %s" % (nm, w, h, w, h, spec))
            names.append("%s-%dx%d" % (nm, w, h))
    out.append(("screens", lines, names))
    for w, h in SIZES:
        out.append(("title-%d" % w, ["uiseq title %d %d title %s" % (w, h, SEQ)],
                    ["title-logo-%dx%d" % (w, h)] + ["title-%s-%dx%d" % (c, w, h) for c in SEQ.split()]))
        for ep in (1, 2, 4):
            out.append(("end%d-%d" % (ep, w), ["uiseq end%d %d %d end %d" % (ep, w, h, ep)], ["end%d-0-%dx%d" % (ep, w, h)]))
        out.append(("victory-%d" % w, ["uiseq victory %d %d victory 0 500 800" % (w, h)],
                    ["victory-%s-%dx%d" % (c, w, h) for c in ("0", "500", "800")]))
    # after a map: the game's frame does not survive a mode change, so 640 x 480 only
    bon = "0 200 260 400 440 620 e80 e112"
    out.append(("e1l1", ["map 1 1", "god 1", "run 100",
                         "uipic pause-main-0-640x480 640 480 menu 50 0",
                         "uipic paused-640x480 640 480 paused",
                         "uipic message-72-640x480 640 480 message 72",
                         "uiseq bonus 640 480 bonus " + bon],
                ["pause-main-0-640x480", "paused-640x480", "message-72-640x480"] +
                ["bonus-%s-640x480" % c for c in bon.split()]))
    out.append(("e2l1", ["map 2 1", "god 1", "run 100", "uiseq bonus-e2 640 480 bonus 620"], ["bonus-e2-620-640x480"]))
    # the same at 320 x 200, where every pixel sits at the original's units (the frame is drawn again in full)
    out.append(("e1l1-320", ["map 1 1", "god 1", "run 100",
                             "uipic pause-main-0-320x200 320 200 menu 50 0",
                             "uipic paused-320x200 320 200 paused",
                             "uipic message-72-320x200 320 200 message 72",
                             "uiseq bonus 320 200 bonus 620 e80"],
                ["pause-main-0-320x200", "paused-320x200", "message-72-320x200", "bonus-620-320x200",
                 "bonus-e80-320x200"]))
    out.append(("totals", ["players 2 0", "map 1 1", "run 100", "uiseq totals 640 480 totals"], ["totals-0-640x480"]))
    return out


def png_indexed(w, h, pix, rgb):
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + pix[y * w:(y + 1) * w] for y in range(h))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0)) +
            chunk(b"PLTE", rgb) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def oracle_build(vault):
    b = {"dir": vault, "patches": {}}
    for line in dd.vault_build_info(vault):
        k, _, v = line.partition(" ")
        if k == "patch":
            n, h = v.split()
            b["patches"][n] = h
        elif k == "submodule":
            b.setdefault("submodules", {})[v.split()[0]] = v.split()[1]
        else:
            b[k] = v
    if "binary" not in b:
        die("no oracle build in %s" % vault)
    for prefix in PATCHES_NEEDED:
        if not any(n.startswith(prefix) for n in b["patches"]):
            die("the oracle in %s lacks patch %s" % (vault, prefix))
    mine = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "patches", "duke", "0060-duke-oracle-ui.patch")
    if b["patches"].get("0060-duke-oracle-ui.patch") != dd.sha256_file(mine):
        die("the oracle in %s carries another 0060 than the repository's" % vault)
    return b


def die(msg):
    sys.stderr.write("ui.py: %s\n" % msg)
    sys.exit(1)


def pics(vault, out):
    build = oracle_build(vault)
    dest = out or os.path.join(dd.FIX, "ui")
    man_path = os.path.join(out, "manifest.json") if out else os.path.join(dd.FIX, "manifest", "ui.json")
    tmp_root = os.path.join(dd.WORK, "tmp", "SpecDuke2", "ui", "jobs")
    if os.path.isdir(dest):
        shutil.rmtree(dest)
    os.makedirs(dest)
    shots = []
    for name, lines, names in jobs():
        tmp = os.path.join(tmp_root, name)
        if os.path.isdir(tmp):
            shutil.rmtree(tmp)
        ok, aborted = dd.run_job(lines, tmp, "ui-" + name, vault)
        if not ok:
            die("job %s did not finish (aborted %s)" % (name, aborted))
        for nm in names:
            ui = dict(l.split(" ", 1) for l in open(os.path.join(tmp, nm + ".ui")).read().splitlines() if " " in l)
            w, h = int(ui["width"]), int(ui["height"])
            pix = open(os.path.join(tmp, nm + ".pix"), "rb").read()
            rgb = open(os.path.join(tmp, nm + ".rgb"), "rb").read()
            if len(pix) != w * h or len(rgb) != 768:
                die("%s: sizes" % nm)
            with open(os.path.join(dest, nm + ".png"), "wb") as f:
                f.write(png_indexed(w, h, pix, rgb))
            shutil.copy(os.path.join(tmp, nm + ".ui"), os.path.join(dest, nm + ".ui"))
            shots.append(dict(picture=nm + ".png", job=name, screen=ui.get("screen"), args=ui.get("args"),
                              totalclock=int(ui["totalclock"])))
        shutil.rmtree(tmp)
        print("%s: %d pictures" % (name, len(names)), flush=True)
    files = []
    for fn in sorted(os.listdir(dest)):
        p = os.path.join(dest, fn)
        files.append(dict(path=fn, bytes=os.path.getsize(p), sha256=dd.sha256_file(p)))
    grp = os.path.join(dd.DATA, "DUKE3D.GRP")
    man = dict(format=1, kind="front-end pictures", spec="docs/specs/duke-ui.md", oracle=build,
               jobs=[dict(name=n, lines=l) for n, l, _ in jobs()], pictures=shots,
               data={"DUKE3D.GRP": dict(bytes=os.path.getsize(grp), sha256=dd.sha256_file(grp))},
               settings=dict(renderer="classic 8-bit software renderer, the game's own front-end drawing",
                             palette="the .rgb the oracle wrote (the palette shown, before fades)"),
               files=files)
    os.makedirs(os.path.dirname(man_path), exist_ok=True)
    with open(man_path, "w") as f:
        json.dump(man, f, indent=1, sort_keys=True)
        f.write("\n")
    print("%d files in %s, manifest %s" % (len(files), dest, man_path))


def read_png(path):
    """(w, h, pixel indices) of a picture written by png_indexed (filter 0 rows)."""
    b = open(path, "rb").read()
    p, idat, w, h = 8, b"", 0, 0
    while p < len(b):
        n = struct.unpack_from(">I", b, p)[0]
        t = b[p + 4:p + 8]
        d = b[p + 8:p + 8 + n]
        if t == b"IHDR":
            w, h = struct.unpack_from(">II", d, 0)
        elif t == b"IDAT":
            idat += d
        p += 12 + n
    raw = zlib.decompress(idat)
    return w, h, b"".join(raw[y * (w + 1) + 1:(y + 1) * (w + 1)] for y in range(h))


class Checker:
    def __init__(self):
        self.grp = dd.Grp()
        self.art = dd.Art(self.grp)
        pal = dd.read_file("PALETTE.DAT", self.grp)
        shades = struct.unpack_from("<H", pal, 768)[0]
        self.shade = pal[770:770 + 256 * shades]
        lk = dd.read_file("LOOKUP.DAT", self.grp)
        self.remap = {lk[1 + 257 * i]: lk[2 + 257 * i:258 + 257 * i] for i in range(lk[0])}
        self.pix = {}
        self.fails = 0

    def frame(self, name):
        if name not in self.pix:
            self.pix[name] = read_png(os.path.join(dd.FIX, "ui", name + ".png"))
        return self.pix[name]

    def tile(self, name, t, x, y, shade=0, pal=0, centred=False):
        """(equal, opaque) for tile t drawn at (x, y) (corner, or centred with its offsets)."""
        W, H, fr = self.frame(name)
        w, h = self.art.size(t)
        px = self.art.pixels(t, self.grp)
        if centred:
            xo, yo = self.art.offsets(t)
            x, y = x - ((w >> 1) + xo), y - ((h >> 1) + yo)
        ok = tot = 0
        for i in range(w):
            for j in range(h):
                c = px[i * h + j]
                if c == 255 or not (0 <= x + i < W and 0 <= y + j < H):
                    continue
                if pal:
                    c = self.remap[pal][c]
                tot += 1
                ok += fr[(y + j) * W + x + i] == self.shade[shade * 256 + c]
        return ok, tot

    def text(self, name, font, s, x, y, shade=0, pal=0):
        """A text drawn glyph by glyph as section 2 says; x None: centred by the font's rule."""
        art = self.art
        if x is None:
            x = big_text(art, s)[1] if font == "big" else 160 - (small_width(art, s) >> 1)
        ok = tot = 0
        for ch in s:
            if font == "big":
                t = big_glyph(ch, False)
                if t is None:
                    x += 5
                    continue
                adv = art.size(t)[0]
            else:
                if ch == " ":
                    x += 5
                    continue
                t = SMALL + ord(ch) - 33
                adv = 8 if ch.isdigit() else art.size(t)[0]
            a, b = self.tile(name, t, x, y, shade, pal)
            ok, tot, x = ok + a, tot + b, x + adv
        return ok, tot

    def report(self, label, res, exact):
        ok, tot = res
        bad = exact and ok != tot
        self.fails += bad
        print("%-58s %6d / %-6d %s" % (label, ok, tot, "FAIL" if bad else ("exact" if exact else "partly covered")))


def check_fixtures():
    c = Checker()
    m, ep, sk, op, sn, q = ("menu-main-0-320x200", "menu-episode-0-320x200", "menu-skill-1-320x200",
                            "menu-options-0-320x200", "menu-sound-0-320x200", "menu-quit-320x200")
    c.report("title-logo: 2492 at (0, 0)", c.tile("title-logo-320x200", 2492, 0, 0), True)
    c.report("title-0: 2493 at (0, 0)", c.tile("title-0-320x200", 2493, 0, 0), True)
    c.report("menu-main: logo 2499 centred (160, 28) (the seal covers part)", c.tile(m, 2499, 160, 28, centred=True), False)
    c.report("menu-main: seal 2503 centred (260, 36)", c.tile(m, 2503, 260, 36, centred=True), True)
    for k, s in enumerate(("NEW GAME", "OPTIONS", "LOAD GAME", "HELP", "CREDITS", "QUIT")):
        c.report("menu-main: %s centred, top %d" % (s, 55 + 16 * k), c.text(m, "big", s, None, 55 + 16 * k), True)
    for x in (50, 270):
        c.report("menu-main: 2813 shade 4 centred (%d, 63)" % x, c.tile(m, 2813, x, 63, 4, centred=True), True)
    W, H, fr = c.frame("menu-main-0-640x480")
    px, th = c.art.pixels(1141, c.grp), c.art.size(1141)[1]
    c.report("menu-main 640: 1141 shade 8 repeated, rows 430..479",
             (sum(fr[y * W + x] == c.shade[8 * 256 + px[(x % 128) * th + y % 128]] for x in range(W) for y in range(430, H)),
              W * (H - 430)), True)
    c.report("menu-episode: bar 2457 shade 16 centred (160, 19) (title covers part)",
             c.tile(ep, 2457, 160, 19, 16, centred=True), False)
    c.report("menu-episode: SELECT AN EPISODE centred, top 12", c.text(ep, "big", "SELECT AN EPISODE", None, 12), True)
    for k, s in enumerate(("L.A. MELTDOWN", "LUNAR APOCALYPSE", "SHRAPNEL CITY", "THE BIRTH", "USER MAP")):
        c.report("menu-episode: %s centred, top %d" % (s, 48 + 20 * k), c.text(ep, "big", s, None, 48 + 20 * k), True)
    c.report("menu-episode: 2813 centred (50, 56)", c.tile(ep, 2813, 50, 56, 4, centred=True), True)
    for k, s in enumerate(("PIECE OF CAKE", "LET'S ROCK", "COME GET SOME", "DAMN I'M GOOD")):
        c.report("menu-skill: %s centred, top %d" % (s, 58 + 19 * k), c.text(sk, "big", s, None, 58 + 19 * k), True)
    c.report("menu-skill: 2813 centred (270, 85)", c.tile(sk, 2813, 270, 85, 4, centred=True), True)
    for k, s in enumerate(("GAME OPTIONS", "SOUND OPTIONS", "VIDEO SETTINGS", "INPUT SETTINGS", "PARENTAL LOCK")):
        c.report("menu-options: %s centred, top %d" % (s, 43 + 18 * k), c.text(op, "big", s, None, 43 + 18 * k), True)
    for k, s in enumerate(("SOUND", "MUSIC", "SOUND VOLUME", "MUSIC VOLUME", "DUKE TALK", "AMBIENCE", "FLIP STEREO")):
        c.report("menu-sound: %s pal 1 at (40, %d)" % (s, 38 + 16 * k), c.text(sn, "big", s, 40, 38 + 16 * k, pal=1), True)
    c.report("menu-sound: OFF pal 1 at (240, 38)", c.text(sn, "big", "OFF", 240, 38, pal=1), True)
    c.report("menu-sound: 2813 centred (19, 46)", c.tile(sn, 2813, 19, 46, 4, centred=True), True)
    c.report("menu-quit: question centred, y 90", c.text(q, "small", "Are you sure you want to quit?", None, 90), True)
    c.report("menu-quit: (Y/N) centred, y 99", c.text(q, "small", "(Y/N)", None, 99), True)
    c.report("menu-quit: 2813 centred (165, 120)", c.tile(q, 2813, 165, 120, 4, centred=True), True)
    ld = "menu-load-0-320x200"
    c.report("menu-load: LOAD GAME centred, top 12", c.text(ld, "big", "LOAD GAME", None, 12), True)
    c.report("menu-load: EMPTY at (69, 58)", c.text(ld, "big", "EMPTY", 69, 58), True)
    c.report("menu-load: 2813 centred (207, 50)", c.tile(ld, 2813, 207, 50, 4, centred=True), True)
    for k in range(10):
        c.report("menu-load: box 2495 shade 24 centred (251, %d)" % (56 + 12 * k),
                 c.tile(ld, 2495, 251, 56 + 12 * k, 24, centred=True), True)
    c.report("menu-help: 3280 at (0, 0)", c.tile("menu-help-0-320x200", 3280, 0, 0), True)
    c.report("menu-credits: 2504 centred (160, 100)", c.tile("menu-credits-0-320x200", 2504, 160, 100, centred=True), True)
    lo = "loading-1-1-320x200"
    c.report("loading-1-1: ENTERING centred, top 78", c.text(lo, "big", "ENTERING", None, 78), True)
    c.report("loading-1-1: HOLLYWOOD HOLOCAUST centred, top 102", c.text(lo, "big", "HOLLYWOOD HOLOCAUST", None, 102), True)
    pm = "pause-main-0-320x200"
    c.report("pause-main: logo 2499 centred (160, 32) (the seal covers part)", c.tile(pm, 2499, 160, 32, centred=True), False)
    for k, s in enumerate(("NEW GAME", "SAVE GAME", "LOAD GAME", "OPTIONS", " HELP", "QUIT TO TITLE", "QUIT GAME")):
        c.report("pause-main: %r centred, top %d" % (s, 55 + 16 * k), c.text(pm, "big", s, None, 55 + 16 * k), True)
    c.report("paused: GAME PAUSED centred, top 88", c.text("paused-320x200", "big", "GAME PAUSED", None, 88), True)
    c.report("message-72: quote centred, y 0",
             c.text("message-72-320x200", "small", "YELLOW ACCESS CARD REQUIRED", None, 0), True)
    b = "bonus-620-320x200"
    c.report("bonus-620: figure 3241 at (199, 31)", c.tile(b, 3241, 199, 31), False)
    c.report("bonus-e80: figure 3243 at (199, 31)", c.tile("bonus-e80-320x200", 3243, 199, 31), False)
    c.report("bonus-620: level name centred, top 2", c.text(b, "big", "HOLLYWOOD HOLOCAUST", None, 2), True)
    c.report("bonus-620: COMPLETED centred, top 18", c.text(b, "big", "COMPLETED", None, 18), True)
    c.report("bonus-620: prompt shade 16 centred, y 192", c.text(b, "small", "PRESS ANY KEY TO CONTINUE", None, 192, 16), True)
    for s, y in (("Your Time:", 68), ("Par Time:", 78), ("3D Realms' Time:", 88), ("Your Best Time:", 98),
                 ("Enemies Killed:", 113), ("Enemies Left:", 123), ("Secrets Found:", 138), ("Secrets Missed:", 148)):
        c.report("bonus-620: %s at (10, %d)" % (s, y), c.text(b, "small", s, 10, y), False)
    for s, x, y in (("00:03", 151, 68), ("01:45", 151, 78), ("00:53", 151, 88), ("None", 151, 98),
                    ("0", 150, 113), ("33", 150, 123), ("0", 150, 138), ("8", 150, 148)):
        c.report("bonus-620: value %s at (%d, %d) (digits overlap)" % (s, x, y), c.text(b, "small", s, x, y), False)
    c.report("victory-0: 3260 at (0, 50)", c.tile("victory-0-320x200", 3260, 0, 50), True)
    c.report("victory-500: boss 3263 at (86, 59)", c.tile("victory-500-320x200", 3263, 86, 59), True)
    c.report("victory-800: boss 3268 at (86, 59) (breathing covers part)", c.tile("victory-800-320x200", 3268, 86, 59), False)
    c.report("victory-800: breathing 3261 at (176, 59)", c.tile("victory-800-320x200", 3261, 176, 59), True)
    c.report("end1-0: 3292 at (0, 0)", c.tile("end1-0-320x200", 3292, 0, 0), True)
    c.report("end2-0: 3293 at (0, 0)", c.tile("end2-0-320x200", 3293, 0, 0), True)
    for s, y in (("THANKS TO ALL OUR", 48), ("FANS FOR GIVING", 64), ("US BIG HEADS.", 80),
                 ("LOOK FOR A DUKE NUKEM 3D", 106), ("SEQUEL SOON.", 122)):
        c.report("end4-0: %s centred, top %d" % (s, y), c.text("end4-0-320x200", "big", s, None, y), True)
    print("%d exact checks failed" % c.fails)
    if c.fails:
        sys.exit(1)


def main():
    if sys.argv[1:2] == ["survey"]:
        survey()
    elif sys.argv[1:2] == ["check"]:
        check_fixtures()
    elif sys.argv[1:2] == ["pics"]:
        a = sys.argv[2:]
        vault = a[a.index("--vault") + 1] if "--vault" in a else VAULT
        out = a[a.index("--out") + 1] if "--out" in a else None
        pics(vault, out)
    else:
        sys.stderr.write("usage: ui.py survey | check | pics [--vault D] [--out DIR]\n")
        sys.exit(1)


if __name__ == "__main__":
    main()
