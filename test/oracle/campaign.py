#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""One autopilot play session and one start picture for every map (dirty side).

  campaign.py list             the maps: every level the game's INI names, then
                               the add-on's (asked from the oracle)
  campaign.py gen [<map>...]   generate inputs/camp-<map>.txt with the oracle's
                               autopilot and require a byte-identical replay
  campaign.py run [<map>...]   replay every session and write, under the fixture
                               tree: input/camp-<map>.txt, trace/<map>/camp.hashes,
                               trace/<map>/camp.k300, pic/campaign/<map>-start-320x200.png,
                               pic/campaign/poses.txt, manifest/campaign.json
                               (with a map list, the manifest is not rewritten)
  campaign.py verify           a second full run into scratch must be byte-identical

Session rules as play.py: skill 4, god mode, every weapon with full ammunition
and armour at tick 0 and after tick 1,800, level exits ignored, sprite pool
2048, add-on maps with the add-on's INI and art; 3,000 ticks. A session that
the game itself ends (failed game assertion) is regenerated with the next
seed; the seeds tried first are named in the input script's header and in the
manifest. The picture is taken from the player's eye at tick 0 in a run of
its own, without HUD or weapon.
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
CHUNKS = (1800, 1200)   # "give" after each
POOL = 2048
KEY_EVERY = 300
SIZE = (320, 200)
RAW = capture.TMP / "campaign"
VAULT_RUN = '"$HOME/%s/run/%%s/stdout.log"' % capture.ENV["ORACLE_VAULT_DIR"]


def maps():
    """[(key, map name, add-on)]: the level lists of the base INI and of the add-on's INI."""
    out = []
    for cryptic in (0, 1):
        d = RAW / "levels"
        d.mkdir(parents=True, exist_ok=True)
        play.job(d / "levels.job", ["out %s" % d, "levels l%d" % cryptic], "campaign-levels", cryptic)
        for line in (d / ("l%d.levels" % cryptic)).read_text().splitlines():
            name = line.split()[2]
            if not name.isalnum():
                raise SystemExit("campaign: unexpected map name")
            out.append((name.lower(), name.upper(), cryptic))
    if len({m[0] for m in out}) != len(out):
        raise SystemExit("campaign: duplicate map names")
    return out


def input_path(key):
    return HERE / "inputs" / ("camp-%s.txt" % key)


def steps(fmt):
    lines = []
    for n in CHUNKS:
        lines += [fmt % n, "give"]
    return lines


def run_session(out, lines, name, cryptic):
    """Run a job; returns (seconds, None) or (seconds, (tick, message)) when the process ended early."""
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    t0 = time.monotonic()
    try:
        play.job(out / "session.job", lines, name, cryptic)
    except SystemExit:
        pass
    secs = time.monotonic() - t0
    if (out / "ABORTED.txt").exists():
        tick = int((out / "ABORTED.txt").read_text().split()[-1])
        # The message names upstream source lines: it goes to the console and the
        # operator's notes only, never into a fixture or a committed file.
        msg = capture.vault('grep -h "Assertion failed\\|^oracle:" %s | tail -n 1' % (VAULT_RUN % name)).stdout.strip()
        return secs, (tick, msg.split("| ", 1)[-1] or "process ended")
    return secs, None


def replay(key, mapname, cryptic, tag="replay"):
    out = RAW / ("%s-%s" % (tag, key))
    lines = play.head(out, mapname, POOL) + ["input %s" % input_path(key), "trace t"]
    lines += steps("run %d") + ["endtrace", "peaks p"]
    secs, ended = run_session(out, lines, "campaign-%s" % key, cryptic)
    if ended:
        raise SystemExit("campaign: the replay of %s ended at tick %d: %s" % (key, ended[0], ended[1]))
    return out, secs


def gen(sel):
    for key, mapname, cryptic in sel:
        failed = []
        for attempt in range(10):
            out = RAW / ("gen-%s" % key)
            seed = 7 + 100 * attempt
            script = out / "input.txt"
            lines = play.head(out, mapname, POOL) + ["trace t"]
            lines += steps("autopilot %%d %d %s" % (seed, script)) + ["endtrace", "peaks p"]
            secs, ended = run_session(out, lines, "campaign-gen-%s" % key, cryptic)
            if not ended:
                break
            failed.append((seed, ended[0]))
            print("gen %s: seed %d: process ended at tick %d: %s" % (key, seed, ended[0], ended[1]))
        else:
            raise SystemExit("campaign: no seed completes %s" % key)
        text = "# build64 oracle campaign session: %s, autopilot seed %d; see test/oracle/campaign.py\n" % (mapname, seed)
        if failed:
            text += "# seeds tried first: %s\n" % ", ".join("%d (game ended the process at tick %d)" % f for f in failed)
        input_path(key).write_text(text + script.read_text())
        if capture.check_input(input_path(key)) != TICKS:
            raise SystemExit("campaign: %s is not %d ticks" % (input_path(key), TICKS))
        rout, _ = replay(key, mapname, cryptic)
        same = (rout / "t.trace").read_bytes() == (out / "t.trace").read_bytes()
        print("gen %s: %.1f s, seed %d, replay trace %s" % (key, secs, seed, "IDENTICAL" if same else "DIFFERENT"))
        if not same:
            raise SystemExit("campaign: the replay of %s differs from the generating run" % key)
        shutil.rmtree(out)
        shutil.rmtree(rout)


def header_seeds(path):
    """(seed used, [(seed, tick)] tried first) from the header of an input script."""
    seed, failed = None, []
    for line in path.read_text().splitlines():
        if not line.startswith("#"):
            break
        if "autopilot seed" in line:
            seed = int(line.split("autopilot seed")[1].split(";")[0])
        if line.startswith("# seeds tried first:"):
            for part in line.split(":", 1)[1].split(","):
                words = part.replace("(", " ").replace(")", " ").split()
                failed.append({"seed": int(words[0]), "ended_at_tick": int(words[-1])})
    return seed, failed


def entry(fix, rel, body=None):
    path = fix / rel
    if body is not None:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(body)
    return {"path": rel, "bytes": path.stat().st_size, "sha256": capture.sha256(path)}


def run(sel, fix, write_manifest=True):
    captures, rows, palettes, pics, dark = [], [], {}, [], []
    for key, mapname, cryptic in sel:
        inp = input_path(key)
        if not inp.exists() or capture.check_input(inp) != TICKS:
            raise SystemExit("campaign: %s missing or not %d ticks; run `campaign.py gen`" % (inp, TICKS))
        ientry = entry(fix, "input/%s" % inp.name, inp.read_bytes())
        out, secs = replay(key, mapname, cryptic)
        peaks = capture.read_kv(out / "p.peaks", play.PEAK_KEYS)
        per_stat = {}
        for line in (out / "p.peaks").read_text().splitlines():
            parts = line.split()
            if parts[:1] == ["stat"] and len(parts) == 4:
                per_stat[str(int(parts[1]))] = {"peak": int(parts[2]), "tick": int(parts[3])}
        data = (out / "t.trace").read_bytes()
        idx = play.trace_index(data)
        trace = b64fix.Trace(data, keep=False, check_hashes=False, key_every=KEY_EVERY)
        if (trace.hash_errors or len(idx) != TICKS + 1 or len(trace.keyframes) != TICKS // KEY_EVERY + 1
                or max(r[3] for r in idx) != peaks["live_peak"] or peaks["pool"] != POOL):
            raise SystemExit("campaign: the trace of %s does not verify" % key)
        files = [
            entry(fix, "trace/%s/camp.hashes" % key, "".join("%d %016x\n" % (r[0], r[4]) for r in idx).encode()),
            entry(fix, "trace/%s/camp.k%d" % (key, KEY_EVERY), trace.keyframe_file(KEY_EVERY)),
        ]
        seed, failed = header_seeds(inp)
        captures.append({
            "kind": "play", "map": mapname, "key": key, "cryptic_passage": cryptic, "session": 1,
            "sprite_pool": POOL, "ticks": TICKS, "input": ientry, "input_file": ientry["path"], "files": files,
            "autopilot_seed": seed, "seeds_tried_first": failed, "aborted": False, "aborted_at_tick": None,
            "peaks": dict(peaks, per_statnum=per_stat),
            "trace": {"kept": False, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                      "last_hash": "%016x" % idx[-1][4]},
        })
        shutil.rmtree(out)

        # start picture, in a run of its own (drawing writes into the world tables)
        pout = RAW / ("pic-%s" % key)
        tag = "%s-start-%dx%d" % (key, SIZE[0], SIZE[1])
        lines = ["out %s" % pout, "vanilla 0", "skill %d" % play.SKILL, "spritepool %d" % POOL, "map %s" % mapname,
                 "picplayer %s %d %d" % (tag, SIZE[0], SIZE[1])]
        _, ended = run_session(pout, lines, "campaign-pic-%s" % key, cryptic)
        if ended:
            raise SystemExit("campaign: the picture run of %s ended: %s" % (key, ended[1]))
        rec = capture.read_kv(pout / (tag + ".pose"), capture.POSE_KEYS)
        pal = (pout / (tag + ".rgb")).read_bytes()
        pix = (pout / (tag + ".pix")).read_bytes()
        if len(set(pix)) < 2:
            raise SystemExit("campaign: the start picture of %s is one flat colour" % key)
        if len(set(pix)) < 8:
            dark.append(key)
        palname = "palette-%s.rgb" % hashlib.sha256(pal).hexdigest()[:8]
        palettes[palname] = pal
        rel = "pic/campaign/%s.png" % tag
        (fix / rel).parent.mkdir(parents=True, exist_ok=True)
        capture.write_png(fix / rel, SIZE[0], SIZE[1], pix, pal)
        pics.append(entry(fix, rel))
        rows.append([tag + ".png"] + [str(rec[k]) for k in capture.POSE_KEYS] + [palname])
        shutil.rmtree(pout)
        print("run %-7s %.1f s  live %4d  xsprites %4d  events %3d  pool-empty %d  exits %d  colours %3d  files %8d B%s" % (
            key, secs, peaks["live_peak"], peaks["xsprite_peak"], peaks["event_peak"], peaks["pool_empty_calls"],
            peaks["level_exits_ignored"], len(set(pix)), sum(f["bytes"] for f in files) + ientry["bytes"] + pics[-1]["bytes"],
            "  seeds tried first: %s" % failed if failed else ""))
    if not write_manifest:
        return
    table = "# build64 oracle pose records; docs/specs/oracle-fixtures.md section 6\n"
    table += " ".join(["file"] + list(capture.POSE_KEYS) + ["palette"]) + "\n"
    table += "".join(" ".join(r) + "\n" for r in rows)
    pics.append(entry(fix, "pic/campaign/poses.txt", table.encode()))
    for palname, pal in sorted(palettes.items()):
        pics.append(entry(fix, "pic/campaign/%s" % palname, pal))
    # A start can be dark by nature (E1M1 begins inside a closed grave): the floor
    # for these pictures is 2 colours, and the maps below 8 are named.
    captures.append({"kind": "pictures", "map": "every map, from the player start", "tick": 0, "files": pics,
                     "min_colours": 2, "fewer_than_8_colours": dark})
    manifest = {
        "format": 1, "set": "campaign", "oracle": capture.oracle_info(),
        "settings": {"vanilla": 0, "noone_extensions": 0, "skill": play.SKILL, "game": "single player",
                     "cryptic_passage": "per capture", "sprite_pool": POOL, "clock": capture.CLOCK_NOTE,
                     "sound": capture.SOUND_NOTE,
                     "session": "god mode; every weapon, full ammunition and armour at tick 0 and after tick %d; "
                                "level exits ignored; %d ticks of autopilot input" % (CHUNKS[0], TICKS),
                     "peaks": "sampled at map start and after every tick"},
        "data": capture.data_hashes(1),
        "captures": captures,
    }
    path = fix / "manifest" / "campaign.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(manifest, indent=1, sort_keys=True) + "\n")
    total = sum(f["bytes"] for c in captures for f in c["files"]) + sum(c["input"]["bytes"] for c in captures if c.get("input"))
    print("campaign: %d maps, %d fixture files, %d bytes" % (
        len(sel), sum(len(c["files"]) for c in captures) + len(sel), total))


def verify(sel):
    root = RAW / "verify"
    shutil.rmtree(root, ignore_errors=True)
    run(sel, root)
    fresh = capture.tree_hashes(root)
    bad = [p for p, h in fresh.items() if not (capture.FIX / p).is_file() or capture.sha256(capture.FIX / p) != h]
    digest = hashlib.sha256(json.dumps(fresh, sort_keys=True).encode()).hexdigest()
    print("verify campaign: %d files, tree %s, %s" % (len(fresh), digest[:16], "IDENTICAL" if not bad else "DIFFERENT"))
    for p in bad[:20]:
        print("  differs: %s" % p)
    shutil.rmtree(root)
    return not bad


def main(argv):
    if not argv or argv[0] not in ("list", "gen", "run", "verify"):
        print(__doc__)
        return 2
    every = maps()
    sel = [m for m in every if m[0] in argv[1:]] if argv[1:] else every
    if len(sel) != (len(argv) - 1 or len(every)):
        raise SystemExit("campaign: unknown map in %s" % argv[1:])
    t0 = time.monotonic()
    if argv[0] == "list":
        for key, name, cryptic in sel:
            print(key, name, "add-on" if cryptic else "base")
        return 0
    if argv[0] == "gen":
        gen(sel)
    elif argv[0] == "run":
        run(sel, capture.FIX, write_manifest=not argv[1:])
    else:
        ok = verify(every)
        print("campaign verify: %s, %.1f s" % ("PASS" if ok else "FAIL", time.monotonic() - t0))
        return 0 if ok else 1
    print("campaign %s: %.1f s" % (argv[0], time.monotonic() - t0))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
