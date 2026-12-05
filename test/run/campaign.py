#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Campaign scenes (M6, docs/architecture.md section 10): every map of the
campaign (the 68 the game's level lists name, docs/specs/oracle-fixtures.md
section 14) as a play scene from the whole-campaign pack, on the host and, with
--ares, on ares at 4 MiB (the harness's four slots in parallel).

    test/run/campaign.sh [--ares] [--maps e1m1,cp09] [--split N | --pack FILE]
                         [--ticks N] [--cart-jobs N] [--resume] [--evidence DIR]
                         [--timing [--hash-every N]]

Per map one generated route (BUILD_DIR/routes/<map>.route, written here):
`game blood play input FILE` with the oracle's session settings (`session 4
god give1800 noexit`, docs/specs/oracle-fixtures.md section 14), a start
picture before game tick 1 (`start-shot start`) and one mid-run picture,
one frame per tick (`render every-tick`: the worst frame and its tick are
comparable from run to run, not thinned by the real-time loop).
FILE is the oracle's campaign session (fixtures/input/camp-<map>.txt, 3,000
ticks) when fixtures/manifest/campaign.json lists the map, else a synthetic
300-tick input written here (walk, turn, strafe, fire, use).

Build: one compile per pack (BUILD_DIR/base-<g>, host and cart objects);
the route is padded to one size for every map (ROUTE_PAD = B64_ROUTE_EMBED,
as the shipping ROM), so each scene is one cart relink with the shipping
layout (checked: the resident image must not move) and the host binary is
shared. Each ROM is deleted after its runs.

Verdicts per map, through test/run/scene.py's observables (`pools`, and
`trace` from trace-checks.py): loads, ticks run, host = cart state hash
(first differing tick), host = oracle where the oracle has the session,
worst cart frame (emulated us, tick), pool peaks, and sprites that
vanished (drawn in a frame, then not drawn whole in the next because a
piece of their picture was not resident and no held picture was: must be
0 on the host and the cart; docs/design/tile-cache.md 3). The oracle's hashes
(fixtures/trace/<map>/camp.hashes) are the fixture record hash
(oracle-fixtures.md 8.4), not game_state_hash, so the comparison is a
chain, as in the M2 gate: the game's host harness (`make blood-camp`)
replays the session, compares the port with the oracle's record hashes
(`N of 3001 equal`) and writes the port's game_state_hash per tick; the
engine scene must equal that. A map passes when both links do; the first
failing tick of either is reported. Negative controls through the same path: one map's cart trace
with one hash changed must fail the host = cart compare at that tick; the
first map's scene in a build without the game must fail closed, naming it.

Writes summary.md, summary.json, logs and the contact sheets (per episode:
host start | cart start | oracle start | cart mid) under the evidence
directory: --evidence, else B64_EVIDENCE, else for a whole-campaign run
(all maps, every tick) $B64_WORK/evidence/m6/CampaignScenes and for
any partial run (--maps, --ticks) BUILD_DIR/evidence, so that repro runs
never replace the campaign's summary. Pictures and logs come from game
data: never into the repository.

Env: BUILD_DIR (default $B64_WORK/builds/campaign), TMPDIR,
B64_DATA (data extract), B64_FIXTURES, HOST_TIMEOUT (default 3600: drawn host runs share the CPU),
ARES_TIMEOUT (default 3600), ARES_QUEUE_SECONDS (default 14400: the slots
are shared), CAMPAIGN_PACK_ARGS (more n64_pack options).

--data-set shareware: the shareware's maps (default e1m1..e1m8) from a pack
cooked with `n64_pack --data-set shareware` (B64_DATA is not used). The
oracle recorded the registered maps, so there is no host = oracle link and
no oracle picture: the oracle's session inputs only drive the scenes.
Exit 0 only when every map loads and plays its ticks, host = cart (with
--ares), host = oracle where the oracle has the map, every cart frame is
within the 50 ms limit and both controls fail as they must.

--timing (docs/architecture.md 4.2: the frame target is the whole play loop,
one game tick plus one draw, with state hashing off): the cart route logs
the state hash only at checkpoints, tick 0, every --hash-every ticks
(default 30) and the last (`hash every N`), after the checkpoint tick's
frame, outside the loop (engine/test/trace.c); the host route still hashes
every tick, so host = oracle is unchanged and host = cart compares the
checkpoints (a failure names the first differing checkpoint). Per map the
cart's `play-loops:` line gives the worst loop (tick + draw, and both at
that tick), the loops over 33.3 and 50 ms, the worst tick and the mean; the
map's gate is then the worst loop within 50 ms (without --timing, the worst
draw, as recorded before 2026-12-02).

--cart blood|pp-cp (the two-cart set, tools/cook/carts.py): the cart's maps
(the default of --maps; others refused), cooked with `n64_pack --cart` (or
--pack, that cart's pack). Every map of every run also needs the pack to
have everything the game asked for: no `res-miss:` line, `play-res:
absent_tiles=0` and, with the retail data, `snd-music: ... missing=0` on
the host and the cart (a tile or CD track the cook left off a cart; the
`res miss` column, tiles/music host;cart).
"""
import argparse
import concurrent.futures
import importlib.util
import json
import os
import pathlib
import re
import shlex
import shutil
import signal
import subprocess
import sys
import threading
import time
import types
sys.dont_write_bytecode = True

ROOT = pathlib.Path(__file__).resolve().parents[2]
B64_WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
MAPS = ("e1m1 e1m2 e1m3 e1m4 e1m5 e1m6 e1m7 e1m8 e2m1 e2m2 e2m3 e2m4 e2m5 e2m6 e2m7 e2m8 e2m9 "
        "e3m1 e3m2 e3m3 e3m4 e3m5 e3m6 e3m7 e3m8 e4m1 e4m2 e4m3 e4m4 e4m5 e4m6 e4m7 e4m8 e4m9 "
        "bb1 bb2 bb3 bb4 bb5 bb6 bb7 bb8 e6m1 e6m2 e6m3 e6m4 e6m5 e6m6 e6m7 e6m8 e6m9 dm1 dm2 dm3 "
        "cp01 cp02 cp03 cp04 cp05 cp06 cp07 cp08 cp09 cpsl cpbb01 cpbb02 cpbb03 cpbb04").split()
SHAREWARE_MAPS = MAPS[:8]    # episode 1, the shareware's only maps
EFFECT_ART = "effect=rows:1"  # retail packs: n64_pack --art (tools/cook/artbudget.py)
EPISODES = (("e1", "Episode 1"), ("e2", "Episode 2"), ("e3", "Episode 3"), ("e4", "Episode 4"),
            ("bb", "BloodBath (BB)"), ("e6", "Plasma Pak (E6)"), ("dm", "DM"), ("cpbb", "Cryptic BloodBath"),
            ("cp", "Cryptic Passage"))
FRAME_TARGET_US, FRAME_LIMIT_US = 33333, 50000  # docs/architecture.md 4.2
SESSION = "session 4 god give1800 noexit"
HASH_EVERY = 30  # --timing: the cart's state hash checkpoints (ticks)
SYNTHETIC_TICKS = 300
# count forward strafe turn look jump crouch fire altfire use weapon run
# (oracle-fixtures.md section 4): walk, turn, strafe, fire, use.
SYNTHETIC = [(45, 2048, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0), (1, 2048, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0),
             (30, 0, 0, 1 << 20, 0, 0, 0, 0, 0, 0, 0, 0), (60, 2048, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0),
             (1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0), (30, 0, 2048, 0, 0, 0, 0, 0, 0, 0, 0, 0),
             (30, 0, 0, -(1 << 20), 0, 0, 0, 1, 0, 0, 0, 0), (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0),
             (60, 2048, -1024, 0, 0, 0, 0, 0, 1, 0, 0, 0), (42, 1024, 0, 1 << 19, 0, 0, 0, 1, 0, 0, 0, 0)]
NOGAME = "trace: scene needs the game blood and this build links no game"


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


scene = module("scene", ROOT / "test/run/scene.py")
compare_mod = module("trace_compare", ROOT / "test/run/trace-compare.py")
trace_checks = module("trace_checks", ROOT / "test/run/trace-checks.py")
routec = scene.routec
CHILDREN = set()


class Tracked(subprocess.Popen):
    """scene.command's processes (each in its own session), so that
    stopping the campaign stops their emulators and builds too."""
    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        CHILDREN.add(self)


scene.subprocess = types.SimpleNamespace(**{k: getattr(subprocess, k) for k in dir(subprocess) if not k.startswith("__")})
scene.subprocess.Popen = Tracked


def stop(signum, frame):
    # ares.sh's own TERM trap reaps its emulator and display groups.
    for child in list(CHILDREN):
        if child.poll() is None:
            try:
                os.killpg(child.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
    os._exit(128 + signum)


def episode(name):
    return next(prefix for prefix, _ in EPISODES if name.startswith(prefix))


def compare(a, b, ticks):
    """Both hash lists must hold ticks 0..ticks; returns None or the first
    differing tick (or the first tick one of them lacks)."""
    for tick in range(ticks + 1):
        if tick >= len(a) or tick >= len(b) or a[tick] != b[tick]:
            return tick
    return None


def compare_checkpoints(a, b, ticks, every):
    """a: every tick's hash (0..ticks); b: {tick: hash} at the checkpoints of
    `hash every N`; returns None or the first checkpoint that differs or
    that b lacks (an extra tick in b counts as a difference too)."""
    want = trace_checks.expected_ticks(ticks, every)
    for tick in sorted(set(want) | set(b)):
        if tick not in b or tick not in want or tick >= len(a) or a[tick] != b[tick]:
            return tick
    return None


def hash_lines(text):
    """{tick: hash} of a log's or a trace's `tick N HASH` lines."""
    return {int(t): h for t, h in re.findall(r"^tick (\d+) ([0-9a-f]{16})$", text, re.M)}


class Campaign:
    def __init__(self, ns):
        self.ns = ns
        self.build = pathlib.Path(os.environ.get("BUILD_DIR", B64_WORK / "builds/campaign")).resolve()
        self.fixtures = pathlib.Path(os.environ.get("B64_FIXTURES", routec.FIXTURES))
        self.data = os.environ.get("B64_DATA", str(B64_WORK / "data/blood"))
        self.retail = ns.data_set == "retail"
        self.evidence = ns.evidence
        self.checks = scene.load_checks([ROOT / "test/run/trace-checks.py"])
        self.lock = threading.Lock()
        self.rows = {}
        self.reference = None
        manifest = self.fixtures / "manifest/campaign.json"
        self.manifest = json.loads(manifest.read_text()) if manifest.is_file() else None

    def log(self, text):
        with self.lock:
            print(text, flush=True)

    def session_maps(self):
        """Maps the oracle's campaign manifest has a session for."""
        if not self.manifest:
            return set()
        text = json.dumps(self.manifest)
        return {m for m in MAPS if (self.fixtures / f"input/camp-{m}.txt").is_file()
                and (self.fixtures / f"trace/{m}/camp.hashes").is_file() and f"camp-{m}" in text}

    def oracle_maps(self):
        """Maps whose scenes are compared with the oracle: the sessions'
        maps, with the registered data only."""
        return self.session_maps() if self.retail else set()

    def routes(self, maps):
        """Write the host route of every map and, when the cart runs fewer
        ticks, its cart route (the same scene cut at --cart-ticks); returns
        {map: {"host": (path, meta, data), "cart": (path, meta, data)}}."""
        out = self.build / "routes"
        out.mkdir(parents=True, exist_ok=True)
        synthetic = out / "synthetic-input.txt"
        synthetic.write_text("# synthetic campaign input (test/run/campaign.py): walk, turn, strafe, fire, use\n" +
                             "".join(" ".join(map(str, r)) + "\n" for r in SYNTHETIC))
        oracle, sessions = self.oracle_maps(), self.session_maps()
        routes = {}

        def write(name, suffix, source, ticks, hash_every=None):
            path = out / f"{name}{suffix}.route"
            path.write_text("\n".join([
                "# SPDX-License-Identifier: MIT",
                "# generated by test/run/campaign.py",
                f"scene camp-{name}", "start boot", f"map {name}", f"ticks {ticks}", "seed 0",
                f"game blood play input {source}", SESSION, "render every-tick", "start-shot start",
                f"at {ticks // 2} shot mid"] + ([f"hash every {hash_every}"] if hash_every is not None else []) + [
                "observe pools", "observe trace", ""]))
            meta, data = routec.parse(path)
            meta["oracle"] = name in oracle
            return path, meta, data
        for name in maps:
            if name in sessions:
                source, ticks = f"input/camp-{name}.txt", 3000
            else:
                source, ticks = str(synthetic), SYNTHETIC_TICKS
            ticks = min(ticks, self.ns.ticks) if self.ns.ticks else ticks
            host = write(name, "", source, ticks)
            cart_ticks = ticks if self.ns.full_cart else min(ticks, self.ns.cart_ticks)
            if self.ns.timing:
                cart = write(name, "-cart", source, cart_ticks, self.ns.hash_every)
            else:
                cart = host if cart_ticks == ticks else write(name, "-cart", source, cart_ticks)
            routes[name] = dict(host=host, cart=cart)
        return routes

    def make(self, base, pack, route, target, pad, game="blood", jobs=12):
        log = base.parent / f"{base.name}-{target}.log"
        base.mkdir(parents=True, exist_ok=True)
        scene.command(["make", "--no-print-directory", f"-j{jobs}", f"BUILD_DIR={base}", f"SCENE={route}",
                       f"ROUTE_PAD={pad}", f"B64_GAME={game}", f"B64_PACK={pack}", target], log, timeout=1800)

    def cook(self, group, path):
        data = ["--data", self.data] if self.retail else ["--data-set", self.ns.data_set]
        if self.ns.cart:
            data += ["--cart", self.ns.cart]
        # Effects of two pieces as one (their height halved: docs/design/render.md 10); --art reads the
        # oracle fixtures, which the shareware set does not use.
        art = ["--art", EFFECT_ART] if self.retail else []
        args = ["python3", "-m", "tools.cook.n64_pack", *data, "--maps", ",".join(group), "--game",
                "--tiles", "all", "--sound", "--ui", "--lists", *art] + shlex.split(os.environ.get("CAMPAIGN_PACK_ARGS", "")) + \
               ["-o", path, "--report", path.with_suffix(".json")]
        scene.command(args, path.with_suffix(".log"), timeout=3600)
        size = path.stat().st_size
        self.log(f"campaign: pack {path.name} maps={len(group)} bytes={size}")
        return path

    def harness(self, maps):
        """The game's host harness on the oracle sessions (game/blood's `make
        blood-camp`): per map <map>.txt (port against the oracle's record
        hashes) and <map>.hashes (game_state_hash lines)."""
        if not maps:
            return
        if self.ns.reference:
            self.reference = self.ns.reference.resolve()
        else:
            out = self.build / "blood"
            log = self.build / "blood-camp.log"
            argv = ["make", "--no-print-directory", "-j12", f"BUILD_DIR={out}", "blood-camp"]
            result = subprocess.run(argv, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=7200)
            log.write_bytes(result.stdout)
            self.reference = out / "blood-host/camp"
        missing = [m for m in maps if not (self.reference / f"{m}.txt").is_file()]
        if missing:
            raise RuntimeError(f"the game harness wrote no result for {', '.join(missing)} in {self.reference}")
        self.log(f"campaign: game harness results in {self.reference}")

    def oracle_verdict(self, name, hashes, ticks):
        """`pass`, or `fail@T (...)` for the first failing tick of the chain."""
        text = (self.reference / f"{name}.txt").read_text(errors="replace")
        m = re.search(rf"^{name} camp: (\d+) of (\d+) equal(?:, first difference at tick (\d+): (.*))?$", text, re.M)
        if not m:
            return "fail (no port = oracle line from the game harness)"
        port = None if m[1] == m[2] and int(m[2]) >= ticks + 1 else int(m[3]) if m[3] else int(m[1])
        try:
            engine = compare(hashes, compare_mod.ticks(self.reference / f"{name}.hashes"), ticks)
        except (OSError, ValueError) as error:
            return f"fail (harness hashes: {error})"
        if port is not None and port <= ticks and (engine is None or port <= engine):
            return f"fail@{port} (port = oracle: {(m[4] or '')[:120]})"
        if engine is not None:
            return f"fail@{engine} (engine = game harness)"
        return "pass"

    def resident(self, base):
        return json.loads((base / "size.json").read_text())["resident"]

    # One run of one scene: the scene's observables as scene.py applies them.
    def finished(self, mode, meta, data):
        """--resume: this mode's run of this route finished in BUILD_DIR."""
        out = self.build / "scenes" / mode / meta["scene"]
        log = out / "engine.log"
        last = r"^play-loops: " if self.ns.timing and mode == "ares" else r"^play-worst-counts: "
        return self.ns.resume and (out / "scene.rbc").is_file() and (out / "scene.rbc").read_bytes() == data and \
            log.is_file() and re.search(last, log.read_text(errors="replace"), re.M) is not None

    def run(self, mode, name, meta, data, rom, host_binary, reuse=False):
        out = self.build / "scenes" / mode / meta["scene"]
        out.mkdir(parents=True, exist_ok=True)
        if not reuse:
            for pattern in ("ares-test-*.ppm", "boot.ppm", "boot-*.ppm", "*.ppm", "engine.log", "wall.txt", "trace.txt"):
                for stale in out.glob(pattern):
                    stale.unlink()
            (out / "scene.rbc").write_bytes(data)
        result = dict(error=None, out=out)
        try:
            if reuse:
                shots = sorted(out.glob("boot-[0-9][0-9].ppm" if mode == "host" else "ares-test-*.ppm"))
            elif mode == "host":
                scene.command([host_binary, "--cart", rom, "--route", out / "scene.rbc", "--shot", out / "boot.ppm"],
                              out / "engine.log", timeout=scene.positive_seconds("HOST_TIMEOUT", "3600"))
                shots = sorted(out.glob("boot-[0-9][0-9].ppm"))
            else:
                ares = scene.positive_seconds("ARES_TIMEOUT", "3600")
                queue = scene.positive_seconds("ARES_QUEUE_SECONDS", "14400")
                scene.command([ROOT / "test/run/ares.sh", out, rom, out / "engine.log", str(ares)], out / "runner.log",
                              timeout=queue + ares + 10,
                              env=dict(os.environ, ARES_EXPANSION_PAK="false", ARES_QUEUE_SECONDS=str(int(queue))))
                shots = sorted(out.glob("ares-test-*.ppm"))
            if len(shots) != len(meta["shots"]):
                raise ValueError(f"expected {len(meta['shots'])} pictures, found {len(shots)}")
        except (OSError, ValueError, RuntimeError) as error:
            result["error"] = str(error).splitlines()[0][:300]
            shots = []
        result["log"] = (out / "engine.log").read_text(errors="replace") if (out / "engine.log").is_file() else ""
        if result["error"] is None:
            ctx = dict(meta=meta, scene=meta["scene"], mode=mode, cart=mode == "ares", build=None,
                       executable=rom if mode == "ares" else host_binary, rom=rom, artifacts=out,
                       log=result["log"], shot=None, shots=shots, results={})
            try:
                for check, args in meta["observables"]:
                    self.checks[check](ctx, args)
            except (OSError, ValueError) as error:
                result["error"] = f"{check}: {error}"
        fatal = re.search(r"^b64 fatal: (.*)$", result["log"], re.M)
        if fatal and result["error"] is not None:
            result["error"] = fatal[1][:300]
        if (out / "wall.txt").is_file():
            result["wall_s"] = (out / "wall.txt").read_text().strip()
        self.log(f"campaign: {name} {mode} {'FAIL ' + result['error'] if result['error'] else 'reused' if reuse else 'ran'}")
        return result

    @staticmethod
    def parse_log(text):
        info = {}
        m = re.search(r"^map: (\S+) sectors=(\d+) walls=(\d+) sprites=(\d+) .*$", text, re.M)
        info["loaded"] = bool(m)
        if m:
            info["sectors"], info["walls"], info["sprites"] = int(m[2]), int(m[3]), int(m[4])
        m = re.search(r"^play: ticks=(\d+) frames=(\d+) skipped=(\d+) worst_frame_us=(\d+) at_tick=(\d+) standins=(\d+)", text, re.M)
        if m:
            info.update(ticks=int(m[1]), frames=int(m[2]), worst_us=int(m[4]), worst_tick=int(m[5]), standins=int(m[6]))
        m = re.search(r"^play: ticks=.* held=(\d+) vanished=(\d+) vanished_anim=(\d+)$", text, re.M)
        if m:
            info.update(held=int(m[1]), vanished=int(m[2]), vanished_anim=int(m[3]))
        m = re.search(r"^play-effects: dropped=(\d+) frames=(\d+) most=(\d+) largest_px=(\d+)$", text, re.M)
        if m:
            info["effects"] = f"{m[1]}/{m[2]}/{m[3]}/{m[4]}px"
        # What the pack lacked (a cart's closure, tools/cook/carts.py): tiles, CD tracks.
        m = re.search(r"^play-res: absent_tiles=(\d+)$", text, re.M)
        music = re.search(r"^snd-music: .* missing=(\d+) ", text, re.M)
        info["res_miss"] = (int(m[1]) if m else None, int(music[1]) if music else None,
                            len(re.findall(r"^res-miss: ", text, re.M)))
        m = re.search(r"^play-worst: (.*)$", text, re.M)
        if m:
            info["worst_split"] = dict((k, int(v)) for k, v in re.findall(r"(\w+)=(\d+)", m[1]))
        m = re.search(r"^play-worst-counts: (.*)$", text, re.M)
        if m:
            info["worst_counts"] = dict((k, int(v)) for k, v in re.findall(r"(\w+)=(\d+)", m[1]))
        # The play loops (docs/architecture.md 4.2): engine/test/play.h b64_play_loops.
        m = re.search(r"^play-loops: (.*)$", text, re.M)
        if m:
            info["loops"] = dict((k, int(v)) for k, v in re.findall(r"(\w+)=(\d+)(?=\s|$)", m[1]))
            info["loops"]["batches"] = re.search(r"batches=([\d,]+)", m[1])[1]
        m = re.search(r"^play: start view=(-?\d+),(-?\d+),(-?\d+) ang_q16=(-?\d+) horiz_q16=(-?\d+) sect=(-?\d+) "
                      r"frames=(\d+) standins=(\d+)", text, re.M)
        if m:
            info["start"] = [int(m[i]) for i in range(1, 7)]
            info["start_frames"], info["start_standins"] = int(m[7]), int(m[8])
        ticks = re.findall(r"^tick (\d+) ([0-9a-f]{16})$", text, re.M)
        info["hashes"] = [h for t, h in ticks] if [int(t) for t, _ in ticks] == list(range(len(ticks))) else []
        info["hash_ticks"] = {int(t): h for t, h in ticks}
        info["ran_ticks"] = len(ticks) - 1 if ticks else 0
        m = re.search(r"^play: ticks=(\d+) ", text, re.M)
        if m and not info["hashes"] and ticks:
            info["ran_ticks"] = int(m[1])  # checkpoint hashes (--timing): the play line's ticks
        peaks = {}
        for m in re.finditer(r"^pool: (\w+) base=[0-9a-f]+ size=(\d+) used=\d+ peak=(\d+)", text, re.M):
            peaks[m[1]] = (int(m[3]), int(m[2]))
        info["peaks"] = peaks
        # The map's code frames: in use after its start (the game's closure
        # loaded) and the most in use from its load through the run's end
        # (map_peak of the end's `code: frames`, at least the start's peak),
        # and the front end's need on top (pause=, docs/design/codefit.md).
        m = re.findall(r"^code: map \S+ start used=(\d+) peak=(\d+) of (\d+) pause=(\d+)$", text, re.M)
        if m:
            used, peak, count, pause = (int(x) for x in m[-1])
            end = re.findall(r"^code: frames used=\d+ free=\d+ .* map_peak=(\d+)$", text, re.M)
            info["code_frames"] = f"{used}+{pause}/{max([peak] + [int(x) for x in end[-1:]])} of {count}"
        m = re.search(r"^masks: queries=(\d+) misses=(\d+) read_bytes=(\d+)", text, re.M)
        if m:
            info["masks"] = f"{m[1]}/{m[2]}/{m[3]}"
        exits = re.findall(r"^trace: (?:normal|secret) exit to map (\S+)", text, re.M)
        if exits:
            info["exits"] = exits
        return info

    def oracle_pose(self, name):
        path = self.fixtures / "pic/campaign/poses.txt"
        if not path.is_file():
            return None
        columns = None
        for line in path.read_text(encoding="ascii").splitlines():
            if not line.strip() or line.startswith("#"):
                continue
            words = line.split(" ")
            if columns is None:
                columns = words
                continue
            row = dict(zip(columns, words))
            if row.get("file") == f"{name}-start-320x200.png":
                return [int(row[k]) for k in ("x", "y", "z", "ang_q16", "horiz_q16", "sect")]
        return None

    def verdict(self, name, meta, cart_meta, host, cart):
        row = dict(map=name, episode=episode(name), ticks=int(meta["ticks"]), cart_ticks_planned=int(cart_meta["ticks"]),
                   oracle_input=meta["oracle"])
        h = self.parse_log(host["log"]) if host else {}
        c = self.parse_log(cart["log"]) if cart else {}
        row["load"] = "Y" if h.get("loaded") and (cart is None or c.get("loaded")) else "N"
        row["host_error"] = host["error"] if host else "not run"
        row["cart_error"] = cart["error"] if cart else None
        row["host_ticks"], row["cart_ticks"] = h.get("ran_ticks", 0), c.get("ran_ticks", 0) if cart else None
        row["host_cart"] = "n/a"
        if cart is not None:
            if self.ns.timing:
                first = compare_checkpoints(h.get("hashes", []), c.get("hash_ticks", {}), row["cart_ticks_planned"],
                                            self.ns.hash_every)
            else:
                first = compare(h.get("hashes", []), c.get("hashes", []), row["cart_ticks_planned"])
            row["host_cart"] = "pass" if first is None else f"fail@{first}"
            if first is not None and "harness fault" in (cart["error"] or ""):
                row["host_cart"] = f"harness fault@{first}"
        row["oracle"] = "none"
        if meta["oracle"]:
            row["oracle"] = self.oracle_verdict(name, h.get("hashes", []), row["ticks"])
        src = c if cart is not None else {}
        row["worst_us"], row["worst_tick"] = src.get("worst_us"), src.get("worst_tick")
        # The play loop (tick + draw; docs/architecture.md 4.2), from the cart's play-loops line.
        row["loops"] = src.get("loops")
        row["frames"], row["standins"] = src.get("frames"), src.get("standins")
        # vanished sprites: host/cart (None: not run or no count in the log)
        row["vanished_host"], row["vanished_cart"] = h.get("vanished"), c.get("vanished") if cart is not None else None
        row["held_host"], row["held_cart"] = h.get("held"), c.get("held") if cart is not None else None
        # effect sprites the renderer's detail rule left out (docs/design/render.md 10): dropped/frames/most/largest
        row["effects_host"], row["effects_cart"] = h.get("effects"), c.get("effects") if cart is not None else None
        row["res_miss_host"], row["res_miss_cart"] = h.get("res_miss"), c.get("res_miss") if cart is not None else None
        row["worst_split"], row["worst_counts"] = src.get("worst_split"), src.get("worst_counts")
        row["peaks_host"] = {k: v[0] for k, v in h.get("peaks", {}).items()}
        row["peaks_cart"] = {k: v[0] for k, v in c.get("peaks", {}).items()}
        row["pool_sizes"] = {k: v[1] for k, v in (c or h).get("peaks", {}).items()}
        row["code_frames"] = (c or h).get("code_frames")
        row["masks"] = (c or h).get("masks")
        row["exits"] = h.get("exits", [])
        row["start_host"], row["start_cart"] = h.get("start"), c.get("start")
        row["start_standins_cart"] = c.get("start_standins")
        pose = self.oracle_pose(name) if self.retail else None
        row["start_oracle"] = pose
        row["start_pose"] = "none" if pose is None or not h.get("start") else ("equal" if pose == h["start"] else "differs")
        ok = row["load"] == "Y" and row["host_error"] is None and (cart is None or row["cart_error"] is None)
        ok = ok and row["host_cart"] in ("pass", "n/a") and row["oracle"] in ("pass", "none")
        if self.ns.timing:
            ok = ok and (cart is None or (row["loops"] is not None and row["loops"]["worst_us"] <= FRAME_LIMIT_US))
        else:
            ok = ok and (cart is None or (row["worst_us"] is not None and row["worst_us"] <= FRAME_LIMIT_US))
        ok = ok and row["vanished_host"] == 0 and (cart is None or row["vanished_cart"] == 0)
        ok = ok and self.res_ok(row["res_miss_host"]) and (cart is None or self.res_ok(row["res_miss_cart"]))
        row["status"] = "PASS" if ok else "FAIL"
        return row

    def res_ok(self, miss):
        """Nothing the game asked for was missing from the pack: (absent tiles,
        missing CD tracks, res-miss lines); the shareware has no music."""
        return miss is not None and miss[0] == 0 and miss[2] == 0 and (not self.retail or miss[1] == 0)

    def pipeline(self, routes, groups, pad):
        ares = self.ns.ares
        host_pool = concurrent.futures.ThreadPoolExecutor(max_workers=self.ns.host_jobs)
        cart_pool = concurrent.futures.ThreadPoolExecutor(max_workers=self.ns.cart_jobs) if ares else None
        roms = self.build / "roms"
        roms.mkdir(parents=True, exist_ok=True)
        live = threading.BoundedSemaphore(8)  # ROMs on disk at once (about 64 MB each)
        pending = []

        def finish(name, meta, cart_meta, rom, host_future, cart_future, built):
            host = host_future.result()
            cart = cart_future.result() if cart_future else None
            if built:
                rom.unlink(missing_ok=True)
                live.release()
            row = self.verdict(name, meta, cart_meta, host, cart)
            with self.lock:
                self.rows[name] = row
            lp = row.get("loops") or {}
            loop = f" loop={lp['worst_us']}us@{lp['worst_at']} over33={lp['over_target']} over50={lp['over_limit']}" if lp else ""
            self.log(f"campaign: {name} {row['status']} load={row['load']} host=cart {row['host_cart']} "
                     f"oracle {row['oracle']} worst={row['worst_us']}us@{row['worst_tick']}{loop} "
                     f"vanished={row.get('vanished_host')}/{row.get('vanished_cart')} held={row.get('held_host')}/{row.get('held_cart')} "
                     f"res_miss={row.get('res_miss_host')}/{row.get('res_miss_cart')} code={row.get('code_frames')}")

        finisher = concurrent.futures.ThreadPoolExecutor(max_workers=8)
        for index, (pack, group) in enumerate(groups):
            base = self.build / f"base-{index}"
            first = routes[group[0]]["cart"][0]
            self.make(base, pack, first, "host", pad)
            resident = self.resident(base)
            host_binary = base / "host/b64-host"
            self.log(f"campaign: base {base.name} resident={resident} pad={pad}")
            for name in group:
                _, meta, data = routes[name]["host"]
                path, cart_meta, cart_data = routes[name]["cart"]
                reuse_host = self.finished("host", meta, data)
                reuse_cart = bool(cart_pool) and self.finished("ares", cart_meta, cart_data)
                rom = roms / f"{name}.z64"
                if reuse_host and (reuse_cart or not cart_pool):
                    hf = host_pool.submit(self.run, "host", name, meta, data, rom, host_binary, True)
                    cf = cart_pool.submit(self.run, "ares", name, cart_meta, cart_data, rom, host_binary, True) if cart_pool else None
                    pending.append(finisher.submit(finish, name, meta, cart_meta, rom, hf, cf, False))
                    continue
                live.acquire()
                try:
                    self.make(base, pack, path, "rom", pad)
                    if self.resident(base) != resident:
                        raise RuntimeError(f"{name}: the resident image moved ({self.resident(base)} != {resident}): "
                                           "the shared host layout no longer matches")
                    rom.unlink(missing_ok=True)
                    os.link(base / "build64.z64", rom)
                except (OSError, RuntimeError) as error:
                    live.release()
                    self.rows[name] = dict(map=name, episode=episode(name), status="FAIL", load="N",
                                           host_error=f"build: {str(error).splitlines()[0][:300]}", ticks=int(meta["ticks"]))
                    self.log(f"campaign: {name} build FAIL {error}")
                    continue
                hf = host_pool.submit(self.run, "host", name, meta, data, rom, host_binary, reuse_host)
                cf = cart_pool.submit(self.run, "ares", name, cart_meta, cart_data, rom, host_binary, reuse_cart) if cart_pool else None
                pending.append(finisher.submit(finish, name, meta, cart_meta, rom, hf, cf, True))
        for future in pending:
            future.result()
        for pool in (host_pool, cart_pool, finisher):
            if pool:
                pool.shutdown()

    def controls(self, routes, groups, pad):
        """Both must fail, through the same path as the scenes."""
        results = []
        # 1: a cart trace with one hash changed fails the host = cart compare at that tick.
        mode = "ares" if self.ns.ares else "host"
        done = [n for n in routes if self.rows.get(n, {}).get("host_cart" if self.ns.ares else "oracle") == "pass"] or \
               [n for n in routes if self.rows.get(n, {}).get("host_error") is None and n in self.rows]
        if done:
            name = done[0]
            meta = routes[name]["cart" if self.ns.ares else "host"][1]
            host_trace = (self.build / "scenes/host" / meta["scene"] / "trace.txt").read_text()
            other = (self.build / "scenes" / mode / meta["scene"] / "trace.txt").read_text()
            lines = other.splitlines()
            index = len(lines) // 2
            tick = int(lines[index].split()[1])
            last = lines[index][-1]
            lines[index] = lines[index][:-1] + ("0" if last != "0" else "1")
            perturbed = self.build / "controls/perturbed-trace.txt"
            perturbed.parent.mkdir(parents=True, exist_ok=True)
            perturbed.write_text("\n".join(lines) + "\n")
            host_hashes = compare_mod.ticks(self.build / "scenes/host" / meta["scene"] / "trace.txt")
            if self.ns.timing and mode == "ares":
                first = compare_checkpoints(host_hashes, hash_lines(perturbed.read_text()), int(meta["ticks"]),
                                            self.ns.hash_every)
            else:
                first = compare(host_hashes, compare_mod.ticks(perturbed), int(meta["ticks"]))
            ok = first == tick and host_trace != perturbed.read_text()
            results.append(dict(control=f"{name}: {mode} trace with tick {tick} changed", expected=f"fail@{tick}",
                                observed="pass" if first is None else f"fail@{first}", ok=ok))
        else:
            results.append(dict(control="perturbed trace", expected="fail", observed="no map ran", ok=False))
        # 2: the first map's scene in a build without the game fails closed, naming the game.
        pack, group = groups[0]
        # The cart route: the build embeds it, and the pad fits the cart routes.
        path, meta, data = routes[group[0]]["cart"]
        base = self.build / "nogame"
        try:
            self.make(base, pack, path, "host", pad, game="")
            result = self.run("host", group[0], dict(meta, scene=meta["scene"] + "-nogame"), data,
                              base / "build64.z64", base / "host/b64-host")
            observed = result["error"] or "ran"
            ok = result["error"] is not None and NOGAME in result["log"]
        except (OSError, RuntimeError) as error:
            observed, ok = f"build failed: {str(error).splitlines()[0]}", False
        results.append(dict(control=f"{group[0]}: scene in a build without the game", expected=NOGAME,
                            observed=observed, ok=ok))
        # 3 (--cart): the first map from the cart's closure less the weapons' tiles (n64_pack --break
        # absent-weapons) must fail the resource-miss verdict.
        if self.ns.cart:
            path, meta, data = routes[group[0]]["cart"]
            base = self.build / "absent"
            try:
                broken = self.build / "controls/absent-weapons.pack"
                broken.parent.mkdir(parents=True, exist_ok=True)
                scene.command(["python3", "-m", "tools.cook.n64_pack", "--data", self.data, "--cart", self.ns.cart,
                               "--maps", group[0], "--game", "--tiles", "all", "--sound", "--ui", "--art", EFFECT_ART,
                               "--break", "absent-weapons", "-o", broken], broken.with_suffix(".log"), timeout=3600)
                self.make(base, broken, path, "host", pad)
                result = self.run("host", group[0], dict(meta, scene=meta["scene"] + "-absent"), data,
                                  base / "build64.z64", base / "host/b64-host")
                miss = self.parse_log(result["log"]).get("res_miss")
                observed = f"res miss {miss}"
                ok = not self.res_ok(miss) and miss is not None and miss[2] > 0
            except (OSError, RuntimeError) as error:
                observed, ok = f"failed: {str(error).splitlines()[0]}", False
            results.append(dict(control=f"{group[0]}: the cart's pack without the weapons' tiles",
                                expected="res-miss lines, absent tiles", observed=observed, ok=ok))
        for r in results:
            self.log(f"campaign: control {'OK' if r['ok'] else 'BROKEN'}: {r['control']}: expected {r['expected']}, "
                     f"observed {r['observed']}")
        return results

    def sheets(self, routes):
        from PIL import Image, ImageDraw
        W, H, LABEL = 320, 240, 14
        out = self.evidence / "sheets"
        out.mkdir(parents=True, exist_ok=True)
        made = []
        for prefix, title in EPISODES:
            names = [n for n in routes if episode(n) == prefix]
            if not names:
                continue
            sheet = Image.new("RGB", (4 * (W + 4) + 4, 18 + len(names) * (H + LABEL + 6)), (24, 24, 24))
            draw = ImageDraw.Draw(sheet)
            draw.text((4, 3), f"{title}: host start | cart start (ares, 4 MiB) | oracle start | cart mid", fill=(240, 240, 240))
            for i, name in enumerate(names):
                meta, cart_meta = routes[name]["host"][1], routes[name]["cart"][1]
                y = 18 + i * (H + LABEL + 6)
                row = self.rows.get(name, {})

                def picture(mode, index):
                    d = self.build / "scenes" / mode / meta["scene"]
                    files = sorted(d.glob("boot-[0-9][0-9].ppm" if mode == "host" else "ares-test-*.ppm"))
                    return Image.open(files[index]).convert("RGB") if index < len(files) else None
                oracle = self.fixtures / f"pic/campaign/{name}-start-320x200.png"
                oracle = oracle if self.retail and oracle.is_file() else None
                columns = [("host start", picture("host", 0)), ("cart start", picture("ares", 0)),
                           ("oracle start", Image.open(oracle).convert("RGB").resize((W, H), Image.NEAREST) if oracle else None),
                           (f"cart mid t{int(cart_meta['ticks']) // 2}", picture("ares", 1))]
                for column, (label, image) in enumerate(columns):
                    x = 4 + column * (W + 4)
                    text = f"{name} {label}"
                    if column == 1 and row.get("worst_us") is not None:
                        text += f"  worst {row['worst_us'] / 1000:.1f} ms"
                    if column == 1 and row.get("start_standins_cart"):
                        text += f"  standins {row['start_standins_cart']}"
                    draw.text((x + 2, y), text, fill=(230, 230, 230))
                    if image is None:
                        draw.rectangle((x, y + LABEL, x + W - 1, y + LABEL + H - 1), fill=(64, 64, 64))
                    else:
                        sheet.paste(image.resize((W, H)) if image.size != (W, H) else image, (x, y + LABEL))
            path = out / f"{prefix}.png"
            sheet.save(path)
            made.append(str(path))
        return made

    def summary(self, routes, controls, sheets, started):
        rows = [self.rows.get(n, dict(map=n, status="FAIL", load="N", host_error="not run")) for n in routes]
        ares = self.ns.ares
        count = lambda f: sum(1 for r in rows if f(r))
        loop_us = lambda r: (r.get("loops") or {}).get("worst_us", 1 << 30)
        lines = ["# Campaign scenes", "",
                 f"Command: `{' '.join(shlex.quote(a) for a in sys.argv)}`; BUILD_DIR `{self.build}`; "
                 f"{time.strftime('%Y-%m-%d %H:%M')}, {time.time() - started:.0f} s.", "",
                 f"- maps: {len(rows)}; PASS {count(lambda r: r['status'] == 'PASS')}",
                 f"- loads: {count(lambda r: r.get('load') == 'Y')}/{len(rows)}",
                 f"- host = cart: {count(lambda r: r.get('host_cart') == 'pass')}/{len(rows)}" if ares else "- host = cart: not run (no --ares)",
                 f"- host = oracle: {count(lambda r: r.get('oracle') == 'pass')}/{count(lambda r: r.get('oracle_input'))} "
                 f"(maps without an oracle session: {', '.join(r['map'] for r in rows if not r.get('oracle_input')) or 'none'})",
                 f"- cart frame within {FRAME_TARGET_US / 1000:.1f} ms: {count(lambda r: (r.get('worst_us') or 1 << 30) <= FRAME_TARGET_US)}, "
                 f"within {FRAME_LIMIT_US / 1000:.0f} ms: {count(lambda r: (r.get('worst_us') or 1 << 30) <= FRAME_LIMIT_US)}" if ares else "",
                 f"- cart play loop (tick + draw, docs/architecture.md 4.2) within {FRAME_TARGET_US / 1000:.1f} ms: "
                 f"{count(lambda r: loop_us(r) <= FRAME_TARGET_US)}, within {FRAME_LIMIT_US / 1000:.0f} ms: "
                 f"{count(lambda r: loop_us(r) <= FRAME_LIMIT_US)}"
                 + (f" (timing mode: cart state hash at tick 0, every {self.ns.hash_every} ticks and the last, after the frame)"
                    if self.ns.timing else " (state hash every tick, after the frame)") if ares else "",
                 "", "Worst frame split (ms): build = flood + collect + sort + submit; submit = surface + bind + geometry; "
                 "poly and material are the GPU back end's shares; tri = triangles, up = texture uploads, spr = sprites "
                 "drawn, dropped = effect sprites the detail rule left out. Loop = one game tick (entry of game_tick to the "
                 "start of the frame, less state hashing) + its draw; worst loop ms @tick (tick + draw at that tick); "
                 "loops over 33.3 / 50 ms; worst tick ms @tick; mean loop ms; loads = loops with a map load (not timed).", "",
                 "| map | status | load | ticks host/cart | host = cart | oracle | worst cart frame ms @tick | worst loop ms @tick (tick + draw) "
                 "| loops >33.3 / >50 ms | worst tick ms @tick | mean loop ms | loads | worst split | "
                 "frames | standins | vanished host/cart | held host/cart | effects dropped/frames/most/largest host; cart | start pose | map peak | state peak | render peak | tiles peak | code frames start+pause/peak | masks q/miss/bytes | res miss tiles/music/lines host; cart | error |",
                 "|" + "|".join(["---"] * 8 + ["---:", "---", "---:", "---:"] + ["---"] * 7 + ["---:"] * 5 + ["---"] * 3) + "|"]
        res = lambda m: "/".join("-" if v is None else str(v) for v in m) if m else "-"
        for r in rows:
            peaks = r.get("peaks_cart") or r.get("peaks_host") or {}
            worst = f"{r['worst_us'] / 1000:.1f} @{r['worst_tick']}" if r.get("worst_us") is not None else "-"
            lp = r.get("loops")
            if lp:
                loop = (f"{lp['worst_us'] / 1000:.1f} @{lp['worst_at']} ({lp['worst_tick_us'] / 1000:.1f} + "
                        f"{lp['worst_draw_us'] / 1000:.1f})")
                loop += f" | {lp['over_target']} / {lp['over_limit']} | {lp['tick_worst_us'] / 1000:.1f} @{lp['tick_worst_at']} " \
                        f"| {lp['mean_us'] / 1000:.1f} | {lp['loads']}"
            else:
                loop = "- | - | - | - | -"
            s, n = r.get("worst_split") or {}, r.get("worst_counts") or {}
            ms = lambda k: f"{s.get(k, 0) / 1000:.1f}"
            split = (f"build {ms('build_us')} = {ms('flood_us')}+{ms('collect_us')}+{ms('sort_us')}+{ms('submit_us')} "
                     f"({ms('surface_us')}/{ms('bind_us')}/{ms('geometry_us')}) poly {ms('poly_us')} mat {ms('material_us')} "
                     f"tri {n.get('triangles', '-')} up {n.get('uploads', '-')} spr {n.get('sprites', '-')} "
                     f"dropped {n.get('dropped', '-')}") if s else "-"
            error = r.get("host_error") or r.get("cart_error") or ""
            if r.get("host_error") and r.get("cart_error"):
                error = f"host: {r['host_error']}; cart: {r['cart_error']}"
            elif r.get("cart_error"):
                error = f"cart: {r['cart_error']}"
            lines.append(f"| {r['map']} | {r['status']} | {r.get('load', 'N')} | {r.get('host_ticks', 0)}/{r.get('cart_ticks') if r.get('cart_ticks') is not None else '-'} "
                         f"| {r.get('host_cart', '-')} | {r.get('oracle', '-')} | {worst} | {loop} | {split} | {r.get('frames', '-')} | {r.get('standins', '-')} "
                         f"| {r.get('vanished_host', '-')}/{r.get('vanished_cart') if r.get('vanished_cart') is not None else '-'} "
                         f"| {r.get('held_host', '-')}/{r.get('held_cart') if r.get('held_cart') is not None else '-'} "
                         f"| {r.get('effects_host') or '-'}; {r.get('effects_cart') or '-'} "
                         f"| {r.get('start_pose', '-')} | {peaks.get('map', '-')} | {peaks.get('state', '-')} | {peaks.get('render', '-')} "
                         f"| {peaks.get('tiles', '-')} | {r.get('code_frames', '-')} | {r.get('masks', '-')} "
                         f"| {res(r.get('res_miss_host'))}; {res(r.get('res_miss_cart'))} | {error.replace('|', '/')} |")
        lines += ["", "Pool sizes: " + ", ".join(f"{k} {v}" for k, v in (next((r['pool_sizes'] for r in rows if r.get('pool_sizes')), {})).items()),
                  "", "## Negative controls", ""]
        lines += [f"- {'OK' if c['ok'] else 'BROKEN'}: {c['control']}: expected `{c['expected']}`, observed `{c['observed']}`" for c in controls]
        lines += ["", "## Sheets", ""] + [f"- {s}" for s in sheets]
        self.evidence.mkdir(parents=True, exist_ok=True)
        (self.evidence / "summary.md").write_text("\n".join(l for l in lines if l is not None) + "\n")
        (self.evidence / "summary.json").write_text(json.dumps(dict(rows=rows, controls=controls, sheets=sheets), indent=1))
        logs = self.evidence / "logs"
        logs.mkdir(exist_ok=True)
        for name in routes:
            for mode in ("host", "ares"):
                d = self.build / "scenes" / mode / f"camp-{name}"
                if (d / "engine.log").is_file():
                    shutil.copyfile(d / "engine.log", logs / f"{name}-{mode}.log")
        ok = all(r["status"] == "PASS" for r in rows) and all(c["ok"] for c in controls)
        return ok


def main():
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ares", action="store_true", help="also run every scene on ares at 4 MiB")
    ap.add_argument("--data-set", choices=("retail", "shareware"), default="retail")
    ap.add_argument("--cart", choices=("blood", "pp-cp"),
                    help="one cart of the two-cart set (tools/cook/carts.py): its maps, its pack")
    ap.add_argument("--maps", help="comma-separated subset (default: all 68; shareware: e1m1..e1m8)")
    group = ap.add_mutually_exclusive_group()
    group.add_argument("--split", type=int, default=1, help="cook N packs of consecutive maps (a whole-campaign pack over the cart)")
    group.add_argument("--pack", type=pathlib.Path, help="a cooked pack holding every selected map")
    ap.add_argument("--ticks", type=int, help="at most this many ticks per scene (quick runs)")
    cart = ap.add_mutually_exclusive_group()
    cart.add_argument("--cart-ticks", type=int, default=600,
                      help="the cart runs the first N ticks of each scene (default 600; host = cart over them)")
    cart.add_argument("--full-cart", action="store_true", help="the cart runs every tick of every scene (the M6 run)")
    ap.add_argument("--timing", action="store_true",
                    help="the play loop's timing run: the cart hashes the state only at checkpoints, after their frames")
    ap.add_argument("--hash-every", type=int, default=HASH_EVERY,
                    help=f"--timing: the cart's state hash every N ticks (0: tick 0 and the last only; default {HASH_EVERY})")
    ap.add_argument("--host-jobs", type=int, default=4)
    ap.add_argument("--cart-jobs", type=int, default=4, choices=range(1, 5),
                    help="ares runs at once (1..4; the four slots are shared with other agents)")
    ap.add_argument("--resume", action="store_true",
                    help="keep a run of BUILD_DIR that finished with the same compiled route (same tree and pack only)")
    ap.add_argument("--reference", type=pathlib.Path,
                    help="results of an earlier `make blood-camp` (its blood-host/camp directory) instead of running it")
    ap.add_argument("--evidence", type=pathlib.Path)
    ns = ap.parse_args()
    default = MAPS if ns.data_set == "retail" else SHAREWARE_MAPS
    if ns.cart:
        if ns.data_set != "retail":
            ap.error("--cart: the two-cart set is of the retail data")
        sys.path.insert(0, str(ROOT))
        from tools.cook import carts
        from tools.cook.blood.source import Extract
        mine = set(carts.maps(Extract(os.environ.get("B64_DATA", str(B64_WORK / "data/blood"))),
                              carts.CARTS[ns.cart]))
        default = [m for m in MAPS if m in mine]
        if len(default) != len(mine):
            ap.error(f"--cart {ns.cart}: maps outside the campaign list: {sorted(mine - set(default))}")
    maps = default if not ns.maps else ns.maps.split(",")
    if ns.evidence is None:
        whole = not ns.maps and not ns.ticks and not ns.cart
        ns.evidence = pathlib.Path(os.environ.get("B64_EVIDENCE") or (
            B64_WORK / "evidence/m6/CampaignScenes" if whole and ns.data_set == "retail" else
            pathlib.Path(os.environ.get("BUILD_DIR", B64_WORK / "builds/campaign")) / "evidence"))
    unknown = [m for m in maps if m not in default]
    if unknown or not maps or ns.split < 1 or (ns.ticks is not None and ns.ticks < 2) or ns.cart_ticks < 2 or ns.hash_every < 0:
        ap.error(f"maps from {' '.join(MAPS)}; --split >= 1; --ticks and --cart-ticks >= 2; --hash-every >= 0 "
                 f"(unknown: {unknown})")
    started = time.time()
    c = Campaign(ns)
    routes = c.routes(maps)
    # Only the cart ROM embeds a route (the host reads its route file), at
    # most B64_ROUTE_EMBED bytes of it (routec: a longer game scene embeds
    # its head and the cart reads the rest from the ROM): the shipping ROM's
    # pad, so every scene links to the shipping layout.
    pad = routec.ROUTE_EMBED
    if ns.pack:
        groups = [(ns.pack.resolve(), list(maps))]
    else:
        size = -(-len(maps) // ns.split)
        chunks = [list(maps[i:i + size]) for i in range(0, len(maps), size)]
        groups = [(c.cook(chunk, c.build / "packs" / f"campaign-{i}of{len(chunks)}.pack"), chunk) for i, chunk in enumerate(chunks)]
    c.log(f"campaign: {len(maps)} maps, {len(c.oracle_maps() & set(maps))} with oracle sessions, "
          f"{len(groups)} pack(s), route pad {pad}")
    c.harness(sorted(c.oracle_maps() & set(maps)))
    c.pipeline(routes, groups, pad)
    controls = c.controls(routes, groups, pad)
    sheets = c.sheets(routes)
    ok = c.summary(routes, controls, sheets, started)
    print(f"campaign {'PASS' if ok else 'FAIL'}: {c.evidence / 'summary.md'}")
    return 0 if ok else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        sys.exit(f"campaign FAIL: {error}")
