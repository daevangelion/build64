#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Long play sessions for table sizing (dirty side).

  play.py gen [<map>...]      generate the input scripts with the oracle's
                              autopilot (pool 4096) into test/oracle/inputs/,
                              then replay each and require a byte-identical trace
  play.py run [<map>...]      replay every session at sprite pools 2048 and 4096;
                              peaks and pool comparison into
                              fixtures/manifest/play-<map>.json

A session: hardest skill (4), god mode, every weapon with full ammunition and
armour (the game's own cheats) at the start and again every 1,800 ticks, level
exits ignored, 9,000 ticks (5 minutes) of input from the autopilot: run
forward, turn away when stuck, random turns, strafes, jumps and crouches,
attack held (released 8 ticks in 64; alternate attack every third 10-second
block), use every 16 ticks, a random weapon every 10 seconds. Traces are
compared in scratch and not kept (about 30 MB each); the manifest records
their size, SHA-256 and last hash so a rerun can be checked.
"""
import json
import pathlib
import shutil
import struct
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import capture  # noqa: E402

MAPS = {  # set key: (map, add-on)
    "cp09": ("CP09", 1),   # most sectors and walls
    "e2m5": ("E2M5", 0),   # most sprites in the base game
    "e3m1": ("E3M1", 0),   # most sprites in one sector
    "e1m6": ("E1M6", 0),   # most extension records
}
SESSIONS = 3
TICKS = 9000
CHUNK = 1800
POOLS = (2048, 4096)
EXHAUST_POOL = 1536  # session 1 is also run with a pool too small for it, to see what the game does
KEEP_POOL = 2048     # the pool whose per-tick hashes and key records are kept as fixtures (D16)
KEY_EVERY = 300      # ticks between complete records
SKILL = 4
PEAK_KEYS = ("ticks", "pool", "live_peak", "live_peak_tick", "xsprite_peak", "xsprite_peak_tick", "event_peak",
             "event_peak_tick", "pool_empty_calls", "pool_empty_ticks", "pool_empty_first_tick",
             "purge_list_at_first_empty", "level_exits_ignored")
RAW = capture.TMP / "play"


def head(out, mapname, pool):
    return ["out %s" % out, "vanilla 0", "skill %d" % SKILL, "spritepool %d" % pool, "map %s" % mapname,
            "god", "give", "noexit"]


def chunks(step):
    lines = []
    for _ in range(TICKS // CHUNK):
        lines += [step, "give"]
    return lines


def job(path, lines, name, cryptic):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n")
    return capture.run_job(path, name, cryptic)


def input_path(key, s):
    return HERE / "inputs" / ("play-%s-s%d.txt" % (key, s))


def replay(key, s, pool):
    mapname, cryptic = MAPS[key]
    out = RAW / ("%s-s%d-p%d" % (key, s, pool))
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    lines = head(out, mapname, pool) + ["input %s" % input_path(key, s), "trace t"]
    lines += chunks("run %d" % CHUNK) + ["endtrace", "peaks p"]
    secs = job(out / "replay.job", lines, "play-%s-%d-%d" % (key, s, pool), cryptic)
    return out, secs


def gen(keys):
    for key in keys:
        mapname, cryptic = MAPS[key]
        for s in range(1, SESSIONS + 1):
            # A session that ends in a game assertion is regenerated with the
            # next seed; the failed seeds are named in the script's header.
            failed = []
            for attempt in range(10):
                out = RAW / ("gen-%s-s%d" % (key, s))
                shutil.rmtree(out, ignore_errors=True)
                out.mkdir(parents=True)
                script = out / "input.txt"
                seed = 1000 * s + 7 + 100 * attempt
                lines = head(out, mapname, 4096) + ["trace t"]
                lines += chunks("autopilot %d %d %s" % (CHUNK, seed, script)) + ["endtrace", "peaks p"]
                secs = job(out / "gen.job", lines, "play-gen-%s-%d" % (key, s), cryptic)
                if not (out / "ABORTED.txt").exists():
                    break
                tick = int((out / "ABORTED.txt").read_text().split()[-1])
                failed.append("%d (game assertion at tick %d)" % (seed, tick))
                print("gen %s s%d: seed %d ended in a game assertion at tick %d" % (key, s, seed, tick))
            else:
                raise SystemExit("play: no seed completes %s session %d" % (key, s))
            text = "# build64 oracle play session: %s, session %d, autopilot seed %d; see test/oracle/play.py\n" % (
                mapname, s, seed)
            if failed:
                text += "# seeds tried first: %s\n" % ", ".join(failed)
            input_path(key, s).write_text(text + script.read_text())
            if capture.check_input(input_path(key, s)) != TICKS:
                raise SystemExit("play: %s is not %d ticks" % (input_path(key, s), TICKS))
            rout, _ = replay(key, s, 4096)
            same = (rout / "t.trace").read_bytes() == (out / "t.trace").read_bytes()
            print("gen %s s%d: %.1f s, %d input lines, replay trace %s" % (
                key, s, secs, len(input_path(key, s).read_text().splitlines()),
                "IDENTICAL" if same else "DIFFERENT"))
            if not same:
                raise SystemExit("play: the replay of %s session %d differs from the generating run" % (key, s))
            shutil.rmtree(out)
            shutil.rmtree(rout)


def trace_index(data):
    """Per record: (tick, player block bytes, wrand state, live count, hash), skipping the bodies."""
    if data[:4] != b"B64T":
        raise SystemExit("play: not a trace")
    _, nsec, nwal, nplayer, sbytes, count, _ = struct.unpack_from("<7i", data, 4)
    off, out = 32, []
    for _ in range(count):
        tick, = struct.unpack_from("<i", data, off)
        off += 48
        player = data[off:off + 4 * nplayer]
        off += 4 * nplayer
        wseed, _, live, nchg = struct.unpack_from("<Iiii", data, off)
        off += 16 + nchg * sbytes
        nrem, = struct.unpack_from("<i", data, off)
        off += 4 + 4 * nrem
        n, = struct.unpack_from("<i", data, off)
        off += 4 + 16 * n
        n, = struct.unpack_from("<i", data, off)
        off += 4 + 12 * n
        h, = struct.unpack_from("<Q", data, off)
        off += 8
        out.append((tick, player, wseed, live, h))
    if off != len(data):
        raise SystemExit("play: trace size")
    return out


def first_diff(a, b, field):
    for ra, rb in zip(a, b):
        if ra[field] != rb[field]:
            return ra[0]
    return None if len(a) == len(b) else min(len(a), len(b))


def session_files(key, s, data, idx):
    """The two kept files of a session: per-tick hashes and complete records every KEY_EVERY ticks."""
    import b64fix
    hashes = "".join("%d %016x\n" % (r[0], r[4]) for r in idx).encode()
    trace = b64fix.Trace(data, keep=False, check_hashes=False, key_every=KEY_EVERY)
    if trace.hash_errors or len(trace.keyframes) != TICKS // KEY_EVERY + 1:
        raise SystemExit("play: key records of %s s%d do not verify" % (key, s))
    base = "trace/%s/play-s%d" % (key, s)
    return {base + ".hashes": hashes, base + ".k%d" % KEY_EVERY: trace.keyframe_file(KEY_EVERY)}


def verify(keys):
    """Fresh replays at KEEP_POOL must reproduce the kept files byte for byte."""
    ok = True
    for key in keys:
        for s in range(1, SESSIONS + 1):
            out, _ = replay(key, s, KEEP_POOL)
            data = (out / "t.trace").read_bytes()
            fresh = session_files(key, s, data, trace_index(data))
            same = all((capture.FIX / rel).is_file() and (capture.FIX / rel).read_bytes() == body
                       for rel, body in fresh.items())
            ok &= same
            print("verify play %s s%d: %s (%s)" % (key, s, "IDENTICAL" if same else "DIFFERENT", ", ".join(
                "%s %s" % (pathlib.PurePosixPath(rel).name, capture.hashlib.sha256(body).hexdigest()[:16])
                for rel, body in fresh.items())))
            shutil.rmtree(out)
    return ok


def run(keys):
    for key in keys:
        mapname, cryptic = MAPS[key]
        captures, compare = [], []
        for s in range(1, SESSIONS + 1):
            inp = input_path(key, s)
            if capture.check_input(inp) != TICKS:
                raise SystemExit("play: %s missing or not %d ticks; run `play.py gen`" % (inp, TICKS))
            rel = "input/%s" % inp.name
            (capture.FIX / "input").mkdir(parents=True, exist_ok=True)
            shutil.copyfile(inp, capture.FIX / rel)
            ientry = {"path": rel, "bytes": inp.stat().st_size, "sha256": capture.sha256(inp)}
            index = {}
            for pool in POOLS + ((EXHAUST_POOL,) if s == 1 else ()):
                out, secs = replay(key, s, pool)
                aborted = (out / "ABORTED.txt").exists()
                abort_tick = int((out / "ABORTED.txt").read_text().split()[-1]) if aborted else None
                peaks = capture.read_kv(out / ("ABORTED.peaks" if aborted else "p.peaks"), PEAK_KEYS)
                per_stat = {}
                for line in (out / ("ABORTED.peaks" if aborted else "p.peaks")).read_text().splitlines():
                    parts = line.split()
                    if parts[:1] == ["stat"] and len(parts) == 4:
                        per_stat[str(int(parts[1]))] = {"peak": int(parts[2]), "tick": int(parts[3])}
                data = (out / "t.trace").read_bytes() if (out / "t.trace").exists() else b""
                idx = trace_index(data) if not aborted else []
                if idx and max(r[3] for r in idx) != peaks["live_peak"]:
                    raise SystemExit("play: trace and peak counter disagree for %s s%d pool %d" % (key, s, pool))
                index[pool] = idx
                files = []
                if pool == KEEP_POOL and not aborted:
                    for frel, body in session_files(key, s, data, idx).items():
                        (capture.FIX / frel).parent.mkdir(parents=True, exist_ok=True)
                        (capture.FIX / frel).write_bytes(body)
                        files.append({"path": frel, "bytes": len(body),
                                      "sha256": capture.hashlib.sha256(body).hexdigest()})
                captures.append({
                    "kind": "play", "map": mapname, "session": s, "sprite_pool": pool, "ticks": TICKS,
                    "input": ientry if pool == KEEP_POOL else None, "files": files, "aborted": aborted,
                    "input_file": rel, "aborted_at_tick": abort_tick,
                    "peaks": dict(peaks, per_statnum=per_stat),
                    "trace": {"kept": False, "bytes": len(data),
                              "sha256": capture.hashlib.sha256(data).hexdigest() if data else None,
                              "last_hash": "%016x" % idx[-1][4] if idx else None},
                })
                print("play %s s%d pool %d: %.1f s, live %d, xsprites %d, events %d, pool empty %d calls (first tick %d)%s" % (
                    key, s, pool, secs, peaks["live_peak"], peaks["xsprite_peak"], peaks["event_peak"],
                    peaks["pool_empty_calls"], peaks["pool_empty_first_tick"], ", ABORTED" if aborted else ""))
                shutil.rmtree(out)
            a, b = index[POOLS[0]], index[POOLS[1]]
            compare.append({
                "session": s, "pools": list(POOLS), "identical": bool(a) and a == b,
                "first_tick_hash_differs": first_diff(a, b, 4),
                "first_tick_live_count_differs": first_diff(a, b, 3),
                "first_tick_player_differs": first_diff(a, b, 1),
                "first_tick_wrand_differs": first_diff(a, b, 2),
            })
            print("  compare s%d: %s" % (s, compare[-1]))
        manifest = {
            "format": 1, "set": "play-" + key, "oracle": capture.oracle_info(),
            "settings": {"vanilla": 0, "noone_extensions": 0, "skill": SKILL, "game": "single player",
                         "cryptic_passage": cryptic, "sprite_pools": list(POOLS) + [EXHAUST_POOL],
                         "clock": capture.CLOCK_NOTE,
                         "sound": capture.SOUND_NOTE,
                         "session": "god mode; every weapon, full ammunition and armour at tick 0 and after "
                                    "every %d ticks; level exits ignored; %d ticks of autopilot input" % (CHUNK, TICKS),
                         "peaks": "sampled at map start and after every tick"},
            "data": capture.data_hashes(cryptic),
            "captures": captures,
            "pool_comparison": compare,
        }
        path = capture.FIX / "manifest" / ("play-%s.json" % key)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(manifest, indent=1, sort_keys=True) + "\n")


def main(argv):
    if len(argv) < 1 or argv[0] not in ("gen", "run", "verify"):
        print(__doc__)
        return 2
    keys = argv[1:] or list(MAPS)
    for key in keys:
        if key not in MAPS:
            raise SystemExit("play: unknown map %s" % key)
    t0 = time.monotonic()
    if argv[0] == "verify":
        ok = verify(keys)
        print("play verify: %s, %.1f s" % ("PASS" if ok else "FAIL", time.monotonic() - t0))
        return 0 if ok else 1
    (gen if argv[0] == "gen" else run)(keys)
    print("play %s: %.1f s" % (argv[0], time.monotonic() - t0))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
