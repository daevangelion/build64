#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Shadow Warrior oracle: online-play measurements for docs/specs/sw-net.md
(dirty side only; enters the vault through `podman unshare`). Needs an oracle
built with patch 0050 (job commands `botinput`, `netpredict`, `nettrace`;
test/oracle/sw/USAGE.txt); patch 0051 adds the weapon-layer classes (trace
version 2).

  net.py capture [<run>...]  run the capture set below (default: all) into
                             $B64_ORACLE_TMP/net/<run>/ and analyse each
  net.py reanalyse <run>...  analyse the kept trace $B64_ORACLE_TMP/net/<run>/run.net
                             again into the run's result file
  net.py analyse <file.net>  analyse one net trace (prints the summary)
  net.py census              the multiplayer maps of the three games: start
                             points, items by class, moving sectors, teleports
                             (no oracle run; -> fixtures/sw/net/census.json)
  net.py carriers            single player standing on each sector object of
                             seven Shadow Warrior maps for 400 ticks: the
                             prediction against the carrier's own move
                             (-> fixtures/sw/net/carriers.json)

Each run records a net trace: per tick and per player the position, the
results of the game's own movement-only prediction made from the state before
the tick and from the state just before the player's move (with a check that
it changed nothing), the words of the player record the movement wrote, the
words that changed in the tick, the weapon-layer (panel) sprites; the world
records that changed; the sound requests with the players whose listener
hears them (docs/specs/sw-audio.md 3.2).

The analysis codes each tick's changes for every client with the frame coding
of docs/design/net-qw.md 4.3 (as built, section 14): a model of the coder, not
the engine's coder. Results: $B64_WORK/fixtures/sw/net/<run>.json.
B64_SW_ORACLE names the oracle directory in the vault (default
~/.build64-dirty/oracle-sw).
"""
import collections
import json
import math
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import capture  # noqa: E402

ORACLE = os.environ.get("B64_SW_ORACLE", "~/.build64-dirty/oracle-sw")
OUT = os.path.join(capture.FIX, "net")
TMP = os.path.join(capture.TMP, "net")
INPUT = os.path.join(capture.FIX, "input")

# netopts: monsters kill time markers team hurt nuke (the menu's values)
RUNS = {
    # the fixture set, replayed from its packets
    "dmtank": dict(game="sw", map="23", players=2, gametype=1, netopts=[0, 0, 0, 1, 0, 0, 1], ticks=600,
                   packets=["dmtank-duel-p0.txt", "dmtank-duel-p1.txt"]),
    # computer players (the game's own) on the deathmatch maps; botskill 3 so that they fire
    "bots4-tank": dict(game="sw", map="23", players=4, gametype=1, netopts=[0, 0, 0, 1, 0, 0, 1], ticks=12000,
                       bots=15, botskill=3),
    "bots4-dmwoods": dict(game="sw", map="24", players=4, gametype=1, netopts=[0, 0, 0, 1, 0, 0, 1],
                          ticks=6000, bots=15, botskill=3),
    "bots4-dmshrin": dict(game="sw", map="25", players=4, gametype=1, netopts=[0, 0, 0, 1, 0, 0, 1],
                          ticks=6000, bots=15, botskill=3),
    "bots4-rush": dict(game="sw", map="26", players=4, gametype=1, netopts=[0, 0, 0, 1, 0, 0, 1], ticks=6000,
                       bots=15, botskill=3),
    "bots4-shotgun": dict(game="sw", map="27", players=4, gametype=1, netopts=[0, 0, 0, 1, 1, 0, 1],
                          ticks=6000, bots=15, botskill=3),
    "bots4-dmdrop": dict(game="sw", map="28", players=4, gametype=1, netopts=[0, 0, 0, 1, 1, 0, 1],
                         ticks=6000, bots=15, botskill=3),
    # Wanton Destruction's deathmatch maps: WDDM02 carries 12 sector objects, WDCTF is its CTF map
    "wt-bots4-wddm02": dict(game="wt", map="WDDM02.MAP", players=4, gametype=1, netopts=[0, 0, 0, 1, 0, 0, 1],
                            ticks=6000, bots=15, botskill=3),
    "wt-bots4-wdctf": dict(game="wt", map="WDCTF.MAP", players=4, gametype=1, netopts=[0, 0, 0, 1, 1, 0, 1],
                           ticks=6000, bots=15, botskill=3),
    # co-operative with monsters (skill 2 = menu value 3), computer players
    "coop4-bullet": dict(game="sw", map="1", players=4, gametype=3, netopts=[3, 0, 0, 1, 0, 0, 1], ticks=6000,
                         bots=15, botskill=3),
    "coop4-yamato": dict(game="sw", map="18", players=4, gametype=3, netopts=[3, 0, 0, 1, 0, 0, 1],
                         ticks=6000, bots=15, botskill=3),
    # 8 players from controller scripts (the game's own computer players crash the oracle at 8):
    # seeded random running, turning, strafing, firing, jumps, weapon keys and operate
    # (which also respawns), made by scripts() below
    "inp8-tank": dict(game="sw", map="23", players=8, gametype=1, netopts=[0, 0, 0, 1, 0, 0, 1], ticks=6000,
                      scripts=1),
    "wt-inp8-wddm02": dict(game="wt", map="WDDM02.MAP", players=8, gametype=1, netopts=[0, 0, 0, 1, 0, 0, 1],
                           ticks=6000, scripts=2),
}

R_V = 22000          # net-qw.md 5: the N64's visible distance
HEADER_BITS = 110    # net-qw.md 4.4
SND_BITS = 70        # net-qw.md 4.4
# panel sprite classes of trace version 2 (patch 0051)
PANEL_CLASSES = ("weapon_own", "weapon_other", "status_area", "other")


def die(msg):
    sys.stderr.write("net.py: %s\n" % msg)
    sys.exit(1)


# ------------------------------------------------------------------ reading

SECT_FMT = "<hhiihhhhbBBBhhbBBBBBhhh"
SECT_NAMES = ("wallptr wallnum ceilingz floorz ceilingstat floorstat ceilingpicnum ceilingheinum ceilingshade "
              "ceilingpal ceilingxpanning ceilingypanning floorpicnum floorheinum floorshade floorpal "
              "floorxpanning floorypanning visibility filler lotag hitag extra").split()
WALL_FMT = "<iihhhhhhbBBBBBhhh"
WALL_NAMES = ("x y point2 nextwall nextsector cstat picnum overpicnum shade pal xrepeat yrepeat xpanning "
              "ypanning lotag hitag extra").split()
SPR_FMT = "<iiihhbBBBBBbbhhhhhhhhhh"
SPR_NAMES = ("x y z cstat picnum shade pal clipdist filler xrepeat yrepeat xoffset yoffset sectnum statnum "
             "ang owner xvel yvel zvel lotag hitag extra").split()
assert struct.calcsize(SECT_FMT) == 40 and struct.calcsize(WALL_FMT) == 32 and struct.calcsize(SPR_FMT) == 44


class Rd:
    def __init__(self, b):
        self.b, self.o = b, 0

    def i(self, n=1):
        v = struct.unpack_from("<%di" % n, self.b, self.o)
        self.o += 4 * n
        return v if n > 1 else v[0]

    def u16s(self, n):
        v = struct.unpack_from("<%dH" % n, self.b, self.o)
        self.o += 2 * n
        return v

    def rec(self, fmt, size):
        v = struct.unpack_from(fmt, self.b, self.o)
        self.o += size
        return v


def read_net(path):
    data = open(path, "rb").read()
    magic, ver, nsec, nwall, npl, pool, pwords, uwords, pred = struct.unpack_from("<4s8i", data, 0)
    if magic != b"B64N" or ver not in (1, 2):
        die("%s: not a net trace" % path)
    hdr = dict(version=ver, numsectors=nsec, numwalls=nwall, players=npl, pool=pool, pwords=pwords, uwords=uwords,
               predict=pred)
    off, recs = 36, []
    while off < len(data):
        n = struct.unpack_from("<i", data, off)[0]
        recs.append(parse_rec(Rd(data[off + 4:off + 4 + n]), ver))
        off += 4 + n
    return hdr, recs


def parse_rec(r, ver):
    t = dict(tick=r.i())
    np_ = r.i()
    pl = []
    for _ in range(np_):
        sn, x, y, z, ang, horiz, sect, st, health, kills = r.i(10)
        so = r.i(5)
        ps = r.i(6)
        pm = r.i(6)
        mw = r.u16s(r.i())
        mu = r.u16s(r.i())
        tw = r.u16s(r.i())
        n = r.i()
        tu = r.u16s(n) if n >= 0 else None
        panel = r.i(5)
        # version 2 (patch 0051): per panel class (PANEL_CLASSES) the count and the changed or added
        pcls = r.i(2 * len(PANEL_CLASSES)) if ver >= 2 else None
        pl.append(dict(sprite=sn, x=x, y=y, z=z, ang=ang, horiz=horiz, sect=sect, st=st, health=health,
                       kills=kills, so=so, ps=ps, pm=pm, mw=mw, mu=mu, tw=tw, tu=tu, panel=panel, pcls=pcls))
    t["players"] = pl
    t["sect"] = [(r.i(), r.rec(SECT_FMT, 40)) for _ in range(r.i())]
    t["wall"] = [(r.i(), r.rec(WALL_FMT, 32)) for _ in range(r.i())]
    t["spr"] = [(r.i(), r.rec(SPR_FMT, 44)) for _ in range(r.i())]
    t["rem"] = [r.i() for _ in range(r.i())]
    t["snd"] = [r.i(8) for _ in range(r.i())]
    t["krand"], t["live"] = r.i(2)
    t["sectuser"], t["somoved"] = r.i(2)
    return t


def read_fields(path):
    out = []
    for line in open(path):
        if line.startswith("#"):
            continue
        nm, off, size = line.split()
        out.append((nm, int(off), int(size)))
    return out


def word_names(fields, nwords):
    """Name of the member(s) each 4-byte word of the player record holds."""
    names = [[] for _ in range(nwords)]
    for nm, off, size in fields:
        for w in range(off // 4, (off + size + 3) // 4):
            if w < nwords and nm not in names[w]:
                names[w].append(nm)
    return ["+".join(n) if n else "(pad)" for n in names]


# ------------------------------------------------------------------ coding model

def vbits(n):
    return 5 * max(1, (int(n).bit_length() + 3) // 4)


def zvbits(n):
    return vbits(2 * n if n >= 0 else -2 * n - 1)


def esc(v, lo, w, full=32):
    return 1 + w if 0 <= v - lo < (1 << w) else 1 + full


class Boxes:
    """net-qw.md 4.3: per sector the box of its wall points and its floor and
    ceiling at map load, widened by 1,024 in x, y and 16,384 in z."""

    def __init__(self, sect0, wall0):
        self.box, self.wsect = {}, {}
        for i, s in sect0.items():
            ptr, num = s[0], s[1]
            xs = [wall0[w][0] for w in range(ptr, ptr + num) if w in wall0]
            ys = [wall0[w][1] for w in range(ptr, ptr + num) if w in wall0]
            for w in range(ptr, ptr + num):
                self.wsect[w] = i
            if not xs:
                xs = ys = [0]
            x0, x1 = min(xs) - 1024, max(xs) + 1024
            y0, y1 = min(ys) - 1024, max(ys) + 1024
            z0, z1 = min(s[2], s[3]) - 16384, max(s[2], s[3]) + 16384
            self.box[i] = (x0, y0, z0, (x1 - x0).bit_length(), (y1 - y0).bit_length(), (z1 - z0).bit_length(),
                           (x0 + x1) // 2, (y0 + y1) // 2, math.hypot(x1 - x0, y1 - y0) / 2)

    def pos_bits(self, sect, x, y, z, which):
        b = self.box.get(sect)
        if b is None:
            return 33 * len(which)
        n = 0
        for k in which:
            if k == 0:
                n += esc(x, b[0], b[3])
            elif k == 1:
                n += esc(y, b[1], b[4])
            else:
                n += esc(z, b[2], b[5])
        return n


SPR_GROUPS = (("sect", ("sectnum", "statnum")), ("pos", ("x", "y", "z")), ("ang", ("ang",)),
              ("pic", ("picnum", "cstat", "shade", "pal", "filler")),
              ("shape", ("clipdist", "xrepeat", "yrepeat", "xoffset", "yoffset")),
              ("game", ("owner", "xvel", "yvel", "zvel", "lotag", "hitag", "extra")))
SI = {n: i for i, n in enumerate(SPR_NAMES)}
WIDTH = dict(sectnum=16, statnum=16, picnum=16, cstat=16, shade=8, pal=8, filler=8, clipdist=8, xrepeat=8,
             yrepeat=8, xoffset=8, yoffset=8, owner=16, xvel=16, yvel=16, zvel=16, lotag=16, hitag=16, extra=16)


def sprite_bits(boxes, old, new, excl, extra_bytes):
    """Bits of one sprite item (without the list bit and gap): place when old
    is None, else an update of the changed groups; 0 when nothing changed."""
    if old is None:
        n = 2 + 16 + 16 + 6 + boxes.pos_bits(new[SI["sectnum"]], new[0], new[1], new[2], (0, 1, 2)) + 12
        for g, names in SPR_GROUPS[3:]:
            n += sum(WIDTH[f] for f in names if f not in excl)
        return n + 8 * extra_bytes
    n = 0
    for g, names in SPR_GROUPS:
        ch = [f for f in names if f not in excl and old[SI[f]] != new[SI[f]]]
        if not ch:
            continue
        if g == "pos":
            n += 3 + boxes.pos_bits(new[SI["sectnum"]], new[0], new[1], new[2], [SI[f] for f in ch])
        elif g == "ang":
            n += 12 if 0 <= new[SI["ang"]] < 2048 else 17
        elif g == "sect":
            n += 2 + sum(WIDTH[f] for f in ch) + 6
        else:
            n += len(names) + sum(WIDTH[f] for f in ch)
    if n == 0:
        return 0
    return 2 + 7 + n


SECT_GROUPS = (("geo", ("ceilingz", "floorz", "ceilingstat", "floorstat", "ceilingheinum", "floorheinum")),
               ("fdisp", ("floorpicnum", "floorshade", "floorpal", "floorxpanning", "floorypanning")),
               ("cdisp", ("ceilingpicnum", "ceilingshade", "ceilingpal", "ceilingxpanning", "ceilingypanning")),
               ("odisp", ("visibility", "filler")), ("tags", ("lotag", "hitag", "extra")))
SECI = {n: i for i, n in enumerate(SECT_NAMES)}
WALL_GROUPS = (("pts", ("x", "y")), ("cstat", ("cstat",)),
               ("disp", ("picnum", "overpicnum", "shade", "pal", "xrepeat", "yrepeat", "xpanning", "ypanning")),
               ("tags", ("lotag", "hitag", "extra")))
WALI = {n: i for i, n in enumerate(WALL_NAMES)}
SWIDTH = dict(ceilingstat=16, floorstat=16, ceilingheinum=16, floorheinum=16, floorpicnum=16, floorshade=8,
              floorpal=8, floorxpanning=8, floorypanning=8, ceilingpicnum=16, ceilingshade=8, ceilingpal=8,
              ceilingxpanning=8, ceilingypanning=8, visibility=8, filler=8, lotag=16, hitag=16, extra=16)
WWIDTH = dict(cstat=16, picnum=16, overpicnum=16, shade=8, pal=8, xrepeat=8, yrepeat=8, xpanning=8, ypanning=8,
              lotag=16, hitag=16, extra=16)


def sector_bits(boxes, i, old, new, groups):
    n = 0
    for g, names in SECT_GROUPS:
        if g not in groups:
            continue
        ch = [f for f in names if old[SECI[f]] != new[SECI[f]]]
        if not ch:
            continue
        n += len(names)
        for f in ch:
            if f in ("ceilingz", "floorz"):
                b = boxes.box[i]
                n += esc(new[SECI[f]], b[2], b[5])
            else:
                n += SWIDTH[f]
    return 6 + n if n else 0


def wall_bits(boxes, i, old, new, groups):
    n = 0
    for g, names in WALL_GROUPS:
        if g not in groups:
            continue
        ch = [f for f in names if old[WALI[f]] != new[WALI[f]]]
        if not ch:
            continue
        n += len(names) if len(names) > 1 else 0
        for f in ch:
            if f in ("x", "y"):
                b = boxes.box[boxes.wsect[i]]
                n += esc(new[WALI[f]], b[0] if f == "x" else b[1], b[3] if f == "x" else b[4])
            else:
                n += WWIDTH[f]
    return 5 + n if n else 0


# ------------------------------------------------------------------ analysis

POINTERS = ("remote_sprite", "sop_remote", "sop", "hi_sectp", "lo_sectp", "hi_sp", "lo_sp", "last_camera_sp",
            "SpriteP", "UnderSpriteP", "DoPlayerAction", "sop_control", "sop_riding", "PanelSpriteList_Next",
            "PanelSpriteList_Prev", "CurWpn", "Wpn", "Chops", "InventorySprite", "InventorySelectionBox",
            "MiniBarHealthBox", "MiniBarAmmo", "MiniBarHealthBoxDigit", "MiniBarAmmoDigit")
VIEWONLY = ("oposx", "oposy", "oposz", "oang", "ohoriz", "six", "siy", "siz", "siang", "scr_x", "scr_y", "oscr_x",
            "oscr_y", "scr_xvect", "scr_yvect", "scr_ang", "oscr_ang", "scr_sectnum", "view_outside_dang",
            "circle_camera_ang", "circle_camera_dist", "camera_dist", "camera_check_time_delay", "temp_pal",
            "input", "KeyPressFlags", "PlayerTalking", "TalkVocnum", "TalkVocHandle", "nukevochandle", "Reverb")


def pct(a, b):
    return round(100.0 * a / b, 2) if b else None


def quant(v, qs=(50, 95, 99, 100)):
    if not v:
        return {}
    s = sorted(v)
    return {("max" if q == 100 else "p%d" % q): s[min(len(s) - 1, int(len(s) * q / 100))] for q in qs} | \
        {"mean": round(sum(s) / len(s), 2)}


MOVERS = (2, 4, 6, 7, 9)  # sprite statnums of monsters and missiles (enemy, missile, the skip-4 lists)


def world_causes(recs, rows):
    """Misses where the prediction from the move's start was exact but the one
    from the tick's start was not, by what moved first in the tick: the floor
    of the player's sector (z-only miss), another player with a lower number
    (moves earlier) within 2,500 units at the tick's start, a monster or
    missile that moved within 1,200 units, else unknown."""
    want = collections.defaultdict(list)
    for n, p in rows:
        want[n].append(p)
    out = collections.Counter()
    cur_spr, cur_floor = {}, {}
    for n, t in enumerate(recs):
        moved_floor = set()
        for i, r in t["sect"]:
            f = r[SECI["floorz"]]
            if i in cur_floor and cur_floor[i] != f:
                moved_floor.add(i)
            cur_floor[i] = f
        for p in want.get(n, ()):
            q = t["players"][p]
            a = recs[n - 1]["players"]
            mine = {x["sprite"] for x in t["players"]}
            if q["ps"][1] == 0 and q["ps"][2] == 0 and q["sect"] in moved_floor:
                k = "floor of the player's sector moved"
            elif any(math.hypot(q["x"] - a[j]["x"], q["y"] - a[j]["y"]) < 2500 for j in range(p)):
                k = "a player that moves earlier in the tick is near"
            elif any(i not in mine and r[SI["statnum"]] in MOVERS and i in cur_spr and
                     cur_spr[i][:3] != r[:3] and math.hypot(r[0] - q["x"], r[1] - q["y"]) < 1200
                     for i, r in t["spr"]):
                k = "a monster or missile moved near"
            else:
                k = "unknown"
            out[k] += 1
        for i, r in t["spr"]:
            cur_spr[i] = r
        for i in t["rem"]:
            cur_spr.pop(i, None)
    return dict(out.most_common())


def analyse(path, name):
    hdr, recs = read_net(path)
    fields = read_fields(path[:-4] + ".netfields")
    wn = word_names(fields, hdr["pwords"])
    npl = hdr["players"]
    base = lambda nm: nm.split("+")[0].split("[")[0]  # noqa: E731
    out = dict(run=name, ticks=len(recs) - 1, players=npl, numsectors=hdr["numsectors"], numwalls=hdr["numwalls"])

    # --- prediction (G1)
    pred = []
    causes = collections.Counter()
    world_rows, move_rows = [], []
    for p in range(npl):
        c = collections.Counter()
        prev = None
        for n, t in enumerate(recs[1:], 1):
            q = t["players"][p]
            ps, pm, st = q["ps"][0], q["pm"][0], q["st"]
            if not ps & 1:
                prev = q
                continue
            c["ticks"] += 1
            c["sidefx_start"] += bool(ps & 2)
            c["sidefx_move"] += bool(pm & 2)
            c["krand_start"] += bool(ps & 16)
            c["exact_start"] += bool(ps & 4)
            c["exact_move"] += bool(pm & 4)
            c["sect_start"] += bool(ps & 8)
            if st & 1:
                c["dead"] += 1
                c["exact_dead"] += bool(ps & 4)
            if st & 8:
                c["riding"] += 1
                c["exact_riding"] += bool(ps & 4)
            if not ps & 4:
                jump = prev is not None and (abs(q["x"] - prev["x"]) > 1024 or abs(q["y"] - prev["y"]) > 1024)
                if st & 1:
                    k = "dead"
                elif jump:
                    k = "jump (respawn, teleport)"
                elif st & 4 or st & 32:
                    k = "driving or remote"
                elif st & 8:
                    k = "riding a sector object"
                elif st & 16:
                    k = "health changed in the tick"
                elif pm & 1 and not pm & 4:
                    k = "the move itself differs from the prediction"
                    move_rows.append(dict(tick=t["tick"], player=p, miss=q["ps"][1:6], sect=q["sect"]))
                else:
                    k = "the world moved before the player's move"
                    world_rows.append((n, p))
                causes[k] += 1
            prev = q
        c["exact_start_pct"] = pct(c["exact_start"], c["ticks"])
        c["exact_move_pct"] = pct(c["exact_move"], c["ticks"])
        alive = c["ticks"] - c["dead"]
        c["exact_start_alive_pct"] = pct(c["exact_start"] - c["exact_dead"], alive)
        pred.append(dict(c))
    out["prediction"] = dict(per_player=pred, miss_causes=dict(causes.most_common()),
                             world_moved=world_causes(recs, world_rows), move_differs=move_rows[:200])

    # --- reach: the player's move per tick (alive, no jump over 1,024); stuck windows
    steps, stuck, windows = [], 0, 0
    for p in range(npl):
        hist = []
        for a, b in zip(recs[1:], recs[2:]):
            qa, qb = a["players"][p], b["players"][p]
            if qa["st"] & 1 or qb["st"] & 1:
                hist = []
                continue
            d = math.hypot(qb["x"] - qa["x"], qb["y"] - qa["y"])
            if d <= 1024:
                steps.append(int(d))
            hist.append((qb["x"], qb["y"]))
            if len(hist) == 200:
                windows += 1
                stuck += math.hypot(hist[-1][0] - hist[0][0], hist[-1][1] - hist[0][1]) < 64
                hist = []
    out["reach"] = dict(step_per_tick=quant(steps), windows_5s=windows, windows_5s_under_64=stuck)

    out["carrier"] = carrier_stats(recs, npl)
    out["sector_records_changed_ticks"] = sum(1 for t in recs[1:] if t["sectuser"])
    out["sector_objects_moving_ticks"] = sum(1 for t in recs[1:] if t["somoved"])
    out["item_hidden_ticks"] = item_respawns(recs)
    return analyse_records(out, recs, hdr, wn, npl, base)


def item_respawns(recs):
    """Ticks an item sprite stays invisible (taken, waiting to respawn), by class."""
    cls = {}
    since = {}
    durs = collections.defaultdict(list)
    first = {i: ITEM_CLASS.get(r[SI["picnum"]]) for i, r in recs[0]["spr"]}
    for t in recs:
        for i, r in t["spr"]:
            c = first.get(i)
            if c is None:
                continue
            hidden = r[SI["cstat"]] < 0
            if hidden and i not in since:
                since[i] = t["tick"]
                cls[i] = c
            elif not hidden and i in since:
                durs[cls[i]].append(t["tick"] - since.pop(i))
        for i in t["rem"]:
            since.pop(i, None)
            first.pop(i, None)
    return {c: quant(v) | {"n": len(v)} for c, v in durs.items()}


def carrier_stats(recs, npl):
    """Ticks on a sector object; the carrier's own move per tick and whether
    the prediction from the tick's start misses by exactly that move."""
    car = collections.Counter()
    for p in range(npl):
        for a, b in zip(recs[1:], recs[2:]):
            qa, qb = a["players"][p], b["players"][p]
            if qb["so"][0] < 0 or qb["st"] & 1:
                continue
            car["ticks"] += 1
            ps = qb["ps"]
            car["exact"] += bool(ps[0] & 4)
            if qa["so"][0] == qb["so"][0]:
                dx, dy, dz = (qb["so"][i] - qa["so"][i] for i in (1, 2, 3))
                da = (qb["so"][4] - qa["so"][4]) & 2047
                car["moving"] += bool(dx or dy or dz or da)
                car["turning"] += bool(da)
                car["move_xy_sum"] += int(math.hypot(dx, dy))
                car["move_xy_max"] = max(car["move_xy_max"], int(math.hypot(dx, dy)))
                if ps[0] & 4:
                    continue
                # prediction error (pred - actual) against minus the carrier's own move
                if (dx or dy or dz) and (ps[1], ps[2], ps[3], ps[4]) == (-dx, -dy, -dz, 0):
                    car["miss_equals_carrier_translation"] += 1
                elif (dx or dy) and (ps[1], ps[2], ps[4]) == (-dx, -dy, 0):
                    car["miss_equals_carrier_xy_not_z"] += 1
                elif (ps[1], ps[2], ps[3]) == (0, 0, 0) and ps[4]:
                    car["miss_angle_only"] += 1
                elif da:
                    car["miss_while_turning"] += 1
                elif abs(ps[1] + dx) <= 16 and abs(ps[2] + dy) <= 16:
                    car["miss_within_16_of_carrier_xy"] += 1
                else:
                    car["miss_other"] += 1
            elif not ps[0] & 4:
                car["miss_boarding"] += 1
    return dict(car)


def analyse_records(out, recs, hdr, wn, npl, base):
    # --- player record words: written by the movement, changed in the tick
    movew = collections.Counter()
    moveu = collections.Counter()
    tickw = collections.Counter()
    ticku = collections.Counter()
    mcount, panel_n, panel_ch, panel_ns = [], [], [], []
    for t in recs[1:]:
        for q in t["players"]:
            movew.update(q["mw"])
            moveu.update(q["mu"])
            tickw.update(q["tw"])
            if q["tu"] is not None:
                ticku.update(q["tu"])
            panel_n.append(q["panel"][0])
            panel_ch.append(q["panel"][1] + q["panel"][2] + q["panel"][3])
            panel_ns.append(q["panel"][4])
    excl = lambda w: base(wn[w]) in POINTERS or base(wn[w]) in VIEWONLY or wn[w] == "(pad)"  # noqa: E731
    moveset = sorted(w for w in movew if not excl(w))
    mset = set(moveset)
    hudset = sorted(w for w in tickw if not excl(w) and w not in mset)
    hset = set(hudset)
    move_changed, hud_changed = [], []
    for t in recs[1:]:
        for q in t["players"]:
            move_changed.append(sum(1 for w in q["tw"] if w in mset) +
                                (sum(1 for w in q["tu"] if w in moveu) if q["tu"] is not None else len(moveu)))
            hud_changed.append(sum(1 for w in q["tw"] if w in hset) +
                               (sum(1 for w in q["tu"] if w not in moveu) if q["tu"] is not None else 0))
    by_field = collections.Counter()
    for w in moveset:
        by_field[base(wn[w])] += 1
    hud_field = collections.Counter()
    for w in hudset:
        hud_field[base(wn[w])] += tickw[w]
    out["player_record"] = dict(
        move_words_player=len(moveset), move_words_user=len(moveu),
        move_fields=sorted(by_field), move_changed_per_tick=quant(move_changed),
        hud_words_player=len(hudset), hud_words_user_changed=len(set(ticku) - set(moveu)),
        hud_fields_by_changes=dict(hud_field.most_common()), hud_changed_per_tick=quant(hud_changed),
        panel_sprites=quant(panel_n), panel_changed_per_tick=quant(panel_ch),
        panel_sprites_without_state=quant(panel_ns),
        panel_sprites_per_player=[quant([t["players"][p]["panel"][0] for t in recs[1:]]) for p in range(npl)])
    if recs[0]["players"][0]["pcls"] is not None:
        cls = {}
        for k, nm in enumerate(PANEL_CLASSES):
            cls[nm] = dict(
                count_per_player=[quant([t["players"][p]["pcls"][2 * k] for t in recs[1:]]) for p in range(npl)],
                changed_per_tick=quant([q["pcls"][2 * k + 1] for t in recs[1:] for q in t["players"]]))
        out["player_record"]["panel_classes"] = cls

    # --- world: per client bytes per frame at 40 Hz (k=1) and 20 Hz (k=2)
    sect0 = {i: r for i, r in recs[0]["sect"]}
    wall0 = {i: r for i, r in recs[0]["wall"]}
    boxes = Boxes(sect0, wall0)
    change = collections.Counter()
    for t in recs[1:]:
        for i, r in t["sect"]:
            pass
    recsets = (mset, set(moveu), hset)
    nmove = len(moveset) + len(moveu)
    nhud = len(hudset) + len(set(ticku) - set(moveu))
    out["player_record"]["move_record_words"] = nmove
    out["player_record"]["hud_record_words"] = nhud
    out["world"] = {}
    for k, exclv, nosh in ((1, False, False), (2, False, False), (1, True, False), (1, False, True),
                           (2, False, True)):
        key = "every%d%s%s" % (k, "_noxyzvel" if exclv else "", "_noshade" if nosh else "")
        out["world"][key] = frames(recs, boxes, npl, k, ("xvel", "yvel", "zvel") if exclv else (), recsets,
                                   noshade=nosh)
    # changes of fields that net-qw.md says never or rarely change
    tagch = collections.Counter()
    cur_s = dict(sect0)
    cur_w = dict(wall0)
    for t in recs[1:]:
        for i, r in t["sect"]:
            o = cur_s.get(i)
            if o:
                for f in SECT_NAMES:
                    if o[SECI[f]] != r[SECI[f]]:
                        tagch["sector." + f] += 1
            cur_s[i] = r
        for i, r in t["wall"]:
            o = cur_w.get(i)
            if o:
                for f in WALL_NAMES:
                    if o[WALI[f]] != r[WALI[f]]:
                        tagch["wall." + f] += 1
            cur_w[i] = r
    out["table_field_changes"] = dict(tagch.most_common())
    sprch = collections.Counter()
    cur = {}
    for t in recs:
        for i, r in t["spr"]:
            o = cur.get(i)
            if o:
                for f in SPR_NAMES:
                    if o[SI[f]] != r[SI[f]]:
                        sprch[f] += 1
            cur[i] = r
        for i in t["rem"]:
            cur.pop(i, None)
    out["sprite_field_changes"] = dict(sprch.most_common())
    out["live_sprites"] = quant([t["live"] for t in recs])
    out["changed_sprites_per_tick"] = quant([len(t["spr"]) for t in recs[1:]])
    out["places_per_tick"] = None
    snd = [len(t["snd"]) for t in recs[1:]]
    voices = [sum(1 for s in t["snd"] if s[5] in (50, 51)) for t in recs[1:]]
    out["sound_requests_per_tick"] = quant(snd)
    out["sound_requests_total"] = sum(snd)
    out["player_voice_requests_total"] = sum(voices)
    out["end"] = [dict(kills=q["kills"], health=q["health"]) for q in recs[-1]["players"]]
    deaths = [0] * npl
    for a, b in zip(recs[1:], recs[2:]):
        for p in range(npl):
            if not a["players"][p]["st"] & 1 and b["players"][p]["st"] & 1:
                deaths[p] += 1
    out["deaths"] = deaths
    out["krand_draws"] = recs[-1]["krand"]
    return out


SHADE_S = (SECI["ceilingshade"], SECI["floorshade"])
SHADE_W = (WALI["shade"],)


def frames(recs, boxes, npl, k, excl, recsets, noshade=False):
    """Bytes per frame per client: one frame every k ticks, carrying every
    field that differs from the client's copy (zero loss). The visible set is
    every sector whose box comes within R_V of the client's player (redone every
    8 frames) and the sprites in those sectors; geometry goes to everyone.
    noshade: sector and wall shades are never sent (the client makes them)."""
    mset, uset, hset = recsets
    nmove, nhud = len(mset) + len(uset), len(hset)
    srv_s, srv_w, srv_spr = {}, {}, {}
    for i, r in recs[0]["sect"]:
        srv_s[i] = r
    for i, r in recs[0]["wall"]:
        srv_w[i] = r
    for i, r in recs[0]["spr"]:
        srv_spr[i] = r
    swalls = collections.defaultdict(list)
    for w, s in boxes.wsect.items():
        swalls[s].append(w)
    geo_s = set(SECT_GROUPS[0][1])
    # the join image holds every table as it was at the first record
    cli = [dict(s=dict(srv_s), w=dict(srv_w), spr=dict(srv_spr), inset=set()) for _ in range(npl)]
    sizes, parts = [], collections.Counter()
    pending_snd = []
    pending_tw = [set() for _ in range(npl)]
    pending_tu = [set() for _ in range(npl)]
    pending_panel = [0] * npl
    kills_prev = [q["kills"] for q in recs[0]["players"]]
    pending_kill = False
    places = removes = 0
    dirty_s, dirty_w, dirty_spr = set(), set(), set()
    nframe = 0
    for n, t in enumerate(recs[1:], 1):
        for i, r in t["sect"]:
            if noshade:
                r = tuple(srv_s[i][j] if j in SHADE_S else v for j, v in enumerate(r))
            srv_s[i] = r
            dirty_s.add(i)
        for i, r in t["wall"]:
            if noshade:
                r = tuple(srv_w[i][j] if j in SHADE_W else v for j, v in enumerate(r))
            srv_w[i] = r
            dirty_w.add(i)
        for i, r in t["spr"]:
            srv_spr[i] = r
            dirty_spr.add(i)
        for i in t["rem"]:
            srv_spr.pop(i, None)
            dirty_spr.add(i)
        pending_snd.extend(t["snd"])
        for p, q in enumerate(t["players"]):
            pending_tw[p].update(q["tw"])
            if q["tu"] is not None:
                pending_tu[p].update(q["tu"])
            pending_panel[p] += q["panel"][1] + q["panel"][2] + q["panel"][3]
        kills = [q["kills"] for q in t["players"]]
        if kills != kills_prev:
            pending_kill = True
        kills_prev = kills
        if n % k:
            continue
        by_sect = None
        for p in range(npl):
            q = t["players"][p]
            px, py = q["x"], q["y"]
            c = cli[p]
            bits = HEADER_BITS + 7
            entered = set()
            if nframe % 8 == 0 or not c["inset"]:
                now = {i for i, b in boxes.box.items() if math.hypot(b[6] - px, b[7] - py) - b[8] <= R_V}
                entered = now - c["inset"]
                c["inset"] = now
            inset_s = c["inset"]
            sb = 0
            for i in dirty_s | entered:
                r = srv_s[i]
                o = c["s"][i]
                if o == r:
                    continue
                inset = i in inset_s
                g = ("geo", "fdisp", "cdisp", "odisp", "tags") if inset else ("geo",)
                nb = sector_bits(boxes, i, o, r, g)
                if nb:
                    sb += 1 + 5 + nb
                c["s"][i] = r if inset else tuple(r[j] if SECT_NAMES[j] in geo_s else o[j]
                                                  for j in range(len(r)))
            wb = 0
            wl = set(dirty_w)
            for s in entered:
                wl.update(swalls[s])
            for i in wl:
                r = srv_w[i]
                o = c["w"][i]
                if o == r:
                    continue
                inset = boxes.wsect[i] in inset_s
                g = ("pts", "cstat", "disp", "tags") if inset else ("pts", "cstat")
                nb = wall_bits(boxes, i, o, r, g)
                if nb:
                    wb += 1 + 5 + nb
                c["w"][i] = r if inset else tuple(r[j] if WALL_NAMES[j] in ("x", "y", "cstat") else o[j]
                                                  for j in range(len(r)))
            spb = remb = 0
            cs = c["spr"]
            look = set(dirty_spr)
            if entered:
                if by_sect is None:
                    by_sect = collections.defaultdict(list)
                    for i, r in srv_spr.items():
                        by_sect[r[SI["sectnum"]]].append(i)
                for s in entered:
                    look.update(by_sect.get(s, ()))
            for i in look:
                r = srv_spr.get(i)
                o = cs.get(i)
                if r is None:
                    if o is not None:
                        del cs[i]
                        remb += 1 + 6
                        removes += 1
                    continue
                inset = r[SI["sectnum"]] in inset_s
                if not inset:
                    if o is not None and o != r:
                        del cs[i]
                        remb += 1 + 6
                        removes += 1
                    continue
                if o == r:
                    continue
                nb = sprite_bits(boxes, o, r, excl, 0)
                if nb:
                    spb += 1 + 5 + nb
                    places += o is None
                cs[i] = r
            # records: own move and HUD record (word masks and changed words),
            # the global record on a frag
            mw = len(pending_tw[p] & mset) + len(pending_tu[p] & uset)
            hw = len(pending_tw[p] & hset) + len(pending_tu[p] - uset)
            rb = (nmove + 32 * mw if mw else 1) + (nhud + 32 * hw if hw else 1)
            evb = sum(SND_BITS for s in pending_snd if s[7] & (1 << p))
            gb = (24 + 32 * 2) if pending_kill else 0
            pb = pending_panel[p] * 80
            total = bits + sb + wb + spb + remb + rb + evb + gb + pb + 6
            sizes.append((total + 7) // 8)
            parts["sectors"] += sb
            parts["walls"] += wb
            parts["sprites"] += spb
            parts["removes"] += remb
            parts["records"] += rb
            parts["events"] += evb
            parts["global"] += gb
            parts["panel"] += pb
            parts["header"] += bits
        nframe += 1
        dirty_s, dirty_w, dirty_spr = set(), set(), set()
        pending_snd = []
        pending_tw = [set() for _ in range(npl)]
        pending_tu = [set() for _ in range(npl)]
        pending_panel = [0] * npl
        pending_kill = False
    nfr = len(sizes)
    return dict(frames=nfr, bytes=quant(sizes), over_1200=sum(1 for s in sizes if s > 1200),
                share={kk: round(v / 8 / max(1, nfr), 1) for kk, v in parts.items()},
                places=places, removes=removes)


# ------------------------------------------------------------------ capture

RUN_BIT, FIRE_BIT, JUMP_BIT = 1 << 16, 1 << 17, 1 << 19
OPERATE_BITS = (1 << 18) | (1 << 31)  # operate and the space-bar bit the original sets with it


def scripts(seed, players, ticks):
    """Controller scripts (USAGE.txt) for `players` players: segments of 8-47
    ticks of running, walking, standing or backing with turns and strafes,
    fire held on 40% of segments; a segment may start with a one-tick jump,
    weapon key or operate press. A 32-bit LCG keeps them the same everywhere."""
    state = [seed * 7919 + 1]

    def rnd(n):
        state[0] = (state[0] * 1103515245 + 12345) & 0x7FFFFFFF
        return (state[0] >> 8) % n

    def signed(b):
        return b - (1 << 32) if b >= 1 << 31 else b

    out = []
    for p in range(players):
        lines = ["# sw script: count forward strafe turn aim bits (net.py scripts, seed %d, player %d)" % (seed, p),
                 "%d 0 0 0 0 0" % (20 + 3 * p)]
        t = 20 + 3 * p
        while t < ticks:
            n = 8 + rnd(40)
            fwd = (70, 70, 70, 70, 70, 70, 70, 35, 35, 0, 0, -35)[rnd(12)]
            strafe = (0, 0, 0, 0, 0, 0, 35, -35, 70, -70)[rnd(10)]
            turn = 0 if rnd(2) else (8 + rnd(41)) * (1 if rnd(2) else -1)
            bits = (RUN_BIT if abs(fwd) == 70 else 0) | (FIRE_BIT if rnd(10) < 4 else 0)
            k = rnd(10)
            pulse = JUMP_BIT if k < 2 else (2 + rnd(9)) if k < 4 else OPERATE_BITS if k < 7 else 0
            if pulse:
                lines.append("1 %d %d %d 0 %d" % (fwd, strafe, turn, signed(bits | pulse)))
                n -= 1
            lines.append("%d %d %d %d 0 %d" % (n, fwd, strafe, turn, bits))
            t += n + bool(pulse)
        out.append("\n".join(lines) + "\n")
    return out


def job_lines(spec, outdir):
    lines = ["players %d %d" % (spec["players"], spec["gametype"])]
    lines.append("netopts " + " ".join(map(str, spec["netopts"])))
    if spec.get("bots"):
        lines.append("botinput %d %d" % (spec["bots"], spec.get("botskill", -1)))
    lines.append("netpredict 1")
    lines.append("map " + spec["map"])
    for p, f in enumerate(spec.get("packets", [])):
        lines.append("packetsp %d %s" % (p, os.path.join(INPUT, f)))
    if spec.get("scripts"):
        sdir = outdir + ".scripts"
        os.makedirs(sdir, exist_ok=True)
        for p, text in enumerate(scripts(spec["scripts"], spec["players"], spec["ticks"])):
            path = os.path.join(sdir, "p%d.txt" % p)
            with open(path, "w") as f:
                f.write(text)
            lines.append("input %s" % path if p == 0 else "inputp %d %s" % (p, path))
    lines.append("record packets")
    lines.append("nettrace run")
    lines.append("run %d" % spec["ticks"])
    lines.append("endnettrace")
    lines.append("endrecord")
    lines.append("info run")
    return lines


def run_job(lines, game, outdir, name, tolerant=False):
    shutil.rmtree(outdir, ignore_errors=True)
    os.makedirs(outdir)
    job = os.path.join(outdir, "job.txt")
    with open(job, "w") as f:
        f.write("out %s\n" % outdir)
        f.write("".join(l + "\n" for l in lines))
    cmd = "sh %s/run-job.sh %s net-%s-%d" % (ORACLE, job, name, os.getpid())
    r = subprocess.run(["podman", "unshare", "env", "B64_SW_GAME=" + game, "B64_WORK=" + capture.WORK,
                        "sh", "-c", cmd], capture_output=True, text=True)
    for bad in ("FAILED.txt", "ABORTED.txt"):
        p = os.path.join(outdir, bad)
        if os.path.exists(p):
            if tolerant:
                return "%s: %s" % (bad, open(p).read().strip())
            die("job %s: %s: %s" % (name, bad, open(p).read().strip()))
    if r.returncode and not tolerant:
        die("job %s failed: %s" % (name, r.stderr.strip()[-2000:]))
    return None


CARRIER_MAPS = (1, 2, 5, 7, 13, 16, 18)


def do_carriers():
    os.makedirs(OUT, exist_ok=True)
    res, tot = {}, collections.Counter()
    for lv in CARRIER_MAPS:
        for n in range(8):
            name = "L%dso%d" % (lv, n)
            d = os.path.join(TMP, "carriers", name)
            err = run_job(["netpredict 1", "map %d" % lv, "netso 0 %d" % n, "nettrace run", "run 400",
                           "endnettrace"], "sw", d, name, tolerant=True)
            if err:
                if "no sector object" not in err:
                    res[name] = dict(error=err)
                continue
            hdr, recs = read_net(os.path.join(d, "run.net"))
            c = carrier_stats(recs, hdr["players"])
            q = [t["players"][0] for t in recs[1:]]
            c["exact_start"] = sum(1 for p in q if p["ps"][0] & 4)
            c["exact_move"] = sum(1 for p in q if p["pm"][0] & 4)
            c["sidefx"] = sum(1 for p in q if p["ps"][0] & 2 or p["pm"][0] & 2)
            c["sector_object_moving_ticks"] = sum(1 for t in recs[1:] if t["somoved"])
            res[name] = c
            for k, v in c.items():
                if k != "move_xy_max":
                    tot[k] += v
                else:
                    tot[k] = max(tot[k], v)
            shutil.rmtree(d, ignore_errors=True)
    out = dict(runs=res, total=dict(tot), ticks_per_run=400)
    with open(os.path.join(OUT, "carriers.json"), "w") as f:
        json.dump(out, f, indent=1, sort_keys=True)
    print(json.dumps(out["total"], sort_keys=True))


def do_capture(names):
    os.makedirs(OUT, exist_ok=True)
    for name in names or sorted(RUNS):
        if name not in RUNS:
            die("unknown run %s" % name)
        spec = RUNS[name]
        d = os.path.join(TMP, name)
        run_job(job_lines(spec, d), spec["game"], d, name)
        write_result(name)


def write_result(name):
    """Analyse $B64_ORACLE_TMP/net/<run>/run.net into fixtures/sw/net/<run>.json."""
    if name not in RUNS:
        die("unknown run %s" % name)
    path = os.path.join(TMP, name, "run.net")
    if not os.path.exists(path):
        die("%s: no trace (run `net.py capture %s`)" % (path, name))
    res = analyse(path, name)
    res["spec"] = RUNS[name]
    with open(os.path.join(OUT, name + ".json"), "w") as f:
        json.dump(res, f, indent=1, sort_keys=True)
    print(json.dumps(summary(res), sort_keys=True))


def summary(res):
    pr = res["prediction"]["per_player"]
    return dict(run=res["run"], ticks=res["ticks"],
                exact_start=[p.get("exact_start_pct") for p in pr],
                exact_move=[p.get("exact_move_pct") for p in pr],
                sidefx=sum(p.get("sidefx_start", 0) + p.get("sidefx_move", 0) for p in pr),
                bytes40=res["world"]["every1"]["bytes"], bytes20=res["world"]["every2"]["bytes"],
                kills=[e["kills"] for e in res["end"]], deaths=res["deaths"])


# ------------------------------------------------------------------ map census

ST1 = 2307
ITEM_CLASS = {}
for _cls, _pics in (("weapon", (1797, 1807, 1794, 1822, 1818, 1817, 1842, 1811, 1814, 1824)),
                    ("ammo", (1793, 1799, 1823, 1800, 1843, 1796, 1831, 1812, 3035, 1820)),
                    ("health", (1802, 1810)), ("armour", (3030,)),
                    ("inventory", (1803, 1808, 1805, 1809, 1829, 3031, 1804, 1813, 1837, 1819)),
                    ("key", (1765, 1766, 1767, 1769, 1770, 1771, 1773, 1774, 1775, 1777, 1778, 1779)),
                    ("flag", (2520,))):
    for _p in _pics:
        ITEM_CLASS[_p] = _cls
ST1_CLASS = {42: "start_dm", 48: "start_coop", 92: "lift_or_door", 143: "rotator", 145: "slider", 106: "spike",
             84: "teleporter", 85: "warp_ceiling", 86: "warp_floor", 29: "locked_door", 82: "damage_sector",
             3: "current", 7: "dive_area", 8: "underwater", 9: "underwater", 30: "climb_marker",
             140: "trigger_sector", 132: "breakable", 149: "spawn_items"}


def census_map(m):
    c = collections.Counter()
    sos = set()
    for s in m["P"]:
        pic = s["picnum"]
        if pic == ST1:
            h = s["hitag"]
            if h in ST1_CLASS:
                c["st1." + ST1_CLASS[h]] += 1
            elif 500 <= h <= 599:
                sos.add((h - 500) // 5)
        elif pic in ITEM_CLASS:
            c["item." + ITEM_CLASS[pic]] += 1
            if s["extra"] & 512:
                c["item_multiplayer_only"] += 1
        elif 2309 <= pic <= 2316:
            c["ai_hint"] += 1
    c["sector_objects"] = len(sos)
    c["capture_sectors"] = sum(1 for s in m["S"] if s["hitag"] == 9000)
    # sine-wave floors and ceilings (sector lotag 400-459): heights move every tick
    c["sine_wave_sectors"] = sum(1 for s in m["S"] if 400 <= s["lotag"] < 460)
    c["sectors"], c["walls"], c["sprites"] = len(m["S"]), len(m["W"]), len(m["P"])
    return dict(c)


def do_census():
    import view
    out = {}
    for key, m in sorted(view.maps().items()):
        c = census_map(m)
        if c.get("st1.start_dm", 0) >= 2 or key.split(":")[1] in ("TANK.MAP", "SHOTGUN.MAP") or \
                "DM" in key or "CTF" in key or "RUSH" in key:
            out[key] = c
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, "census.json"), "w") as f:
        json.dump(out, f, indent=1, sort_keys=True)
    for k, v in out.items():
        print(k, json.dumps(v, sort_keys=True))


def main(argv):
    if not argv:
        die(__doc__)
    if argv[0] == "capture":
        do_capture(argv[1:])
    elif argv[0] == "reanalyse" and len(argv) > 1:
        os.makedirs(OUT, exist_ok=True)
        for name in argv[1:]:
            write_result(name)
    elif argv[0] == "census":
        do_census()
    elif argv[0] == "carriers":
        do_carriers()
    elif argv[0] == "analyse" and len(argv) == 2:
        print(json.dumps(analyse(argv[1], os.path.basename(argv[1])), indent=1, sort_keys=True))
    else:
        die(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
