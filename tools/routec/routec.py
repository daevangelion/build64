#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054 (originally ac3n64 04134cc); build64's format.
"""Integer scene compiler (docs/architecture.md section 9: a scene is a map,
a start state and at most 20 seconds of recorded input, with observables).

    scene NAME            artifact name ([A-Za-z0-9_-], at most 48)
    start boot            the only start state so far
    map NAME              optional; requires a linked map loader. Without it
                          the scene is the boot card. [a-z][a-z0-9_-], or
                          with a leading `$` (Shadow Warrior's map files,
                          `$bullet`)
    ticks N               1..600 simulation ticks (30 Hz)
    seed N
    at TICK pad BUTTONS X Y   input from that tick on (X, Y in -80..80)
    at TICK pose X Y Z ANG_Q16 HORIZ_Q16 SECT [shot [NAME]] [sharp]
                          camera from that tick on (a posed-camera scene:
                          requires a map and a pose at tick 0); `shot`
                          takes a picture on the pose's last tick; `sharp`
                          draws the pose with the TEXTURES option SHARP
                          (pose flag 2)
    observe NAME [ARG...] a check test/run/scene.py applies to the run
    expect-state HEX8     for `observe state`
    expect-shot HEX64     for `observe boot-card`
    probe NAME            production-path negative control (test builds)
    game NAME input FILE  a game trace (engine/test/trace.c): run the game
                          NAME ([a-z][a-z0-9_-], at most 15; the build's
                          B64_GAME) on the map, one game tick per scene tick,
                          on the oracle input script FILE
                          (docs/specs/oracle-fixtures.md section 4; relative
                          to $B64_FIXTURES, default $B64_WORK/fixtures),
                          converted here to runs of game_input_t; requires a
                          map, no pad events and no poses
    game NAME play        a play scene: the game on the map driven by the pad
                          (docs/controls.md), one game tick per scene tick,
                          drawn with the game's view, sprite pass and 2D
                          layer in real time (engine/core/frame.h: the ticks
                          due, up to 4, then one frame; `render every-tick`
                          draws each); `at T pad` events replace the pad
                          (scripted runs; without them the scene reads the
                          pad and, outside the test harness, keeps running
                          after its ticks: the game); requires a map and no poses;
                          1..20000 ticks and up to 4096 events (49,248 bytes
                          compiled, rodata of the scene's ROM)
    game NAME play input FILE
                          a play scene driven by the oracle input script
                          FILE (as `game NAME input FILE`, up to 2720 runs):
                          drawn as `play`; `at T pad` events are
                          not allowed (`at T shot` is)
    game NAME packets FILE
    game NAME play packets FILE
                          as `input`, on a packet file: the game's own
                          recorded packets (Shadow Warrior:
                          docs/specs/sw-oracle-fixtures.md section 3, lines
                          `count vel svel angvel aimvel bits`, i16 i16 i8 i8
                          i32, '#' comments), one per game tick from game
                          tick 1, replayed unchanged (docs/specs/sw-sim.md
                          2.2); a match's `input P FILE` lines are then
                          packet files too. The keyword, not the file,
                          selects the form: a 12-field script is refused
                          here, a packet file under `input`
    session SKILL [god] [give1800] [noexit]
                          game scenes but front-end ones: the game's session
                          settings (include/b64/game.h game_session), SKILL
                          0..4, set once after game_init
    start-shot NAME       play scenes: a picture of the map start, drawn
                          before game tick 1 (the scene's first picture)
    game NAME front       a play scene that starts at the front end's title
                          (engine/ui): menus, new game from the game's level
                          table, pause, save and load; the map line names
                          the pack's map (the scene's pack must hold the
                          maps the route reaches); otherwise as `play`
    at TICK shot NAME     play scenes: a picture of the frame drawn on the
                          tick that starts at TICK ([a-z0-9][a-z0-9-]*, at
                          most 32; the scene's artifact NAME.ppm)
    hash every N          `game NAME play` scenes: log the state hash on
                          every Nth tick only (0..20000; 0 = the last tick
                          only; default every tick). The hash costs about
                          128 ms a tick on the cart, so a play scene that
                          must run at the game's own pace (sound) thins it;
                          scripted `game NAME front` scenes: on the game
                          ticks that are multiples of N (0 = the new game's
                          tick 0 only; tools/video)
    render every-tick     play scenes: one frame per tick, the loop of a
                          frame-time measurement (each tick's frame, its
                          time comparable from run to run), in place of the
                          real-time loop; game state and hashes are the same
    maps NAME...          game scenes: further maps the scene's pack must
                          hold (the game's level exits); not compiled, read
                          by test/run/trace.sh
    match MODE PLAYERS [KEY VALUE]...
                          a local match (docs/architecture.md D23; game
                          scenes but front-end ones, no session): MODE sp,
                          coop, bloodbath or teams, PLAYERS 1..4; KEY one of
                          episode, level, skill (default 2), monsters,
                          weapons, items, respawn, ff, keys, frags, time
                          (ticks), drop_packs (0, 1) with the ranges of
                          include/b64/game.h game_match_t (default 0;
                          drop_packs is match block word 18). The scene calls
                          game_new_match after game_init. With `game NAME
                          input FILE` (or `play input`) FILE is player 0's
                          input; `input P FILE` gives player P's (1..3),
                          every player one
    input P FILE          player P's oracle input script in a match
    at TICK pad BUTTONS X Y port P
                          pad P's input from that tick on (a match, or a
                          front-end scene; P 0..3 among the connected
                          pads); `at T pad` without a port is pad 0
    pads MASK             the connected pads (bit k: port k, 1..15); a
                          match's default is its players' ports; in a
                          front-end scene it writes a match block with no
                          match (the join screen's pads)

Compiled form (include/b64/route.h): 64-byte header, 12-byte events,
32-byte poses, big endian, CRC-32 over bytes 32..end. Version 1 has no
poses; version 2 has at least one; version 3 is a game trace: a 32-byte game
block (name, run count, flags: 1 = play, 2 = front end, 4 = start picture,
8 = a hash interval, 16 = one frame per tick, 32 = the events script the
pad (a play scene with `at T pad` events), 64 = a match block follows;
128 = every run is a packet run; session word; hash interval), the 80-byte
match block (a match or `pads`) and 24-byte input runs (a packet run: ticks,
byte count 10, the packet of docs/specs/sw-sim.md 2.1 little-endian, zeros),
then the events. At most 65,536 bytes (include/b64/limits.h
B64_ROUTE_MAX).
"""
import argparse
import os
import pathlib
import re
import shlex
import struct
import zlib

# 9 was the retired milestone-1 link scene's ("net"): reserved, never reused.
PROBES = {"none": 0, "unloaded": 1, "pool": 2, "highmem": 3, "heap": 4, "clock-wrap": 5,
          "save-cut": 6, "save-corrupt": 7, "check": 8,
          "null-load": 10, "bad-store": 11, "net-fault": 12, "assert": 13, "level-end": 14}
PLAY_TICKS = 20000        # include/b64/route.h B64_ROUTE_PLAY_TICKS
PLAY_EVENTS = 4096        # include/b64/route.h B64_ROUTE_PLAY_EVENTS
PLAY_RUNS = 2720          # include/b64/route.h B64_ROUTE_PLAY_RUNS (a 4-player 3,000-tick session: up to 2,669)
ROUTE_MAX = 65536         # include/b64/limits.h B64_ROUTE_MAX
ROUTE_EMBED = 4096        # include/b64/route.h B64_ROUTE_EMBED
SESSION = 0x80000000      # include/b64/route.h B64_ROUTE_SESSION
SESSION_FLAGS = {"god": 1, "give1800": 2, "noexit": 4}  # include/b64/game.h GAME_SESSION_*
SOURCE_MAX = 262144       # bytes of route text
EVENT_SHOT = 1            # an event's last word: take a picture (play scenes)
FIXTURES = str(pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64")) / "fixtures")
GAME_RUNS = 128           # include/b64/route.h B64_ROUTE_GAME_RUNS
# include/b64/game.h GAME_IN_* by the script's field number after the count
# (f4 jump, f5 crouch, f6 fire, f7 altfire, f8 use, f10 run; f9 is weapon).
GAME_IN = {4: 1 << 0, 5: 1 << 1, 6: 1 << 2, 7: 1 << 3, 8: 1 << 4, 10: 1 << 5}
MODES = {"sp": 0, "coop": 1, "bloodbath": 2, "teams": 3}
# include/b64/game.h game_match_t after mode and players: key, largest value
MATCH_KEYS = [("episode", 255), ("level", 255), ("skill", 4), ("monsters", 2), ("weapons", 3), ("items", 2),
              ("respawn", 2), ("ff", 1), ("keys", 2), ("frags", 2 ** 31 - 1), ("time", 2 ** 31 - 1)]
# game_match_t members after time_limit_ticks: key, largest value (match
# block words 18 on, include/b64/route.h)
MATCH_TAIL = [("drop_packs", 1)]
EVENT_PORT_SHIFT = 8      # include/b64/route.h B64_ROUTE_EVENT_PORT
GAME_PACKETS = 128        # include/b64/route.h B64_ROUTE_GAME_PACKETS
PACKET_BYTES = 10         # include/b64/route.h B64_ROUTE_PACKET_BYTES


def fixture_path(path):
    p = pathlib.Path(path)
    if not p.is_absolute():
        p = pathlib.Path(os.environ.get("B64_FIXTURES", FIXTURES)) / p
    return p


def script_lines(p):
    """The integer lines of an input file ('#' starts a comment; blank lines skipped)."""
    for number, line in enumerate(p.read_text(encoding="ascii").splitlines(), 1):
        line = line.split("#", 1)[0]
        if not line.strip():
            continue
        try:
            yield number, [int(word, 10) for word in line.split()]
        except ValueError:
            raise ValueError(f"{p}:{number}: input line is not integers") from None


def merged_runs(p, records, ticks, limit):
    """(count, record) pairs as runs covering game ticks 1..ticks: equal
    neighbours merged, clipped at `ticks`; at most `limit` runs."""
    runs, left = [], ticks
    for count, record in records:
        if not left:
            break
        count = min(count, left)
        left -= count
        if runs and runs[-1][1:] == record:
            runs[-1] = (runs[-1][0] + count,) + record
        else:
            runs.append((count,) + record)
    if not runs or len(runs) > limit:
        raise ValueError(f"{p}: {len(runs)} input runs (1..{limit})")
    return runs


def game_input(path, ticks, limit=GAME_RUNS):
    """An oracle input script as runs of game input (count, forward, strafe,
    turn, look, buttons, weapon) covering game ticks 1..ticks: equal
    neighbours merged, the script clipped at `ticks`; ticks the script does
    not reach get zero input at run time. At most `limit` runs."""
    p = fixture_path(path)
    records = []
    for number, v in script_lines(p):
        if len(v) != 12 or v[0] < 1 or not all(-2048 <= x <= 2048 for x in v[1:3]) or \
                not all(-2 ** 31 <= x < 2 ** 31 for x in v[3:5]) or not all(x in (0, 1) for x in v[5:10] + v[11:]) or \
                not 0 <= v[10] <= 12:
            raise ValueError(f"{p}:{number}: input line needs 12 integers in range (oracle-fixtures.md 4)")
        records.append((v[0], (v[1], v[2], v[3], v[4], sum(bit for column, bit in GAME_IN.items() if v[column + 1]), v[10])))
    return merged_runs(p, records, ticks, limit)


def packet_input(path, ticks, limit=GAME_RUNS):
    """A packet file (docs/specs/sw-oracle-fixtures.md 3: `count vel svel
    angvel aimvel bits`) as runs (count, vel, svel, angvel, aimvel, bits)
    covering game ticks 1..ticks, merged and clipped as game_input; ticks
    the file does not reach get a zero packet at run time."""
    p = fixture_path(path)
    records = []
    for number, v in script_lines(p):
        if len(v) != 6 or v[0] < 1 or not all(-2 ** 15 <= x < 2 ** 15 for x in v[1:3]) or \
                not all(-128 <= x < 128 for x in v[3:5]) or not -2 ** 31 <= v[5] < 2 ** 31:
            raise ValueError(f"{p}:{number}: packet line needs 6 integers in range (sw-oracle-fixtures.md 3)")
        records.append((v[0], tuple(v[1:])))
    return merged_runs(p, records, ticks, limit)


def pack_run(run, packets):
    """One 24-byte run (include/b64/route.h)."""
    if packets:
        return struct.pack(">IB", run[0], PACKET_BYTES) + struct.pack("<hhbbi", *run[1:]).ljust(19, b"\0")
    return struct.pack(">IhhiiIB3x", *run)


def parse(path):
    p = pathlib.Path(path)
    if p.stat().st_size > SOURCE_MAX:
        raise ValueError("scene exceeds 256 KiB")
    meta, events, observables, poses, game, shots = {}, [], [], [], None, []
    session, start_shot, play_input, match, inputs, pads, packets = 0, None, False, None, {}, None, False
    for number, line in enumerate(p.read_text(encoding="ascii").splitlines(), 1):
        words = shlex.split(line, comments=True)
        if not words:
            continue
        key, *args = words
        try:
            if key == "at" and (len(args) == 5 or (len(args) == 7 and args[5] == "port")) and args[1] == "pad":
                tick, buttons, x, y = (int(args[i], 0) for i in (0, 2, 3, 4))
                port = int(args[6], 0) if len(args) == 7 else 0
                if not 0 <= buttons <= 65535 or not -80 <= x <= 80 or not -80 <= y <= 80 or not 0 <= port <= 3:
                    raise ValueError("pad range")
                if events and (tick, port) <= (events[-1][0], events[-1][4]):
                    raise ValueError("events must strictly increase")
                events.append((tick, buttons, x, y, port))
            elif key == "match" and len(args) >= 2 and len(args) % 2 == 0:
                if match is not None or args[0] not in MODES or not re.fullmatch(r"[1-4]", args[1]):
                    raise ValueError("match: MODE (sp, coop, bloodbath, teams) and PLAYERS 1..4, once")
                values = {}
                for k, v in zip(args[2::2], args[3::2]):
                    limit = dict(MATCH_KEYS + MATCH_TAIL).get(k)
                    if limit is None or k in values or not re.fullmatch(r"[0-9]+", v) or int(v) > limit:
                        raise ValueError(f"match: {k} {v}")
                    values[k] = int(v)
                values.setdefault("skill", 2)
                match = [MODES[args[0]], int(args[1])] + [values.get(k, 0) for k, _ in MATCH_KEYS]
                match_tail = [values.get(k, 0) for k, _ in MATCH_TAIL]
            elif key == "input" and len(args) == 2:
                if not re.fullmatch(r"[1-3]", args[0]) or int(args[0]) in inputs:
                    raise ValueError("input P FILE: P 1..3, once each")
                inputs[int(args[0])] = args[1]
            elif key == "pads" and len(args) == 1:
                if pads is not None or not re.fullmatch(r"[0-9]+|0x[0-9a-f]+", args[0]) or not 1 <= int(args[0], 0) <= 15:
                    raise ValueError("pads MASK: 1..15, once")
                pads = int(args[0], 0)
            elif key == "at" and len(args) == 3 and args[1] == "shot":
                tick = int(args[0], 0)
                if not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,31}", args[2]) or any(s[1] == args[2] for s in shots):
                    raise ValueError("shot name")
                if shots and tick <= shots[-1][0]:
                    raise ValueError("shots must strictly increase")
                shots.append((tick, args[2]))
            elif key == "at" and len(args) in (8, 9, 10, 11) and args[1] == "pose":
                sharp = args[-1] == "sharp" and len(args) > 8
                if sharp:
                    args = args[:-1]
                if len(args) == 11:
                    raise ValueError("pose operands")
                tick, x, y, z, ang, horiz, sect = (int(args[i], 0) for i in (0, 2, 3, 4, 5, 6, 7))
                if len(args) > 8 and args[8] != "shot":
                    raise ValueError("pose operands")
                if not all(-2 ** 31 <= v < 2 ** 31 for v in (x, y, z, horiz)) or not 0 <= ang < 2048 << 16 or not 0 <= sect < 16384:
                    raise ValueError("pose range")
                if poses and tick <= poses[-1]["tick"]:
                    raise ValueError("poses must strictly increase")
                name = args[9] if len(args) == 10 else f"pose{len(poses)}"
                if not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,31}", name) or any(q["name"] == name for q in poses):
                    raise ValueError("pose name")
                poses.append(dict(tick=tick, x=x, y=y, z=z, ang=ang, horiz=horiz, sect=sect,
                                  shot=len(args) > 8, name=name, sharp=sharp))
            elif key == "observe" and args:
                name, *operands = args
                if not re.fullmatch(r"[a-z][a-z0-9-]*", name):
                    raise ValueError("invalid observable name")
                if any(item[0] == name for item in observables):
                    raise ValueError("duplicate observable")
                observables.append((name, operands))
            elif key in ("scene", "start", "map", "ticks", "seed", "expect-state", "expect-shot", "probe") and len(args) == 1:
                if key in meta:
                    raise ValueError("duplicate directive")
                meta[key] = args[0]
            elif key == "game" and len(args) == 3 and args[1] in ("input", "packets"):
                if game is not None:
                    raise ValueError("duplicate directive")
                if not re.fullmatch(r"[a-z][a-z0-9_-]{0,14}", args[0]):
                    raise ValueError("invalid game name")
                game, packets = (args[0], args[2]), args[1] == "packets"
            elif key == "game" and len(args) == 4 and args[1] == "play" and args[2] in ("input", "packets"):
                if game is not None:
                    raise ValueError("duplicate directive")
                if not re.fullmatch(r"[a-z][a-z0-9_-]{0,14}", args[0]):
                    raise ValueError("invalid game name")
                game, play_input, packets = (args[0], args[3]), True, args[2] == "packets"
            elif key == "session" and args:
                if session or not re.fullmatch(r"[0-4]", args[0]) or len(set(args[1:])) != len(args) - 1 or \
                        not all(a in SESSION_FLAGS for a in args[1:]):
                    raise ValueError("session: SKILL 0..4 and god/give1800/noexit, once")
                session = SESSION | int(args[0]) << 8 | sum(SESSION_FLAGS[a] for a in args[1:])
            elif key == "start-shot" and len(args) == 1:
                if start_shot is not None or not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,31}", args[0]):
                    raise ValueError("start-shot: one picture name")
                start_shot = args[0]
            elif key == "game" and len(args) == 2 and args[1] in ("play", "front"):
                if game is not None:
                    raise ValueError("duplicate directive")
                if not re.fullmatch(r"[a-z][a-z0-9_-]{0,14}", args[0]):
                    raise ValueError("invalid game name")
                game = (args[0], None)
                meta["front"] = args[1] == "front"
            elif key == "maps" and args:
                if "maps" in meta or not all(re.fullmatch(r"[a-z][a-z0-9_-]{0,11}", a) for a in args):
                    raise ValueError("maps: lower-case map names, once")
                meta["maps"] = args
            elif key == "hash" and len(args) == 2 and args[0] == "every":
                if "hash" in meta or not re.fullmatch(r"[0-9]+", args[1]) or int(args[1]) > PLAY_TICKS:
                    raise ValueError(f"hash every N: once, 0..{PLAY_TICKS}")
                meta["hash"] = int(args[1])
            elif key == "render" and args == ["every-tick"]:
                if "render" in meta:
                    raise ValueError("render every-tick: once")
                meta["render"] = True
            else:
                raise ValueError("unknown directive or operands")
        except ValueError as e:
            raise ValueError(f"{p}:{number}: {e}") from e
    probe = meta.pop("probe", "none")
    if probe not in PROBES:
        raise ValueError("unknown production-path probe")
    name = meta.pop("map", None)
    if name is not None and not re.fullmatch(r"\$?[a-z][a-z0-9_-]{0,30}", name):
        raise ValueError("invalid map name")
    extra_maps = meta.pop("maps", [])
    front = meta.pop("front", False)
    hash_every = meta.pop("hash", None)
    every_tick = meta.pop("render", False)
    required = {"scene", "start", "ticks", "seed"}
    if not required <= set(meta) or set(meta) - required - {"expect-state", "expect-shot"} or not observables:
        raise ValueError("scene requires scene/start/ticks/seed and at least one observe")
    if not meta["scene"].replace("-", "").replace("_", "").isalnum() or len(meta["scene"]) > 48:
        raise ValueError("scene name")
    if meta["start"] != "boot":
        raise ValueError("only the boot start state exists")
    ticks, seed = int(meta["ticks"], 0), int(meta["seed"], 0)
    play = bool(game) and (game[1] is None or play_input)
    if hash_every is not None and not play:
        raise ValueError("hash every belongs to play and front-end scenes")
    if every_tick and not play:
        raise ValueError("render every-tick belongs to play scenes")
    if probe in ("save-cut", "save-corrupt") and not front:
        raise ValueError("save probes belong to front-end scenes")
    if probe == "level-end" and not front:
        raise ValueError("the level-end probe belongs to front-end scenes")
    if extra_maps and not game:
        raise ValueError("maps belong to game scenes")
    if shots and (not play or len(shots) > 100):
        raise ValueError("shots belong to play scenes, at most 100")
    if start_shot is not None and (not play or front or start_shot in [s[1] for s in shots]):
        raise ValueError("start-shot belongs to play scenes (not front-end ones), a name of its own")
    if session and (not game or front):
        raise ValueError("session belongs to game scenes but front-end ones")
    if play_input and events:
        raise ValueError("a play scene on input runs has no pad events")
    if match is not None and (not game or front or session):
        raise ValueError("match belongs to game scenes but front-end ones, without a session")
    if pads is not None and match is None and not front:
        raise ValueError("pads belongs to a match or a front-end scene")
    players = match[1] if match else 1
    if pads is None:
        pads = (1 << players) - 1 if match else 1
    if pads & ((1 << players) - 1) != (1 << players) - 1:
        raise ValueError("pads: every player's port must be connected")
    if inputs and (match is None or game[1] is None or sorted(inputs) != list(range(1, players))):
        raise ValueError("input P FILE: a match on input runs, one for each player 1..PLAYERS-1")
    if match is not None and game[1] is not None and len(inputs) != players - 1:
        raise ValueError("a match on input runs needs `input P FILE` for each player 1..PLAYERS-1")
    if any(e[4] for e in events) and match is None and not front:
        raise ValueError("pad ports belong to a match or a front-end scene")
    if any(not pads >> e[4] & 1 for e in events):
        raise ValueError("pad event on a port that is not connected")
    # A shot at a tick without a pad 0 event repeats pad 0's pad of that moment.
    pad, merged = (0, 0, 0), []
    for tick in sorted({e[0] for e in events} | {s[0] for s in shots}):
        shot = EVENT_SHOT if any(s[0] == tick for s in shots) else 0
        now = [e for e in events if e[0] == tick]
        if shot and not any(e[4] == 0 for e in now):
            now.insert(0, (tick, *pad, 0))
        for e in now:
            if e[4] == 0:
                pad = e[1:4]
            merged.append((tick, *e[1:4], (shot if e[4] == 0 else 0) | e[4] << EVENT_PORT_SHIFT))
    if not 1 <= ticks <= (PLAY_TICKS if play else 600) or not 0 <= seed <= 0xffffffff or \
            len(merged) > (PLAY_EVENTS if play else 64):
        raise ValueError("scene limits")
    if any(not 0 <= e[0] < ticks for e in merged):
        raise ValueError("input outside window")
    if poses and (name is None or poses[0]["tick"] != 0 or len(poses) > 32 or poses[-1]["tick"] >= ticks):
        raise ValueError("poses require a map, a pose at tick 0 and at most 32 poses inside the window")
    if game and (name is None or poses or (events and game[1] is not None and not play_input)):
        raise ValueError("a game scene requires a map and has no poses; a trace has no pad events")
    for key, length in (("expect-state", 8), ("expect-shot", 64)):
        if key in meta and not re.fullmatch(r"[0-9a-f]{%d}" % length, meta[key]):
            raise ValueError(f"{key}: lowercase hex required")
    runs, per_player = [], [0, 0, 0, 0]
    if game and game[1] is not None:
        files = [game[1]] + [inputs[k] for k in sorted(inputs)]
        for k, f in enumerate(files):
            got = (packet_input if packets else game_input)(f, ticks, PLAY_RUNS if play_input or match else GAME_RUNS)
            runs += got
            per_player[k] = len(got)
        if len(runs) > (PLAY_RUNS if play_input or match else GAME_RUNS):
            raise ValueError(f"{len(runs)} input runs in all")
    block_match = (match or [0] * 13) + [pads] + per_player + (match_tail if match is not None else [0]) + [0] \
        if match is not None or (front and pads > 1) else None
    block = struct.pack(">16sIIII", game[0].encode("ascii"), len(runs),
                        (1 if play else 0) | (2 if front else 0) | (4 if start_shot else 0) |
                        (8 if hash_every is not None else 0) | (16 if every_tick else 0) |
                        (32 if play and events else 0) | (64 if block_match else 0) |
                        (GAME_PACKETS if packets else 0), session,
                        hash_every or 0) + (struct.pack(">20I", *block_match) if block_match else b"") if game else b""
    payload = (name or "").encode("ascii").ljust(32, b"\0") + block + b"".join(
        pack_run(run, packets) for run in runs) + b"".join(
        struct.pack(">IHbbI", t, b, x, y, flag) for t, b, x, y, flag in merged) + b"".join(
        struct.pack(">IiiiIihHI", q["tick"], q["x"], q["y"], q["z"], q["ang"], q["horiz"], q["sect"],
                    (1 if q["shot"] else 0) | (2 if q["sharp"] else 0), 0) for q in poses)
    data = struct.pack(">4s7I", b"B64R", 3 if game else 2 if poses else 1, 32 + len(payload), ticks, seed,
                       len(merged), zlib.crc32(payload), PROBES[probe] | len(poses) << 16) + payload
    if len(data) > ROUTE_MAX:
        raise ValueError(f"compiled scene is {len(data)} bytes (at most {ROUTE_MAX})")
    meta["observables"] = observables
    meta["map"] = name
    meta["probe"] = probe
    meta["poses"] = poses
    meta["game"] = game[0] if game else None
    meta["game_play"] = play
    meta["game_front"] = front
    meta["game_runs"] = runs
    meta["game_packets"] = packets
    meta["shots"] = ([start_shot] if start_shot else []) + [s[1] for s in shots]
    meta["session"] = session
    meta["hash_every"] = 1 if hash_every is None else hash_every
    meta["render_every_tick"] = every_tick
    meta["maps"] = extra_maps
    meta["match"] = match
    meta["pads"] = pads
    meta["players"] = players
    return meta, data


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("scene", nargs="?")
    ap.add_argument("-o", "--output", required=True)
    ap.add_argument("--header", action="store_true",
                    help="write a C header embedding the bytecode, and the whole bytecode beside it (OUTPUT.bin, "
                         "placed in the ROM at B64_ROUTE_ROM_OFFSET); a scene over B64_ROUTE_EMBED bytes embeds "
                         "its head only (header, game and match blocks), the cart reads the rest from the ROM")
    ap.add_argument("--pad", type=int, default=0,
                    help="with --header: the array is this many bytes (zero filled after the scene), "
                         "so scenes of one size class link to one layout")
    ap.add_argument("--head-only", action="store_true",
                    help="with --header: a game scene embeds its head only, as one over B64_ROUTE_EMBED does "
                         "(the cart reads the rest from the ROM), so a long test scene links to the layout "
                         "of a short one")
    ns = ap.parse_args()
    try:
        data = parse(ns.scene)[1] if ns.scene else b""
        whole = data
        if ns.head_only and not (ns.header and data):
            raise ValueError("--head-only needs --header and a scene")
        if ns.header and (len(data) > ROUTE_EMBED or ns.head_only):
            if struct.unpack_from(">I", data, 4)[0] != 3:
                raise ValueError(f"a scene of {len(data)} bytes is "
                                 f"{'embedded head only' if ns.head_only else f'over {ROUTE_EMBED}'} and not a game scene")
            data = data[:64 + 32 + (80 if struct.unpack_from(">I", data, 84)[0] & 64 else 0)]
        if ns.pad and (not ns.header or not 0 < ns.pad <= ROUTE_MAX or len(data) > ns.pad):
            raise ValueError(f"--pad {ns.pad}: needs --header and a scene of at most that many bytes "
                             f"(this one: {len(data)}), at most {ROUTE_MAX}")
        if ns.header:
            data = ("/* generated; do not edit */\n#include <stdint.h>\n"
                    "static const uint8_t b64_route_blob[] = {" +
                    ",".join(str(b) for b in (data or b"\0").ljust(ns.pad, b"\0")) + "};\n"
                    f"static const uint32_t b64_route_blob_size = {len(data)}u;\n").encode()
        out = pathlib.Path(ns.output)
        out.parent.mkdir(parents=True, exist_ok=True)
        if ns.header:
            # n64tool takes no empty file; offsets and sizes are even for engine/io.
            whole = (whole or b"\0").ljust((len(whole or b"\0") + 1) & ~1, b"\0")
            bin_path = out.with_name(out.name + ".bin")
            if not bin_path.exists() or bin_path.read_bytes() != whole:
                bin_path.write_bytes(whole)
        if not out.exists() or out.read_bytes() != data:
            out.write_bytes(data)
    except (OSError, ValueError, UnicodeError) as e:
        ap.exit(1, f"routec: {e}\n")


if __name__ == "__main__":
    main()
