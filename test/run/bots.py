#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Host acceptance of the server bots, docs/specs/blood-bots.md section 8
items 1-6, on every BloodBath map of the pack:

    test/run/bots.py [--build-dir B] [--out DIR] [--jobs 4] [--maps bb1,...] STEP...

STEP: graph (8.1 and the graph half of 8.5: uncached build, hash check,
reachability, cached load), match (8.2: 4 bots, 10 minutes, skills 1, 3
and 5), skill (8.3: one skill-5 bot against three skill-1 bots, 10 seeds),
determinism (8.4: two runs, same seed, hashes at every 30th tick), fair
(8.6: an enemy that never moves or makes a sound; and a skill-3 match whose
bots believe every spawn full from the map start: items taken by players
they never perceived are seen gone, not planned again before their respawn,
and the takers are not tracked; that case arises by chance, so it must arise
on most of the run's maps, over half of them, while every map must hold the
rest), packs (one skill-3
match with drop packs on: pack pickups, and those a bot's plan went for),
all. The cost items of
8.5 are read from the match runs: the bot thread's CPU time judges them,
the wall time is reported beside it. 8.2's item classes are those with an
item the graph reaches from a start. Binaries: B/host/b64-server and the
cart image B/build64.z64 (make B64_GAME=blood B64_PACK=... host server, a
pack holding the maps). Server runs are unpaced (--tick-us 0) with no
socket (--port 0). Evidence: DIR/<step>/<map>-*.log, DIR/summary.json and
DIR/summary.txt.
"""
import argparse
import concurrent.futures
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
MAPS = ["bb1", "bb2", "bb3", "bb4", "bb5", "bb6", "bb7", "bb8", "cpbb01", "cpbb02", "cpbb03", "cpbb04"]
MATCH_TICKS = 18000          # 10 minutes at 30 Hz
CLASSES = ["weapon", "ammo", "health", "armor", "powerup", "inventory", "key", "flag", "pack"]
BOT_RE = re.compile(r"qw-server-bot: (.*)")
KV_RE = re.compile(r"(\w+)=(\S+)")


def route(out, name, ticks):
    """A BloodBath scene of map `name` (4 slots), compiled."""
    src = out / "routes" / f"bots-{name}.route"
    rbc = src.with_suffix(".rbc")
    if not rbc.exists():
        src.parent.mkdir(parents=True, exist_ok=True)
        src.write_text("# SPDX-License-Identifier: MIT\n"
                       f"scene bots-{name}\nstart boot\nmap {name}\nticks {ticks}\nseed 0\ngame blood play\nhash every 0\n"
                       "match bloodbath 4 skill 2 monsters 0 weapons 2 items 1 respawn 0 ff 1 keys 0\nobserve pools\n")
        subprocess.run([sys.executable, str(ROOT / "tools/routec/routec.py"), str(src), "-o", str(rbc)], check=True, cwd=ROOT)
    return rbc


def server(ns, out, name, log, extra):
    b = pathlib.Path(ns.build_dir)
    cmd = [str(b / "host/b64-server"), "--cart", str(b / "build64.z64"), "--route", str(route(out, name, MATCH_TICKS)),
           "--port", "0", "--wait-clients", "0", "--tick-us", "0"] + [str(x) for x in extra]
    log.parent.mkdir(parents=True, exist_ok=True)
    with open(log, "w") as f:
        rc = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, timeout=ns.timeout).returncode
    return rc, log.read_text(errors="replace")


def bots_of(text):
    rows = []
    for m in BOT_RE.finditer(text):
        rows.append({k: v for k, v in KV_RE.findall(m.group(1))})
    return rows


def graph_step(ns, out, name):
    cache = out / "graph" / f"cache-{name}"
    shutil.rmtree(cache, ignore_errors=True)
    rc1, t1 = server(ns, out, name, out / "graph" / f"{name}-build.log", ["--bot-check", 1, "--bot-cache", cache])
    rc2, t2 = server(ns, out, name, out / "graph" / f"{name}-cached.log", ["--bot-check", 1, "--bot-cache", cache])
    built = re.search(r"bots: graph \S+ built: nodes=(\d+) edges=(\d+) .*build_ms=(\d+) hash_before=(\w+) hash_after=(\w+)", t1)
    loaded = re.search(r"loaded from cache: .*load_ms=(\d+)", t2)
    unreach = [l.split("bots-check: ", 1)[1] for l in t1.splitlines() if l.startswith("bots-check: ") and "nodes=" not in l]
    total = re.search(r"bots-check: \S+ nodes=\d+ edges=\d+ items=(\d+) spawns=(\d+) unreachable=(\d+)", t1)
    r = {"rc_build": rc1, "rc_cached": rc2, "nodes": int(built.group(1)) if built else None,
         "edges": int(built.group(2)) if built else None, "build_ms": int(built.group(3)) if built else None,
         "hash_equal": bool(built and built.group(4) == built.group(5)), "load_ms": int(loaded.group(1)) if loaded else None,
         "targets": int(total.group(1)) + int(total.group(2)) if total else None,
         "unreachable_count": int(total.group(3)) if total else None, "unreachable": unreach}
    # every unreachable target with its reason (8.1): not the bare nearest-point note
    r["no_reason"] = [u for u in unreach if re.search(r"starts: nearest reached point|nothing reached", u)]
    r["pass"] = bool(built and r["hash_equal"] and r["build_ms"] <= 60000 and loaded and r["load_ms"] <= 1000 and not r["no_reason"])
    shutil.rmtree(cache, ignore_errors=True)
    return r


def cache_arg(out, name):
    return ["--bot-cache", out / "cache"]


def match_step(ns, out, name):
    runs = {}
    for skill in (1, 3, 5):
        rc, t = server(ns, out, name, out / "match" / f"{name}-s{skill}.log",
                       ["--ticks", MATCH_TICKS, "--bots", 4, "--bot-skill", skill, "--bot-seed", 1] + cache_arg(out, name))
        classes = re.search(r"item_classes=(\w+)", t)
        reach = re.search(r"item_classes_reachable=(\w+)", t)
        runs[skill] = {"rc": rc, "bots": bots_of(t), "item_classes": int(classes.group(1), 16) if classes else 0,
                       "item_classes_reachable": int(reach.group(1), 16) if reach else 0}
    return runs


def skill_step(ns, out, name):
    wins = 0
    games = []
    for seed in range(1, 11):
        rc, t = server(ns, out, name, out / "skill" / f"{name}-{seed}.log",
                       ["--ticks", MATCH_TICKS, "--bots", 4, "--bot-skills", "5,1,1,1", "--bot-seed", seed] + cache_arg(out, name))
        rows = bots_of(t)
        kills = [int(r.get("kills", 0)) for r in rows]
        strong = [int(r.get("kills", 0)) for r in rows if r.get("skill") == "5"]
        win = bool(strong) and all(strong[0] > k for r, k in zip(rows, kills) if r.get("skill") != "5")
        wins += win
        games.append({"seed": seed, "rc": rc, "kills": kills, "win": win})
    return {"wins": wins, "games": games, "pass": wins >= 8}


def hashes(path):
    h = {}
    for line in pathlib.Path(path).read_text().splitlines():
        p = line.split()
        if p[:1] == ["hash"] and int(p[1]) % 30 == 0:
            h[int(p[1])] = p[2]
    return h


def det_step(ns, out, name):
    logs = []
    for k in (1, 2):
        cmdlog = out / "determinism" / f"{name}-{k}.cmdlog"
        server(ns, out, name, out / "determinism" / f"{name}-{k}.log",
               ["--ticks", ns.det_ticks, "--bots", 4, "--bot-skills", "1,3,5,4", "--bot-seed", 7, "--cmdlog", cmdlog] + cache_arg(out, name))
        logs.append(hashes(cmdlog))
    a, b = logs
    diff = [t for t in sorted(a) if a.get(t) != b.get(t)]
    return {"compared": len(a), "differ": len(diff), "first_differ": diff[:3], "pass": bool(a) and not diff and len(a) == len(b)}


def fair_step(ns, out, name):
    rc, t = server(ns, out, name, out / "fair" / f"{name}.log",
                   ["--ticks", ns.fair_ticks, "--bots", 4, "--bot-statue", 4, "--bot-skill", 5, "--bot-seed", 3] + cache_arg(out, name))
    rows = bots_of(t)
    statue = [r for r in rows if r.get("name") == "BOT-Dusk"]
    slot = int(statue[0]["slot"]) if statue else -1
    seekers = [r for r in rows if r.get("name") != "BOT-Dusk"]
    unknown = sum(int(r.get("aim_unknown", 0)) + int(r.get("path_unknown", 0)) for r in seekers)
    perceived = [bool(int(r.get("perceived", "0"), 16) >> slot & 1) for r in seekers] if slot >= 0 else []
    # the start belief's case: an item taken by a player the bot never perceived
    rc2, t2 = server(ns, out, name, out / "fair" / f"{name}-belief.log",
                     ["--ticks", ns.fair_ticks, "--bots", 4, "--bot-skill", 3, "--bot-seed", 3] + cache_arg(out, name))
    rows2 = bots_of(t2)
    fixed = sum(int(r.get("belief_fixed", 0)) for r in rows2)
    again = sum(int(r.get("belief_again", 0)) for r in rows2)
    unknown2 = sum(int(r.get("aim_unknown", 0)) + int(r.get("path_unknown", 0)) for r in rows2)
    # the case arising is judged over the run's maps (main), not here
    return {"rc": rc, "statue_slot": slot, "unknown_actions": unknown, "perceived_by": perceived,
            "belief_rc": rc2, "belief_fixed": fixed, "belief_again": again, "belief_unknown_actions": unknown2,
            "belief_arose": fixed > 0,
            "pass": rc == 0 and unknown == 0 and rc2 == 0 and again == 0 and unknown2 == 0}


def packs_step(ns, out, name):
    rc, t = server(ns, out, name, out / "packs" / f"{name}.log",
                   ["--ticks", MATCH_TICKS, "--bots", 4, "--bot-skill", 3, "--bot-seed", 1, "--drop-packs"] + cache_arg(out, name))
    rows = bots_of(t)
    deaths = sum(int(r.get("deaths", 0)) for r in rows)
    picked = sum(int(r.get("pickups", "0").split(",")[8]) for r in rows if len(r.get("pickups", "").split(",")) > 8)
    sought = sum(int(r.get("pack_sought", 0)) for r in rows)
    return {"rc": rc, "deaths": deaths, "pack_pickups": picked, "pack_sought": sought, "pass": rc == 0 and sought > 0}


STEPS = {"graph": graph_step, "match": match_step, "skill": skill_step, "determinism": det_step, "fair": fair_step,
         "packs": packs_step}


def judge_match(runs):
    """8.2 and the cost half of 8.5 for one map."""
    stuck = max((int(b.get("stuck_max_ticks", 0)) for r in runs.values() for b in r["bots"]), default=0)
    stuck5 = sum(int(b.get("stuck5", 0)) for r in runs.values() for b in r["bots"])
    present = 0
    reachable = 0
    picked = 0
    for r in runs.values():
        present |= r["item_classes"]
        reachable |= r["item_classes_reachable"]
        for b in r["bots"]:
            for i, n in enumerate(b.get("pickups", "0").split(",")):
                if int(n):
                    picked |= 1 << i
    kills = {}
    for r in runs.values():
        for b in r["bots"]:
            kills[b["name"]] = kills.get(b["name"], 0) + int(b.get("kills", 0))
    # wall time, reported; the bot thread's CPU time (the wall time less what
    # other processes took from it on a shared host) is judged
    us_avg = max((int(b.get("us_avg", 0)) for r in runs.values() for b in r["bots"]), default=0)
    us_max = max((int(b.get("us_max", 0)) for r in runs.values() for b in r["bots"]), default=0)
    cpu_avg = max((int(b.get("us_cpu_avg", 0)) for r in runs.values() for b in r["bots"]), default=0)
    us_cpu = max((int(b.get("us_cpu_max", 0)) for r in runs.values() for b in r["bots"]), default=0)
    replans = sum(int(b.get("replans", 0)) for r in runs.values() for b in r["bots"])
    path_replans = sum(int(b.get("path_replans", 0)) for r in runs.values() for b in r["bots"])
    missing = [CLASSES[i] for i in range(9) if (present & reachable) >> i & 1 and not picked >> i & 1]
    unreachable = [CLASSES[i] for i in range(9) if present >> i & 1 and not reachable >> i & 1]
    return {"stuck_max_s": round(stuck / 30, 1), "stuck_over_5s": stuck5, "classes_missing": missing,
            "classes_unreachable": unreachable, "kills": kills,
            "every_bot_frags": bool(kills) and all(v > 0 for v in kills.values()), "replans": replans, "path_replans": path_replans,
            "us_avg_max": us_avg, "us_worst": us_max, "us_cpu_avg_max": cpu_avg, "us_cpu_worst": us_cpu,
            "pass_match": stuck5 == 0 and not missing and bool(kills) and all(v > 0 for v in kills.values()),
            "pass_cost": cpu_avg <= 300 and us_cpu <= 3000, "rc": [r["rc"] for r in runs.values()]}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", default=os.environ.get("BUILD_DIR", str(WORK / "builds/default")))
    ap.add_argument("--out", default=str(WORK / "evidence/bots"))
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--maps", default=",".join(MAPS))
    ap.add_argument("--timeout", type=int, default=3600)
    ap.add_argument("--det-ticks", type=int, default=3000)
    ap.add_argument("--fair-ticks", type=int, default=9000)
    ap.add_argument("steps", nargs="+")
    ns = ap.parse_args()
    steps = list(STEPS) if "all" in ns.steps else ns.steps
    out = pathlib.Path(ns.out)
    out.mkdir(parents=True, exist_ok=True)
    maps = ns.maps.split(",")
    # the graphs first, once, so the parallel runs load them from the cache
    for name in maps:
        server(ns, out, name, out / "prepare" / f"{name}.log", ["--bot-check", 1] + cache_arg(out, name))
    summary_path = out / "summary.json"
    summary = json.loads(summary_path.read_text()) if summary_path.exists() else {}
    with concurrent.futures.ThreadPoolExecutor(ns.jobs) as pool:
        futs = {(step, name): pool.submit(STEPS[step], ns, out, name) for step in steps for name in maps}
        for (step, name), f in futs.items():
            r = f.result()
            if step == "match":
                r = {"runs": r, **judge_match(r)}
            summary.setdefault(name, {})[step] = r
    if "fair" in steps:
        # 8.6: the belief case must arise on most maps of the run
        arose = [name for name in maps if summary[name]["fair"]["belief_arose"]]
        summary["fair_run"] = {"maps": len(maps), "belief_arose": len(arose), "belief_arose_maps": arose,
                               "pass": 2 * len(arose) > len(maps)
                               and all(summary[name]["fair"]["pass"] for name in maps)}
    summary_path.write_text(json.dumps(summary, indent=1))
    lines = []
    for name in maps:
        s = summary.get(name, {})
        g, m, k, d, f = (s.get(x, {}) for x in ("graph", "match", "skill", "determinism", "fair"))
        p = s.get("packs", {})
        lines.append(f"{name}: graph nodes={g.get('nodes')} edges={g.get('edges')} build_ms={g.get('build_ms')} "
                     f"load_ms={g.get('load_ms')} hash_equal={g.get('hash_equal')} "
                     f"unreachable={g.get('unreachable_count')}/{g.get('targets')} no_reason={len(g.get('no_reason', []))} | "
                     f"match stuck_max_s={m.get('stuck_max_s')} stuck_over_5s={m.get('stuck_over_5s')} classes_missing={m.get('classes_missing')} "
                     f"classes_unreachable={m.get('classes_unreachable')} "
                     f"kills={m.get('kills')} replans={m.get('replans')} path_replans={m.get('path_replans')} "
                     f"cpu us_avg_max={m.get('us_cpu_avg_max')} us_worst={m.get('us_cpu_worst')} "
                     f"(wall us_avg_max={m.get('us_avg_max')} us_worst={m.get('us_worst')}) | skill wins={k.get('wins')}/10 | "
                     f"det differ={d.get('differ')}/{d.get('compared')} | fair unknown={f.get('unknown_actions')} perceived={f.get('perceived_by')} "
                     f"belief fixed={f.get('belief_fixed')} again={f.get('belief_again')} unknown={f.get('belief_unknown_actions')} | "
                     f"packs sought={p.get('pack_sought')} picked={p.get('pack_pickups')} deaths={p.get('deaths')}")
    fr = summary.get("fair_run")
    if fr:
        lines.append(f"fair run: belief case arose on {fr['belief_arose']}/{fr['maps']} maps (needs over half), "
                     f"every map's other checks hold: pass={fr['pass']}")
    (out / "summary.txt").write_text("\n".join(lines) + "\n")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
