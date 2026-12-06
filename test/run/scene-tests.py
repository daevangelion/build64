# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054.
"""Observable selection, external-check plugins and launcher deadlines of
test/run/scene.py, without cart builds."""
import contextlib
import io
import importlib.util
import os
import pathlib
import subprocess
import sys
import tempfile
from unittest import mock
sys.dont_write_bytecode = True
ROOT = pathlib.Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("scene", ROOT / "test/run/scene.py")
scene = importlib.util.module_from_spec(spec)
spec.loader.exec_module(scene)


def rejected(call, reason):
    try:
        call()
    except ValueError as error:
        if reason in str(error):
            return
        raise
    raise AssertionError("observable control escaped: " + reason)


with tempfile.TemporaryDirectory(prefix="scene-tests-", dir=os.environ["TMPDIR"]) as temporary:
    root = pathlib.Path(temporary)
    route = root / "synthetic.route"
    route.write_text("scene synthetic\nstart boot\nticks 8\nseed 1\nobserve missing-check\n")
    result = subprocess.run([sys.executable, ROOT / "test/run/scene.py", "--host", route], capture_output=True, text=True, env=dict(os.environ, BUILD_DIR=str(root / "unused-build")))
    if result.returncode != 1 or "unknown observable: missing-check" not in result.stderr or (root / "unused-build").exists():
        raise AssertionError(f"unknown observable did not fail before build: {result}")
    plugin = root / "checks.py"
    plugin.write_text("def check(ctx, args):\n    if args != ['expected'] or ctx['log'] != 'production log':\n        raise ValueError('custom observable mismatch')\nCHECKS = {'custom': check}\n")
    checks = scene.load_checks([plugin])
    meta = {"observables": [("custom", ["expected"])]}
    scene.validate_observables(meta, checks)
    checks["custom"]({"log": "production log"}, ["expected"])
    rejected(lambda: checks["custom"]({"log": "wrong log"}, ["expected"]), "custom observable mismatch")
    rejected(lambda: scene.load_checks([plugin, plugin]), "duplicate observable")
    rejected(lambda: scene.validate_observables({"observables": [("state", [])]}, checks), "requires expect-state")
    rejected(lambda: scene.validate_observables({"observables": [("pools", ["extra"])]}, checks), "requires 0 operands")
    rejected(lambda: scene.validate_observables({"map": "e1m1", "expect-shot": "0"*64, "observables": [("boot-card", [])]}, checks), "requires a scene without a map")
    route.write_text("scene synthetic\nstart boot\nticks 8\nseed 1\nobserve log 'production log'\n")
    meta, _ = scene.routec.parse(route)
    scene.validate_observables(meta, checks)
    checks["log"]({"log": "production log"}, meta["observables"][0][1])
    rejected(lambda: checks["log"]({"log": "wrong"}, ["production log"]), "missing log observable")
    # A play scene's pictures: two declared shots, one picture produced, fails; two pass and are named.
    trace_checks = scene.load_checks([ROOT / "test/run/trace-checks.py"])
    pictures = [root / "boot-00.ppm", root / "boot-01.ppm"]
    for i, picture in enumerate(pictures):
        picture.write_bytes(bytes([i]))
    play = {"meta": {"game": "test", "ticks": "1", "shots": ["door", "gun"]}, "artifacts": root, "results": {},
            "log": "tick 0 0000000000000000\ntick 1 0000000000000001\n"}
    rejected(lambda: trace_checks["trace"](dict(play, shots=pictures[:1]), []), "1 pictures for 2 shots")
    trace_checks["trace"](dict(play, shots=pictures), [])
    assert (root / "gun.ppm").read_bytes() == b"\x01"
    # A tick line torn by an interrupt handler's log write (smoke a7700a2, e2m4 tick 94) is a
    # harness fault; a tick line simply missing is reported as before.
    torn = dict(play, shots=pictures, log="tick 0 0000000000000000\n\0\0\0ARNI0000000000000001\n")
    rejected(lambda: trace_checks["trace"](torn, []), "trace: harness fault: 1 torn log line(s), first at line 2")
    missing = dict(play, shots=pictures, log="tick 0 0000000000000000\n")
    rejected(lambda: trace_checks["trace"](missing, []), "trace: 1 tick lines, expected ticks 0..1 in order")
    # `hash every N` (campaign.py --timing): tick 0, the multiples of N and the last; an extra tick fails.
    sparse = dict(play, shots=pictures, meta=dict(play["meta"], ticks="70", hash_every=30),
                  log="".join(f"tick {t} {t:016x}\n" for t in (0, 30, 60, 70)))
    trace_checks["trace"](sparse, [])
    rejected(lambda: trace_checks["trace"](dict(sparse, log=sparse["log"] + "tick 71 0000000000000047\n"), []),
             "expected ticks 0, 30, 60, 70 (hash every 30) in order")
    # Pool report controls: each table the build boots with (B64_GAME: pools.def; pools-sw.def with the
    # Expansion Pak, pools-sw-stock.def without it), on the cart below 0x80400000; a PAK row
    # (include/b64/mem.h B64_PAK) first-fit in the Pak's two rooms beside D27's display, as
    # plat/n64/surfaces.c carves them.
    tables = [scene.pools_table("ares-pak"), scene.pools_table("ares")]
    no_pak = os.environ.pop("B64_NO_PAK", None)
    assert scene.pools_table("host") == tables[0]
    os.environ["B64_NO_PAK"] = "1"
    assert scene.pools_table("host") == tables[1]
    if no_pak is None:
        del os.environ["B64_NO_PAK"]
    else:
        os.environ["B64_NO_PAK"] = no_pak
    reports = []
    for table in dict.fromkeys(tables):
        scene.POOLS = table
        rows = scene.pool_rows()
        pak = any(kind == "PAK" for _, _, kind in rows)
        low = [name for name, _, kind in rows if kind != "PAK"]
        carve = [name for name, _, kind in rows if kind == "CARVE"]

        def report(start=0x80000400, moved=None, shift=0, grown=None, renamed=None, used=None):
            base, lines, rooms = start, [], [[0x805F7000, 0x80700000], [0x8077D000, 0x80800000]]
            for name, kib, kind in rows:
                size = int(kib) * 1024
                if kind == "PAK":
                    room = next(r for r in rooms if r[1] - r[0] >= size)
                    at, room[0] = room[0], room[0] + size
                else:
                    at, base = base, base + size
                at += shift if name == moved else 0
                lines.append(f"pool: {name}{'x' if name == renamed else ''} base={at:08x} "
                             f"size={size + (1 if name == grown else 0)} used={size + 1 if name == used else 0} "
                             f"peak={size + 1 if name == used else 0} kind={dict(IMAGE=0, FIXED=1, CARVE=2, PAK=2)[kind]}")
            return "\n".join(lines) + "\n"
        assert set(scene.pools_check(report(), True)) == {row[0] for row in rows}
        reports.append(report())
        rejected(lambda: scene.pools_check(report(renamed="map"), True), "missing or extra rows")
        rejected(lambda: scene.pools_check(report(grown="state"), True), "pool accounting mismatch: state")
        rejected(lambda: scene.pools_check(report(used="tiles"), True), "pool overflow: tiles")
        # The stock rows placed to end 16 KiB past 4 MiB: only the last one crosses it.
        past = 0x80400000 + 16 * 1024 - sum(int(kib) * 1024 for _, kib, kind in rows if kind != "PAK")
        rejected(lambda: scene.pools_check(report(start=past), True), f"pool outside stock 4 MiB: {low[-1]}")
        rejected(lambda: scene.pools_check(report(moved=carve[-1], shift=16), False), f"noncontiguous carve: {carve[-1]}")
        # Blood's zbuf into its fb; Shadow Warrior's lists (the second room's first row) into D27's Z buffer.
        rejected(lambda: scene.pools_check(report(moved="lists" if pak else "zbuf", shift=-4096), True),
                 "overlapping pool placements")
        if pak:
            rejected(lambda: scene.pools_check(report(moved="tiles", shift=-0x400000), True),
                     "Pak pool outside the Pak's 4 MiB: tiles")
        scene.pools_check(report(start=0x80018000), False)  # the host's addresses are not the cart's
    if len(reports) == 2:
        # Shadow Warrior: the Pak table's report fails against the stock table (the image row first).
        rejected(lambda: scene.pools_check(reports[0], True), "pool accounting mismatch: image")
    scene.POOLS = tables[0]
    # Exercise main's active launcher call, not a detached timeout helper.
    calls = []

    def launch(args, log=None, **kwargs):
        calls.append((args, kwargs))
        if pathlib.Path(args[0]).name == "ares.sh":
            pathlib.Path(args[3]).write_text("production log")
            (pathlib.Path(args[1]) / "wall.txt").write_text("1.000\n")
        elif args[0] != "make":
            pathlib.Path(log).write_text("production log")
        return b""

    def invoke(configured, host=False, queue=None):
        calls.clear()
        with mock.patch.dict(os.environ, {"BUILD_DIR": str(root / "deadline")}):
            for name, value in (("ARES_TIMEOUT", configured), ("ARES_QUEUE_SECONDS", queue)):
                if value is None:
                    os.environ.pop(name, None)
                else:
                    os.environ[name] = value
            with mock.patch.object(sys, "argv", ["scene.py", "--host" if host else "--ares", str(route)]), \
                 mock.patch.object(scene, "command", launch), contextlib.redirect_stdout(io.StringIO()):
                assert scene.main() == 0
    for configured, seconds in ((None, 90), ("180", 180), ("0.25", 0.25)):
        invoke(configured)
        assert len(calls) == 2 and calls[0][1]["timeout"] == scene.BUILD_SECONDS
        assert pathlib.Path(calls[1][0][0]).name == "ares.sh"
        assert float(calls[1][0][-1]) == seconds and calls[1][1]["timeout"] == 600 + seconds + 10
    invoke("30", queue="5")
    assert calls[1][1]["timeout"] == 45
    for configured in ("0", "-1", "nan", "inf", "-inf", "1e309"):
        rejected(lambda: invoke(configured), "positive finite seconds")
        assert not calls
    rejected(lambda: invoke("invalid"), "could not convert")
    assert not calls
    invoke("invalid", host=True)
    assert len(calls) == 2 and calls[1][1]["timeout"] == 8
print("scene runner PASS (observable selection, unknown/operand errors, external plugin, failing production-log control, pool report controls, cart launcher deadlines, invalid-before-build)")
