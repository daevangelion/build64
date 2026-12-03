#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Multiplayer sessions in one oracle process (dirty side).

  mp.py list               the sessions
  mp.py run [<key>...]     per session: the autopilot for every player (inputs recorded),
                           then two replays of the recorded inputs, which must give the
                           same trace and event log; writes under the fixture tree
                           mp/<key>/input-p<n>.txt, mp.hashes, mp.k300, mp.mplog and
                           manifest/mp.json (with a key list, the manifest is not rewritten)
  mp.py verify             a second full run into scratch must be byte-identical

Sessions: co-op (game type 1) with 2, 3 and 4 players on E1M1, E2M1, E3M1;
BloodBath (2) with 2 and 4 players on BB1-BB8 and CPBB01-CPBB04; teams (3) with
4 players on BB1 and BB4. Skill 2, sprite pool 2048, 3,000 ticks, level exits
ignored. Options as the
game's start-game record (monsters, weapons, items, respawn, friendly fire, keys):
co-op 1 0 0 0 1 0 (monsters on), BloodBath and teams 0 2 1 0 1 0 (no monsters,
weapons and items respawn). A session the game itself ends (for example a full
extension-record table) is kept as it is: its end tick is recorded.

Two more sessions are built to fill the tables (<map>-dm4-gibs, BB1 and CPBB03,
BloodBath with 4 players, up to 20,000 ticks): every player gets every weapon
with full ammunition and armour at tick 0 and after every 300 ticks, and the
autopilot closes in on the nearest living opponent with explosives (`apmode 1`).
"""
import hashlib
import json
import pathlib
import shutil
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import b64fix  # noqa: E402
import capture  # noqa: E402
import play  # noqa: E402

TICKS = 3000
GIBS_TICKS = 20000
GIBS_CHUNK = 300
POOL = 2048
SKILL = 2
SEED = 7
KEY_EVERY = 300
RAW = capture.TMP / "mp"
VAULT_RUN = '"$HOME/%s/run/%%s/stdout.log"' % capture.ENV["ORACLE_VAULT_DIR"]
GAME_TYPES = {1: "coop", 2: "bloodbath", 3: "teams"}
NETOPTS = {1: (1, 0, 0, 0, 1, 0), 2: (0, 2, 1, 0, 1, 0), 3: (0, 2, 1, 0, 1, 0)}
NETOPT_KEYS = ("monsters", "weapons", "items", "respawn", "friendly_fire", "player_keys")
START_KEYS = ("x", "y", "z", "ang_q16", "sectnum")


def sessions():
    """[(key, map name, add-on, players, game type)]; keys ending in -gibs are the table-filling sessions"""
    out = []
    for m in ("e1m1", "e2m1", "e3m1"):
        out += [("%s-coop%d" % (m, n), m.upper(), 0, n, 1) for n in (2, 3, 4)]
    for m in ["bb%d" % i for i in range(1, 9)] + ["cpbb%02d" % i for i in range(1, 5)]:
        out += [("%s-dm%d" % (m, n), m.upper(), int(m.startswith("cp")), n, 2) for n in (2, 4)]
    out += [("%s-teams4" % m, m.upper(), 0, 4, 3) for m in ("bb1", "bb4")]
    out += [("%s-dm4-gibs" % m, m.upper(), int(m.startswith("cp")), 4, 2) for m in ("bb1", "cpbb03")]
    return out


def head(out, mapname, n, gt, gibs):
    lines = ["out %s" % out, "vanilla 0", "skill %d" % SKILL, "spritepool %d" % POOL, "players %d %d" % (n, gt),
            "netopts %s" % " ".join(str(v) for v in NETOPTS[gt]), "map %s" % mapname, "noexit", "mplog m",
            "trace t"]
    return lines + (["apmode 1", "give"] if gibs else [])


def steps(gibs, fmt):
    """The job's tick steps: one step of TICKS, or GIBS_TICKS in chunks each followed by `give`."""
    if not gibs:
        return [fmt % TICKS]
    out = []
    for _ in range(GIBS_TICKS // GIBS_CHUNK):
        out += [fmt % GIBS_CHUNK, "give"]
    if GIBS_TICKS % GIBS_CHUNK:
        out.append(fmt % (GIBS_TICKS % GIBS_CHUNK))
    return out


def session_run(out, lines, name, cryptic):
    """Run a job; returns the tick at which the game ended the process, or None, and a reason."""
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    try:
        play.job(out / "session.job", lines, name, cryptic)
    except SystemExit:
        pass
    if not (out / "ABORTED.txt").exists():
        return None, None
    tick = int((out / "ABORTED.txt").read_text().split()[-1])
    # The message names upstream source lines: it is only classified here, never copied.
    msg = capture.vault('grep -h "Out of free\\|Assertion failed\\|^oracle:" %s | tail -n 1' % (VAULT_RUN % name)).stdout
    reason = "extension-record (xsprite) table full" if "XSprites" in msg else "other game stop (see console)"
    print("  %s: the game ended the process at tick %d: %s" % (name, tick, msg.strip().split("| ", 1)[-1]))
    return tick, reason


def read_mplog(text):
    """State lines and events of an .mplog (docs/specs/oracle-fixtures.md section 17)."""
    teams, states, events = {}, [], []
    for line in text.splitlines():
        w = line.split()
        if not w or w[0] == "#":
            continue
        if w[0] == "p":
            teams[int(w[1])] = int(w[3])
        elif w[0] == "s":
            states.append(tuple(int(v) for v in w[1:]))
        elif w[0] == "x":
            events.append(("x", int(w[1]), " ".join(w[2:])))
        else:
            events.append((w[0],) + tuple(int(v) for v in w[1:]))
    return teams, states, events


def one(key, mapname, cryptic, n, gt, fix):
    """Generate, replay twice, write the fixture files of one session; returns its manifest capture."""
    gibs = key.endswith("-gibs")
    ticks = GIBS_TICKS if gibs else TICKS
    gout = RAW / ("gen-%s" % key)
    shutil.rmtree(gout, ignore_errors=True)
    gout.mkdir(parents=True)
    prefix = gout / "in"
    lines = head(gout, mapname, n, gt, gibs) + steps(gibs, "autopilotmp %%d %d %s" % (SEED, prefix))
    lines += ["endtrace", "peaks p"]
    ended, reason = session_run(gout, lines, "mp-gen-%s" % key, cryptic)
    gout_inputs = [prefix.parent / ("in-p%d.txt" % p) for p in range(n)]
    runs = []
    for tag in ("a", "b"):
        rout = RAW / ("replay-%s-%s" % (tag, key))
        lines = head(rout, mapname, n, gt, gibs) + ["input %s" % gout_inputs[0]]
        lines += ["inputp %d %s" % (p, gout_inputs[p]) for p in range(1, n)]
        lines += steps(gibs, "run %d") + ["endtrace", "peaks p"]
        rended, _ = session_run(rout, lines, "mp-%s-%s" % (tag, key), cryptic)
        if rended != ended:
            raise SystemExit("mp: %s: replay %s ended at %s, the generating run at %s" % (key, tag, rended, ended))
        runs.append(rout)
    for name in ("t.trace", "m.mplog") + (("FULL.txt",) if (gout / "FULL.txt").exists() else ()):
        ref = (gout / name).read_bytes()
        if any((r / name).read_bytes() != ref for r in runs):
            raise SystemExit("mp: %s: %s differs between the generating run and its replays" % (key, name))
    out = runs[0]
    data = (out / "t.trace").read_bytes()
    idx = play.trace_index(data)
    trace = b64fix.Trace(data, keep=False, check_hashes=False, key_every=KEY_EVERY)
    last = ended if ended is not None else ticks
    if (trace.hash_errors or trace.players != n or idx[-1][0] != last or len(idx) != last + 1
            or len(trace.keyframes) != last // KEY_EVERY + 1):
        raise SystemExit("mp: the trace of %s does not verify" % key)
    first = trace.records[0]["players"]
    mplog = (out / "m.mplog").read_text()
    teams, states, events = read_mplog(mplog)
    if len(states) != last + 1 or [s[0] for s in states] != list(range(last + 1)) or len(teams) != n:
        raise SystemExit("mp: the event log of %s does not verify" % key)
    peaks = capture.read_kv(out / ("ABORTED.peaks" if ended is not None else "p.peaks"), play.PEAK_KEYS)
    rel = "mp/%s/" % key
    files = []
    for p in range(n):
        body = ("# build64 oracle multiplayer session %s, player %d of %d, autopilot seed %d; "
                "see test/oracle/mp.py\n" % (key, p, n, SEED)).encode() + gout_inputs[p].read_bytes()
        files.append(entry(fix, rel + "input-p%d.txt" % p, body))
    files.append(entry(fix, rel + "mp.hashes", "".join("%d %016x\n" % (r[0], r[4]) for r in idx).encode()))
    files.append(entry(fix, rel + "mp.k%d" % KEY_EVERY, trace.keyframe_file(KEY_EVERY)))
    files.append(entry(fix, rel + "mp.mplog", mplog.encode()))
    frags = {p: 0 for p in range(n)}
    scores, deaths = {}, {p: 0 for p in range(n)}
    for e in events:
        if e[0] == "c":
            frags[e[2]] = e[3]
        elif e[0] == "t":
            scores[e[2]] = e[3]
        elif e[0] == "d":
            deaths[e[2]] += 1
    pool_empty = next((s[0] for s in states if s[3] > 0), None)
    full = [e[1:] for e in events if e[0] == "x"]
    xpeak = max(states, key=lambda s: s[2])
    for r in [gout] + runs:
        shutil.rmtree(r)
    return {
        "kind": "multiplayer", "key": key, "map": mapname, "cryptic_passage": cryptic, "players": n,
        "game_type": gt, "game": GAME_TYPES[gt], "netopts": dict(zip(NETOPT_KEYS, NETOPTS[gt])),
        "skill": SKILL, "sprite_pool": POOL, "autopilot_seed": SEED, "ticks": last,
        "built_to_fill_tables": gibs, "ticks_planned": ticks,
        "ended_by_game_at_tick": ended, "end_reason": reason, "files": files,
        "start": [{k: pl[k] for k in START_KEYS} for pl in first], "teams": [teams[p] for p in range(n)],
        "deaths": [deaths[p] for p in range(n)], "frags": [frags[p] for p in range(n)],
        "team_scores": {str(k): v for k, v in sorted(scores.items())},
        "sprite_pool_first_empty_tick": pool_empty,
        "first_full": [{"tick": f[0], "what": f[1]} for f in full],
        "xsprites_in_use_peak": xpeak[2], "xsprites_in_use_peak_tick": xpeak[0],
        "peaks": peaks,
        "trace": {"kept": False, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                  "last_hash": "%016x" % idx[-1][4]},
    }


def entry(fix, rel, body):
    path = fix / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(body)
    return {"path": rel, "bytes": path.stat().st_size, "sha256": capture.sha256(path)}


def run(sel, fix, write_manifest=True):
    captures = []
    for key, mapname, cryptic, n, gt in sel:
        t0 = time.monotonic()
        c = one(key, mapname, cryptic, n, gt, fix)
        captures.append(c)
        print("run %-13s %5.1f s  ticks %4d%s  deaths %-12s frags %-14s pool-empty %-5s xsprites %5d @%-5d live %4d" % (
            key, time.monotonic() - t0, c["ticks"], " (ended)" if c["ended_by_game_at_tick"] is not None else "",
            ",".join(map(str, c["deaths"])), ",".join(map(str, c["frags"])), c["sprite_pool_first_empty_tick"],
            c["xsprites_in_use_peak"], c["xsprites_in_use_peak_tick"], c["peaks"]["live_peak"]))
    if not write_manifest:
        return
    manifest = {
        "format": 1, "set": "mp", "oracle": capture.oracle_info(),
        "settings": {"vanilla": 0, "noone_extensions": 0, "skill": SKILL, "sprite_pool": POOL,
                     "clock": capture.CLOCK_NOTE, "sound": capture.SOUND_NOTE,
                     "session": "%d ticks of autopilot input for every player (seed %d), replayed twice; "
                                "level exits ignored; sessions marked built_to_fill_tables: %d ticks, every "
                                "weapon with full ammunition and armour for every player at tick 0 and after "
                                "every %d ticks, autopilot mode 1 (close in with explosives)"
                                % (TICKS, SEED, GIBS_TICKS, GIBS_CHUNK),
                     "peaks": "sampled at map start and after every tick"},
        "data": capture.data_hashes(1),
        "captures": captures,
    }
    path = fix / "manifest" / "mp.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(manifest, indent=1, sort_keys=True) + "\n")
    total = sum(f["bytes"] for c in captures for f in c["files"])
    print("mp: %d sessions, %d files, %d bytes" % (len(captures), sum(len(c["files"]) for c in captures), total))


def verify(sel):
    root = RAW / "verify"
    shutil.rmtree(root, ignore_errors=True)
    run(sel, root)
    fresh = capture.tree_hashes(root)
    bad = [p for p, h in fresh.items() if not (capture.FIX / p).is_file() or capture.sha256(capture.FIX / p) != h]
    digest = hashlib.sha256(json.dumps(fresh, sort_keys=True).encode()).hexdigest()
    print("verify mp: %d files, tree %s, %s" % (len(fresh), digest[:16], "IDENTICAL" if not bad else "DIFFERENT"))
    for p in bad[:20]:
        print("  differs: %s" % p)
    shutil.rmtree(root)
    return not bad


def main(argv):
    if not argv or argv[0] not in ("list", "run", "verify"):
        print(__doc__)
        return 2
    every = sessions()
    sel = [s for s in every if s[0] in argv[1:]] if argv[1:] else every
    if len(sel) != (len(argv) - 1 or len(every)):
        raise SystemExit("mp: unknown session in %s" % argv[1:])
    t0 = time.monotonic()
    if argv[0] == "list":
        for key, name, cryptic, n, gt in sel:
            print(key, name, n, GAME_TYPES[gt], "add-on" if cryptic else "base")
        return 0
    if argv[0] == "run":
        run(sel, capture.FIX, write_manifest=not argv[1:])
    else:
        ok = verify(every)
        print("mp verify: %s, %.1f s" % ("PASS" if ok else "FAIL", time.monotonic() - t0))
        return 0 if ok else 1
    print("mp %s: %.1f s" % (argv[0], time.monotonic() - t0))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
