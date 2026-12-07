# SPDX-License-Identifier: MIT
"""Duke Nukem 3D saved games: the numbers of docs/specs/duke-save.md (dirty side).

  save.py data      per map of the GRP: the counts the spec tags [data] (section 6.1)
  save.py layout    the reference's save stream, part by part, at the oracle's 64-bit
                    build and at a 32-bit build (section 1; record sizes as the spec gives them)
  save.py port [POOL [PLAYERS]]
                    the bound of a port's stream (section 6.2) per map: the map's sectors and
                    walls, POOL sprite slots (default 4096), PLAYERS player records (default 16)
  save.py capture [<set>...]   oracle captures into $B64_WORK/fixtures/duke/save and
                               fixtures/duke/manifest/save.json (default all sets)
  save.py verify [<set>...]    a fresh capture per set into scratch, every file compared with the tree
  save.py explain              what the reference's load changes (spec section 2): snapshots after
                               `loadgame exact` against the uninterrupted run at E2L1 300, E2L8 1,500
                               and E4L11 1,500 (the sets' packets from the tree): walls and hashed
                               globals that differ

Reads $B64_WORK/data/duke (DUKE3D.GRP and the loose CON files) through dukedata.py.
`data`, `layout` and `port` print numbers only and write nothing.

`capture` and `verify` are dirty side only: they run the Duke oracle built from patches
0001-0004 and 0040 (B64_ORACLE_DUKE_SAVE: its vault directory below $HOME, default
.build64-dirty/notes/SpecDuke2/save/oracle-duke) through `podman unshare`. Per set: one
continuous run with the scripted player (packets recorded) and the game's save plus the
measurement stream at the set's points; per point fresh processes that start the map, load
the save over it (kinds `port`, `free`, `keep`, `exact`, `game`: docs/specs/duke-save.md 7.1)
and run on with the recorded packets, every tick's hashes compared with the continuous run.
Stream sizes are coded with the engine's codec: B64_CODEC_TEST names a built
engine/save/test/codec-test (make BUILD_DIR=... $BUILD_DIR/save-test/codec-test).
Tree: save/input/<set>-p<n>.txt, save/trace/<set>/cont.hashes, save/stream/<set>/t<tick>.dks
and .dksx; manifest/save.json.
"""
import collections
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import dukedata  # noqa: E402

# Tile numbers of the art (the roles the spec names)
T_EFFECTOR, T_CYCLER, T_SPEED, T_CLOUDS, T_PLAYER = 1, 7, 10, 79, 1405
T_MIRROR = 560
T_FAN = (407, 412)                        # fan sprite and fan shadow walls (masked)
T_FORCE = (663, 664, 665)                 # force field, its three frames (masked)
T_BIGFORCE = 230
T_TECH = (293, 297, 301, 305)             # the four animated tech walls
T_BREAK_CYCLE = (268, 269, 270)           # broken-screen static, three frames
T_SCREENS = (263, 264, 265, 266, 267, 271, 272, 273, 274, 275, 4120, 4123, 4125, 4127, 4128, 4129)
T_PINUP = (1280, 1289, 1298)              # the three parental-lock pictures
T_PINUP_BREAKABLE = (1289, 1298)
SLIDE_DOOR = 9                            # sector type whose opening animates wall x/y
SECRET = 32767


def prelevel_walls(m):
    """Mirrors and animated-wall entries as the map start builds them (spec 6.1)."""
    mirror_sect = set(i for i, s in enumerate(m.sectors) if s.ceilingpicnum == T_MIRROR)
    mirrors = anim = 0
    force_extra = collections.Counter()
    for w in m.walls:
        if w.overpicnum == T_MIRROR and (w.cstat & 32):
            j = w.nextsector
            if j >= 0 and j not in mirror_sect:
                mirror_sect.add(j)
                mirrors += 1
                continue
        if w.overpicnum in T_FAN:
            anim += 1
        elif w.overpicnum in T_FORCE or w.overpicnum == T_BIGFORCE:
            anim += 1
            if w.extra >= 0:
                force_extra[("big force field" if w.overpicnum == T_BIGFORCE else "force field", w.extra)] += 1
            continue
        if w.picnum in T_TECH + T_BREAK_CYCLE + T_PINUP + T_SCREENS:
            anim += 1
    return mirrors, anim, force_extra


def data():
    rows = []
    force_all = collections.Counter()
    for name, m in dukedata.maps():
        mirrors, anim, force_extra = prelevel_walls(m)
        force_all.update(force_extra)
        clouds = sum(1 for s in m.sectors if (s.ceilingstat & 1) and s.ceilingpicnum == T_CLOUDS)
        r = dict(
            map=name[:-4],
            sectors=len(m.sectors), walls=len(m.walls), sprites=len(m.sprites),
            effectors=sum(1 for s in m.sprites if s.picnum == T_EFFECTOR),
            cyclers=sum(1 for s in m.sprites if s.picnum == T_CYCLER),
            speed=sum(1 for s in m.sprites if s.picnum == T_SPEED),
            starts=sum(1 for s in m.sprites if s.picnum == T_PLAYER),
            clouds=min(clouds, 127),
            mirrors=mirrors, animwalls=anim, force_extra=sum(force_extra.values()),
            pinups=sum(1 for w in m.walls if w.picnum in T_PINUP_BREAKABLE),
            slidedoors=sum(1 for s in m.sectors if (s.lotag & 0x3FFF) == SLIDE_DOOR),
            secrets=sum(1 for s in m.sectors if s.lotag == SECRET),
        )
        rows.append(r)
    keys = list(rows[0].keys())[1:]
    order = sorted(rows, key=lambda r: (int(r["map"][1]), int(r["map"][3:])))
    print("%-6s" % "map" + "".join("%11s" % k for k in keys))
    for r in order:
        print("%-6s" % r["map"] + "".join("%11d" % r[k] for k in keys))
    print("%-6s" % "max" + "".join("%11d" % max(r[k] for r in rows) for k in keys))
    print("%-6s" % "at" + "".join("%11s" % max(rows, key=lambda r: r[k])["map"] for k in keys))
    print("%-6s" % "total" + "".join("%11d" % sum(r[k] for r in rows) for k in keys))
    print("maps %d" % len(rows))
    for (kind, extra), n in sorted(force_all.items()):
        print("%s walls with extra %d at map start: %d" % (kind, extra, n))
    defs = dukedata.con_defines()
    print("sprite queue size (CON start-up parameter 29): %d" % defs["QSIZE"])
    toks = [t for _, t in dukedata.con_tokens()]
    tests = [i for i, t in enumerate(toks) if t == "ifnosounds"]
    print("CON 'no sound playing' tests %d, followed by 'soundonce' %d" % (
        len(tests), sum(1 for i in tests if toks[i + 1] == "soundonce")))
    names = set(r["map"].upper() for r in rows)
    levels = [ln.split() for _, ln in dukedata.con_lines("USER.CON") if ln.split()[:1] == ["definelevelname"]]
    titles = [" ".join(t[6:]) for t in levels]
    print("level table entries %d, naming a map not in the GRP %d (%s), GRP maps without an entry %d, "
          "longest title %d characters" % (
              len(levels), sum(1 for t in levels if t[3].upper()[:-4] not in names),
              " ".join(t[3] for t in levels if t[3].upper()[:-4] not in names),
              len(names - set(t[3].upper()[:-4] for t in levels)), max(len(t) for t in titles)))


# The reference's save: (part, count, bytes per item at 64-bit, at 32-bit). Array bounds of the
# reference engine the oracle builds (map format 8 limits): sectors 4,096, walls 16,384,
# sprites 16,384, status lists 1,024, tiles 9,216, sky offsets 256, players 16, path 1,024.
SECT, WALL, SPR, STAT, TILES, SKY, PLR, PATH = 4096, 16384, 16384, 1024, 9216, 256, 16, 1024
LAYOUT = [
    ("header: version, player count, description, episode, level, skill", 1, 39, 39),
    ("header: user map file name", 1, PATH, PATH),
    ("header: 320 x 200 picture", 1, 64000, 64000),
    ("wall count and walls", 1, 2 + WALL * 32, 2 + WALL * 32),
    ("sector count and sectors", 1, 2 + SECT * 40, 2 + SECT * 40),
    ("sprites", SPR, 44, 44),
    ("sprite render extension (models)", SPR, 12, 12),
    ("sprite lists", 1, 2 * (SECT + 1) + 2 * (STAT + 1) + 8 * SPR, 2 * (SECT + 1) + 2 * (STAT + 1) + 8 * SPR),
    ("cycler count and cyclers", 1, 2 + 256 * 12, 2 + 256 * 12),
    ("player records", PLR, 952, 940),
    ("player start records", PLR, 16, 16),
    ("animated-wall count and list", 1, 2 + 512 * 8, 2 + 512 * 8),
    ("effector start x, y", 1, 2 * 2048 * 4, 2 * 2048 * 4),
    ("sprite queue position, size, entries (size 64)", 1, 4 + 64 * 2, 4 + 64 * 2),
    ("mirror count, walls, sectors", 1, 2 + 64 * 2 * 2, 2 + 64 * 2 * 2),
    ("2D map sector bits", 1, SECT // 8, SECT // 8),
    ("actor kind per tile", 1, TILES, TILES),
    ("cloud count, sectors, x, y", 1, 2 + 3 * 128 * 2, 2 + 3 * 128 * 2),
    ("compiled CON script", 1, 32768 * 4, 32768 * 4),
    ("actor script start per tile", 1, TILES * 4, TILES * 4),
    ("actor records", SPR, 72, 72),
    ("frame clock, sky bits, sky offsets", 1, 4 + 2 + SKY * 2, 4 + 2 + SKY * 2),
    ("sector animations: count, sectors, targets, goals, speeds", 1, 4 + 64 * (2 + 4 + 4 + 4), 4 + 64 * (2 + 4 + 4 + 4)),
    ("level and match settings", 1, 45, 45),
    ("camera sprite, connection list, start count, frags", 1, 2 + 4 + PLR * 4 + 4 + PLR * PLR * 2,
     2 + 4 + PLR * 4 + 4 + PLR * PLR * 2),
    ("generators, sky scale", 1, 10, 10),
]


def layout():
    t64 = t32 = 0
    print("%-62s %10s %10s" % ("part", "64-bit", "32-bit"))
    for part, n, b64, b32 in LAYOUT:
        t64 += n * b64
        t32 += n * b32
        print("%-62s %10d %10d" % (part, n * b64, n * b32))
    print("%-62s %10d %10d" % ("total", t64, t32))


# A port's stream (section 6.2), the oracle layout's parts at 32-bit widths, sized by the map and the pool:
# sectors 40 B, walls 32 B, sprite 44 B + actor record 72 B + 8 B of lists per pool slot, list heads,
# per player the record 940 B, the start record 16 B, its connection link 4 B and frag row 32 B; then the
# fixed parts of section 4: status list heads, cyclers, animated walls, effector starts, sprite queue,
# mirrors, clouds, sector animations, level and match settings, camera sprite, connection head, start
# count, generators and sky scale, and the three level globals the reference leaves out (every-other-tick
# counter 4 B, the two friction values 8 B, totalclock 4 B).
FIXED = (2 * (STAT + 1) + 2 + 256 * 12 + 2 + 512 * 8 + 2 * 2048 * 4 + 4 + 64 * 2 + 2 + 64 * 2 * 2
         + 2 + 3 * 128 * 2 + 4 + 64 * (2 + 4 + 4 + 4) + 45 + 2 + 4 + 4 + 10 + 4 + 8 + 4)


def port(pool, players):
    per_slot = 44 + 72 + 8
    print("pool %d, players %d: %d B per pool slot, %d B fixed, %d B per player" % (
        pool, players, per_slot, FIXED, 940 + 16 + 4 + 2 * 16))
    worst = None
    for name, m in dukedata.maps():
        ns, nw = len(m.sectors), len(m.walls)
        s = (ns * 40 + nw * 32 + 2 * (ns + 1) + (ns + 7) // 8 + pool * per_slot
             + players * (940 + 16 + 4 + 2 * 16) + FIXED)
        if worst is None or s > worst[1]:
            worst = (name[:-4], s, ns, nw)
    print("largest %s: %d B (%d sectors, %d walls)" % worst)


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "data":
        data()
    elif cmd == "layout":
        layout()
    elif cmd == "port":
        port(int(sys.argv[2]) if len(sys.argv) > 2 else 4096, int(sys.argv[3]) if len(sys.argv) > 3 else 16)
    elif cmd == "capture":
        capture(sys.argv[2:] or list(SETS), FIX)
    elif cmd == "verify":
        verify(sys.argv[2:] or list(SETS))
    elif cmd == "explain":
        explain()
    else:
        sys.exit(__doc__)


# ---------------------------------------------------------------- oracle (dirty side)

WORK = os.environ.get("B64_WORK", os.path.expanduser("~/work/build64"))
FIX = os.path.join(WORK, "fixtures", "duke")
ORACLE = os.environ.get("B64_ORACLE_DUKE_SAVE", ".build64-dirty/notes/SpecDuke2/save/oracle-duke")
CODEC = os.environ.get("B64_CODEC_TEST", os.path.join(WORK, "builds", "DukeSave", "save-test", "codec-test"))
TMP = os.environ.get("B64_SAVE_TMP", os.path.join(WORK, "tmp", "SpecDuke2", "save"))

LONG = [1500, 1501, 3000, 4500, 6000, 7500, 9000]
# `packets`: the Duke oracle's own capture sets (fixtures/duke/input, frozen); their uninterrupted
# run with saves must equal that set's fixtures/duke/trace/<set>/play.hashes. Otherwise the
# oracle's scripted player with the set's seed, recorded.
SETS = {
    "e1l1": dict(map=(1, 1), points=[300, 301], end=600, god=0, packets=True,
                 why="first map; an even and an odd point (the every-other-tick counter)"),
    "e1l2": dict(map=(1, 2), points=[300], end=600, god=0, packets=True, why="sliding doors (animations on walls)"),
    "e2l1": dict(map=(2, 1), points=[300], end=600, god=0, packets=True, why="99 animated walls, 33 cyclers"),
    "e2l8": dict(map=(2, 8), points=LONG, end=10500, god=1, seed=4,
                 why="most walls and animated walls; 107 force-field walls with extra 0"),
    "e4l11": dict(map=(4, 11), points=LONG, end=10500, god=1, seed=5, why="most sprites at map start"),
    "e1l4": dict(map=(1, 4), points=LONG, end=10500, god=1, seed=6, why="most effectors"),
    "dm": dict(map=(2, 11), points=[300], end=600, god=0, packets=True, players=2,
               why="dukematch, 2 players: stream sizes only (the game loads no 2-player save in a "
                   "one-machine session; the cart offers no save in a match)"),
}
KINDS = [("port", "loadgame2 t%d port"), ("free", "loadgame2 t%d free"), ("keep", "loadgame2 t%d keep"),
         ("exact", "loadgame t%d exact"), ("game", "loadgame t%d game")]
FREE_STAT = 1024        # statnum of a free sprite slot
SPRITE, ACTOR = 44, 72  # record bytes in the measurement stream
# kept ranges of a free record (byte offset, length) per F variant (spec 5.3)
F_KEEP = {
    "blood": ({"sprites": [(24, 4)], "actor records": []}),
    "keep": ({"sprites": [(14, 2), (19, 1), (24, 4)], "actor records": [(4, 2), (20, 8)]}),
}


def die(msg):
    sys.exit("save.py: " + msg)


def run_job(lines, out, name):
    ok, aborted = dukedata.run_job(lines, out, "save-" + name, ORACLE)
    if not ok:
        die("job %s in %s %s" % (name, out, "ended inside the game" if aborted else "failed"))


def read_kv(path):
    out = {}
    for line in open(path):
        t = line.split()
        if len(t) >= 2:
            out[t[0]] = t[1]
    return out


def read_hashes(path):
    out = {}
    for line in open(path):
        t = line.split()
        out[int(t[0])] = tuple(t[1:4])
    return out


def compare(load, cont, first, last):
    """Ticks first..last: equal state, world and game hashes, first tick each differs."""
    r = dict(ticks=last - first + 1, state_equal=0, world_equal=0, game_equal=0,
             first_state_difference=None, first_world_difference=None)
    for t in range(first, last + 1):
        if t not in load or t not in cont:
            die("tick %d missing" % t)
        a, b = load[t], cont[t]
        r["state_equal"] += a[0] == b[0]
        r["world_equal"] += a[1] == b[1]
        r["game_equal"] += a[2] == b[2]
        if r["first_state_difference"] is None and a[0] != b[0]:
            r["first_state_difference"] = t
        if r["first_world_difference"] is None and a[1] != b[1]:
            r["first_world_difference"] = t
    return r


def sections(path):
    out = []
    for line in open(path):
        t = line.split()
        out.append((" ".join(t[1:-2]), int(t[-2]), int(t[-1])))
    return out


def apply_free(s, base, secs, keep):
    """S with every free sprite slot and its actor record as the base's, but the kept ranges."""
    out = bytearray(s)
    sec = {n: (o, b) for n, o, b in secs}
    so, sb = sec["sprites"]
    ao, _ = sec["actor records"]
    for i in range(sb // SPRITE):
        p = so + i * SPRITE
        if int.from_bytes(s[p + 26:p + 28], "little", signed=True) != FREE_STAT:
            continue
        for name, off, size in (("sprites", p, SPRITE), ("actor records", ao + i * ACTOR, ACTOR)):
            rec = bytearray(base[off:off + size])
            for k, n in keep[name]:
                rec[k:k + n] = s[off + k:off + k + n]
            out[off:off + size] = rec
    return bytes(out)


def codec(base, stream, tmp):
    path = os.path.join(tmp, "f.dks")
    with open(path, "wb") as f:
        f.write(stream)
    r = subprocess.run([CODEC, base, path], capture_output=True, text=True)
    if r.returncode:
        die("codec-test failed: %s" % r.stderr)
    kv = dict(t.split("=") for t in r.stdout.split()[1:])
    return int(kv["coded"])


def stream_sizes(base_path, path, tmp):
    base, s = open(base_path, "rb").read(), open(path, "rb").read()
    if len(base) != len(s):
        die("%s: %d bytes against the base's %d" % (path, len(s), len(base)))
    secs = sections(path[:-4] + ".dksx")
    diff = lambda a: sum(1 for x, y in zip(a, base) if x != y)  # noqa: E731
    out = dict(stream_bytes=len(s), changed=diff(s), coded=codec(base_path, s, tmp),
               sections={n: sum(1 for x, y in zip(s[o:o + b], base[o:o + b]) if x != y) for n, o, b in secs})
    for name, keep in F_KEEP.items():
        f = apply_free(s, base, secs, keep)
        out["changed_f_" + name] = diff(f)
        out["coded_f_" + name] = codec(base_path, f, tmp)
    return out


def oracle_build():
    build = dukedata.vault_build_info(ORACLE)
    if not build:
        die("no oracle build at %s" % ORACLE)
    return build


sha256 = dukedata.sha256_file


def capture_set(name, dest):
    s = SETS[name]
    tmp = os.path.join(TMP, "run-%s" % name)
    shutil.rmtree(tmp, ignore_errors=True)
    cont_dir = os.path.join(tmp, "cont")
    np = s.get("players", 1)
    pre = ([] if np == 1 else ["players %d 0" % np]) + ["map %d %d" % s["map"], "savegame2 t0"]
    if s["god"]:
        pre.append("god 1")
    if s.get("packets"):
        packets = [os.path.join(FIX, "input", "%s-p%d.txt" % (name, p)) for p in range(np)]
        lines = pre + ["packets %s" % packets[0]] + ["packetsp %d %s" % (p, packets[p]) for p in range(1, np)]
    else:
        packets = [os.path.join(cont_dir, "rec-p%d.txt" % p) for p in range(np)]
        lines = pre + ["autopilot %d %d" % ((1 << np) - 1, s["seed"]), "record rec"]
    lines.append("hashes cont")
    done = 0
    for k in s["points"]:
        lines += ["runpeak %d" % (k - done), "savegame2 t%d" % k]
        done = k
    lines += ["runpeak %d" % (s["end"] - done), "endhashes"] + ([] if s.get("packets") else ["endrecord"]) + ["info end"]
    run_job(lines, cont_dir, name + "-cont")
    cont = read_hashes(os.path.join(cont_dir, "cont.hashes"))
    if s.get("packets"):
        play = read_hashes(os.path.join(FIX, "trace", name, "play.hashes"))
        bad = [t for t in sorted(cont) if play.get(t) != cont[t]]
        if bad:
            die("%s: the run with saves differs from the oracle's set at tick %d" % (name, bad[0]))
    end = read_kv(os.path.join(cont_dir, "end.info"))
    res = dict(map="E%dL%d" % s["map"], players=np, god=s["god"], ticks=s["end"],
               input=("the oracle's set %s (fixtures/duke/input), equal to its play.hashes" % name
                      if s.get("packets") else "the oracle's autopilot, seed %d, recorded" % s["seed"]),
               why=s["why"], start=read_kv(os.path.join(cont_dir, "t0.sinfo")),
               end=dict(live_sprites=int(end["live_sprites"]), live_peak=int(end["live_peak"]),
                        level_exits_ignored=int(end["level_exits_ignored"]), restarts=int(end["restarts"])),
               points=[])
    if s.get("packets"):
        res["input_files"] = {os.path.relpath(p, FIX): sha256(p) for p in packets}
        res["input_files"]["trace/%s/play.hashes" % name] = sha256(os.path.join(FIX, "trace", name, "play.hashes"))
    for i, k in enumerate(s["points"]):
        stop = s["points"][i + 1] if i + 1 < len(s["points"]) else s["end"]
        savx = read_kv(os.path.join(cont_dir, "t%d.savx" % k))
        pt = dict(tick=k, everyothertime=int(savx["everyothertime"]), game_save_result=int(savx["result"]),
                  game_save_file_bytes=int(savx["bytes"]), info=read_kv(os.path.join(cont_dir, "t%d.sinfo" % k)),
                  stream=stream_sizes(os.path.join(cont_dir, "t0.dks"), os.path.join(cont_dir, "t%d.dks" % k), tmp),
                  loads={})
        if np == 1:
            for kind, cmd in KINDS:
                ldir = os.path.join(tmp, "load-%d-%s" % (k, kind))
                os.makedirs(ldir)
                for ext in (".sav", ".savx", ".sv2"):
                    shutil.copy(os.path.join(cont_dir, "t%d%s" % (k, ext)), ldir)
                run_job(["map %d %d" % s["map"], "packets %s" % packets[0], cmd % k, "hashes load",
                         "run %d" % (stop - k), "endhashes"], ldir, "%s-%d-%s" % (name, k, kind))
                pt["loads"][kind] = compare(read_hashes(os.path.join(ldir, "load.hashes")), cont, k, stop)
        res["points"].append(pt)
        print("%s t%d: stream %d changed %d coded %d (F keep %d); loads %s" % (
            name, k, pt["stream"]["stream_bytes"], pt["stream"]["changed"], pt["stream"]["coded"],
            pt["stream"]["coded_f_keep"], " ".join("%s:%s/%s" % (kd, v["first_state_difference"], v["first_world_difference"])
                                                   for kd, v in pt["loads"].items())), flush=True)
    # files kept: the recorded packets (the oracle's sets' own are its fixtures), the continuous
    # run's hashes, the streams
    files = []
    if not s.get("packets"):
        for p, src in enumerate(packets):
            files.append((src, os.path.join("input", "%s-p%d.txt" % (name, p))))
    files.append((os.path.join(cont_dir, "cont.hashes"), os.path.join("trace", name, "cont.hashes")))
    for k in [0] + s["points"]:
        for ext in (".dks", ".dksx"):
            files.append((os.path.join(cont_dir, "t%d%s" % (k, ext)), os.path.join("stream", name, "t%d%s" % (k, ext))))
    res["files"] = {}
    for src, rel in files:
        dst = os.path.join(dest, "save", rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)
        res["files"]["save/" + rel] = dict(bytes=os.path.getsize(dst), sha256=sha256(dst))
    shutil.rmtree(tmp)
    return res


def capture(names, dest):
    for n in names:
        if n not in SETS:
            die("no set %s" % n)
    if not os.path.exists(CODEC):
        die("no codec-test at %s (B64_CODEC_TEST)" % CODEC)
    man_path = os.path.join(dest, "manifest", "save.json")
    man = json.load(open(man_path)) if os.path.exists(man_path) else {}
    build = oracle_build()
    if man.get("oracle") and man["oracle"] != build:
        man = {}
    grp = os.path.join(dukedata.DATA, "DUKE3D.GRP")
    man.update(oracle=build, data={"DUKE3D.GRP": sha256(grp)},
               codec="engine/save/save_codec.c via codec-test (the stream XOR the t0 stream, then coded)",
               sets=man.get("sets", {}))
    for n in names:
        man["sets"][n] = capture_set(n, dest)
        os.makedirs(os.path.dirname(man_path), exist_ok=True)
        with open(man_path, "w") as f:
            json.dump(man, f, indent=1, sort_keys=True)
            f.write("\n")
    print("wrote %s" % man_path)


def verify(names):
    man = json.load(open(os.path.join(FIX, "manifest", "save.json")))
    os.makedirs(TMP, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="verify-", dir=TMP)
    try:
        capture(names, tmp)
        new = json.load(open(os.path.join(tmp, "manifest", "save.json")))
        bad = 0
        for n in names:
            if new["sets"][n] != man["sets"].get(n):
                bad += 1
                print("verify: %s differs from the tree's manifest" % n)
            for rel, meta in new["sets"][n]["files"].items():
                if sha256(os.path.join(FIX, rel)) != meta["sha256"]:
                    bad += 1
                    print("verify: %s differs" % rel)
        print("verify: %s" % ("FAIL" if bad else "PASS (%d sets, every file and result equal)" % len(names)))
        if bad:
            sys.exit(1)
    finally:
        shutil.rmtree(tmp)


GLOBAL_NAMES = ("krand calls, randomseed, per-tick random value, tick clock, every-other-tick counter, earthquake "
                "timer, sector animations, cyclers, queue position, camera sprite, start count, end of game, "
                "friction x, friction y, viewing camera, players").split(", ")


def snap_parts(path):
    """walls and the hashed globals of an oracle snapshot (duke-oracle-fixtures layout)."""
    b = open(path, "rb").read()
    ns, nw = struct.unpack_from("<ii", b, 12)
    w0 = 80 + ns * 40
    walls = [struct.unpack_from("<iihhhhhhbBBBBBhhh", b, w0 + 32 * i) for i in range(nw)]
    g = b.index(b"DKG1")
    np, pf, gf = struct.unpack_from("<iii", b, g + 4)
    glob = struct.unpack_from("<%di" % gf, b, g + 20 + np * pf * 4)
    return walls, glob


def explain():
    tmp = os.path.join(TMP, "explain")
    shutil.rmtree(tmp, ignore_errors=True)
    for name, t in (("e2l1", 300), ("e2l8", 1500), ("e4l11", 1500)):
        s = SETS[name]
        pk = os.path.join(FIX, "input" if s.get("packets") else os.path.join("save", "input"), "%s-p0.txt" % name)
        c, ld = os.path.join(tmp, name, "c"), os.path.join(tmp, name, "l")
        god = ["god 1"] if s["god"] else []
        run_job(["map %d %d" % s["map"]] + god + ["packets %s" % pk, "run %d" % t, "savegame2 t%d" % t,
                                                   "snapshot cont"], c, "explain-c")
        os.makedirs(ld)
        for ext in (".sav", ".savx", ".sv2"):
            shutil.copy(os.path.join(c, "t%d%s" % (t, ext)), ld)
        run_job(["map %d %d" % s["map"], "packets %s" % pk, "loadgame t%d exact" % t, "snapshot load"], ld, "explain-l")
        wa, ga = snap_parts(os.path.join(c, "cont.snap"))
        wb, gb = snap_parts(os.path.join(ld, "load.snap"))
        kinds = collections.Counter((x[7], x[16], x[6], y[6]) for x, y in zip(wa, wb) if x != y)
        print("%s at %d: %d walls differ (over-picture, extra, picnum before, after: count) %s" % (
            name, t, sum(kinds.values()), ", ".join("%d %d %d %d: %d" % (k + (n,)) for k, n in sorted(kinds.items()))))
        print("  hashed globals that differ: %s" % (", ".join(
            "%s %d (uninterrupted %d)" % (GLOBAL_NAMES[i], y, x) for i, (x, y) in enumerate(zip(ga, gb)) if x != y)
            or "none"))
    shutil.rmtree(tmp)


if __name__ == "__main__":
    main()
