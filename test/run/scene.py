#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054 (originally ac3n64 04134cc).
"""Bounded scene runner: builds one scene's host binary or cart ROM, runs it
(the cart on ares at 4 MiB through test/run/ares.sh) and applies the
scene's observables.

Routes select checks with `observe NAME [operands...]`. Built-ins: state,
boot-card, screenshot SHA256, pools, code, io, placement and log REGEX.
Later gates add --checks FILE.py (repeatable); each file exports a CHECKS
dict mapping new names to check(context, operands). Raise ValueError on
failure. Context keys: meta, scene, mode, cart, build, executable, rom,
artifacts, log, shot, results. shot is a Path or None; results is the
printable result dictionary. Unknown/duplicate names fail before building;
plugins cannot replace built-in checks.

Env: BUILD_DIR (required), ARES_TIMEOUT (emulator seconds, default 90),
ARES_QUEUE_SECONDS (wait for a slot, default 600), ARES_EXPANSION_PAK,
HOST_TIMEOUT (host run seconds, default 8), B64_PACK (the cart pack the
build binds; map scenes need one), B64_NO_PAK=1 (the host models a console
without the Expansion Pak, plat/host/sys.c).
A scene with posed cameras (`at T pose ... shot`) takes one picture per
shot pose: context key `shots` lists them in pose order (host boot-NN.ppm,
cart ares-test-NNNN.ppm); `shot` is None for such a scene.
A cart run that stops on a failed check (plat/n64/fatal.c `CHECK FAILED AT
ADDRESS`, a test build's checks are conditional traps) prints `scene
check-failed SCENE: FILE:LINE FUNCTION` from the scene build's ELF
(addr2line of N64_GCCPREFIX, default ~/sdks/mips64-toolchain) before it
fails.
"""
import argparse
import hashlib
import importlib.util
import math
import os
import pathlib
import re
import signal
import subprocess
import sys
import zlib
sys.dont_write_bytecode = True

ROOT = pathlib.Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("routec", ROOT / "tools/routec/routec.py")
routec = importlib.util.module_from_spec(spec)
spec.loader.exec_module(routec)
# The build's pool table: Shadow Warrior's own (engine/test/module.mk), whose
# boot takes its stock table on a console without the Expansion Pak
# (include/b64/mem.h mem_select): on ares without ARES_EXPANSION_PAK=true, on
# the host with B64_NO_PAK=1; Duke Nukem 3D's stock table. main() sets POOLS
# for the run's mode.
def pools_table(mode):
    """The pool table a run in `mode` boots with."""
    if os.environ.get("B64_GAME") == "duke":
        return ROOT / "include/b64/pools-duke.def"
    if os.environ.get("B64_GAME") != "sw":
        return ROOT / "include/b64/pools.def"
    stock = mode == "ares" or (mode == "host" and os.environ.get("B64_NO_PAK") == "1")
    return ROOT / ("include/b64/pools-sw-stock.def" if stock else "include/b64/pools-sw.def")


POOLS = pools_table("host")
BUILD_SECONDS = 300
ADDR2LINE = pathlib.Path(os.environ.get("N64_GCCPREFIX", pathlib.Path.home() / "sdks/mips64-toolchain")) / "bin/mips64-elf-addr2line"


def check_site(elf, text):
    """The failed check of a cart log: (address, file, line, function) from
    `elf`, or None when the run did not stop on one."""
    match = re.search(r"^b64 fatal: CHECK FAILED AT ([0-9A-F]{8})$", text, re.M)
    if not match:
        return None
    out = subprocess.run([ADDR2LINE, "-e", elf, "-f", match[1]], capture_output=True, text=True, check=True).stdout.split("\n")
    where = re.fullmatch(r"(.+):(\d+)(?: \(discriminator \d+\))?", out[1].strip()) if len(out) > 1 else None
    if not where:
        raise ValueError(f"check at {match[1]}: no source line in {elf}: {out}")
    return match[1], where[1], int(where[2]), out[0].strip()


def command(args, log=None, **kwargs):
    timeout = kwargs.pop("timeout", None)
    expected = kwargs.pop("expected", 0)
    # Launch the harness itself in its own session; its trap owns separate
    # emulator/display groups. TERM allows that trap to reap both groups.
    argv = list(map(str, args))
    process = subprocess.Popen(argv, cwd=ROOT, start_new_session=True,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **kwargs)
    try:
        output, _ = process.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        os.killpg(process.pid, signal.SIGTERM)
        try:
            output, _ = process.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            output, _ = process.communicate()
        if log:
            pathlib.Path(log).write_bytes(output)
        raise RuntimeError(f"command deadline: {argv}")
    result = subprocess.CompletedProcess(argv, process.returncode, output)
    if log:
        pathlib.Path(log).write_bytes(result.stdout)
    if result.returncode != expected:
        raise RuntimeError(f"command failed ({result.returncode}): {' '.join(map(str, args))}\n" + result.stdout.decode(errors="replace"))
    return result.stdout


def pool_rows():
    return re.findall(r"^B64_POOL\((\w+),\s*(\d+),\s*(\w+)\)", POOLS.read_text(), re.M)


def boot_shot_hash(data):
    header = b"P6\n320 240\n255\n"
    if not data.startswith(header) or len(data) != len(header) + 320 * 240 * 3:
        raise ValueError("boot screenshot must be canonical 320x240 RGB P6")
    # Only build identity and per-platform numeric accounting differ. Labels,
    # route tick digits, layout and background remain a strict pixel golden.
    # Numeric fields are independently checked against pools.def below.
    canonical = bytearray(data)
    rectangles = [(64, 42, 96, 10)] + [(60, 76 + i * 9, 28, 5) for i in range(len(pool_rows()))]
    for x, y0, width, height in rectangles:
        for y in range(y0, y0 + height):
            start = len(header) + (y * 320 + x) * 3
            canonical[start:start + width * 3] = bytes(width * 3)
    return hashlib.sha256(canonical).hexdigest()


def pools_check(text, cart):
    expected = pool_rows()
    found = {}
    for match in re.finditer(r"^pool: (\w+) base=([0-9a-f]+) size=(\d+) used=(\d+) peak=(\d+) kind=(\d+)$", text, re.M):
        found[match[1]] = tuple(int(match[i], 16 if i == 2 else 10) for i in range(2, 7))
    if set(found) != {r[0] for r in expected}:
        raise ValueError("pool report missing or extra rows")
    # A row's end carved off at boot (engine/mem/budget.c mem_carve_tail: the
    # MIDI song row from the tile row, architecture 4.1): the row reports
    # its budget less the carve; the carve keeps its place at the row's end.
    carved = {m[1]: int(m[2]) for m in re.finditer(r"^pool (\w+) tail carve (\d+) bytes", text, re.M)}
    previous_end = None
    intervals = []
    pak = any(kind == "PAK" for _, _, kind in expected)
    for name, kib, kind in expected:
        base, size, used, peak, actual_kind = found[name]
        tail = carved.get(name, 0)
        # PAK rows (include/b64/mem.h B64_PAK) are CARVE rows placed in the Pak.
        if size + tail != int(kib) * 1024 or actual_kind != {"IMAGE": 0, "FIXED": 1, "CARVE": 2, "PAK": 2}[kind] or not base or not 0 <= used <= peak:
            raise ValueError("pool accounting mismatch: " + name)
        if peak > size:
            raise ValueError("pool overflow: " + name)
        if kind == "CARVE":
            if previous_end is not None and base != previous_end:
                raise ValueError("noncontiguous carve: " + name)
            previous_end = base + size + tail
        if cart and kind == "PAK":
            if not 0x80400000 <= base < base + size <= 0x80800000:
                raise ValueError("Pak pool outside the Pak's 4 MiB: " + name)
        elif cart and not 0x80000000 <= base <= base + max(size, used) <= 0x80400000:
            raise ValueError("pool outside stock 4 MiB: " + name)
        # Image's linked extent, not its budget, owns physical addresses.
        intervals.append((base, base + (used if kind == "IMAGE" else size + tail), name))
    if cart and pak:
        # D27's display in the Pak (plat/n64/surfaces.c): three 640x400
        # frame buffers from 0x80480000 and the Z buffer at 0x80700000.
        intervals += [(0x80480000, 0x80480000 + 3 * 512000, "pak-fb"), (0x80700000, 0x80700000 + 512000, "pak-z")]
    intervals.sort()
    if any(a[1] > b[0] for a, b in zip(intervals, intervals[1:])):
        raise ValueError("overlapping pool placements")
    return found


def code_check(text):
    loads = re.findall(r"code: load test pages=(\d+) pairs=(\d+) first=([0-9a-f]+) last=([0-9a-f]+)", text)
    if len(loads) != 2 or any(int(r[0]) < 4 or int(r[1]) < 2 for r in loads) or loads[0][2:] == loads[1][2:]:
        raise ValueError("test unit did not reload into different frames")
    if text.count("code: unload test released=") != 2 or "code: unload init released=" not in text:
        raise ValueError("missing unit release")
    if not re.search(r"code: frames used=0 free=\d+ tlb_entries=1 wired=1", text):
        raise ValueError("missing released init frames / wired TLB report")
    calls = re.findall(r"code: call test tick=(\d+) value=(\d+)", text)
    if calls != [(str(i), str(156 + i)) for i in (0, 1, 4, 5)]:
        raise ValueError("unit text/rodata call results differ")


def observe_state(ctx, args):
    match = re.search(r"scene: ticks=(\d+) state=([0-9a-f]{8})", ctx["log"])
    if not match or match[1] != ctx["meta"]["ticks"] or match[2] != ctx["meta"]["expect-state"]:
        raise ValueError(f"scene state/tick mismatch: {match.groups() if match else None}")
    ctx["results"]["state"] = match[2]


def observe_card(ctx, args):
    if ctx["shot"] is None:
        raise ValueError("boot-card observable requires a screenshot")
    actual = boot_shot_hash(ctx["shot"].read_bytes())
    if actual != ctx["meta"]["expect-shot"]:
        raise ValueError(f"boot-card mismatch: actual={actual} expected={ctx['meta']['expect-shot']}")
    ctx["results"]["shot"] = actual


def observe_screenshot(ctx, args):
    if ctx["shot"] is None or hashlib.sha256(ctx["shot"].read_bytes()).hexdigest() != args[0]:
        raise ValueError("screenshot SHA256 mismatch")


def observe_log(ctx, args):
    if not re.search(args[0], ctx["log"], re.M):
        raise ValueError(f"missing log observable: {args[0]}")


def observe_pools(ctx, args):
    found = pools_check(ctx["log"], ctx["cart"])
    ctx["results"]["image"] = found["image"][2]


def observe_io(ctx, args):
    # The boot scene reads the first 8 KiB of the ROM through engine/io; the
    # same bytes, read here from the built ROM file, must have arrived.
    match = re.search(r"^io: boot-read bytes=8192 pieces=2 word=80371240 crc=([0-9a-f]{8}) tick=(\d+)$", ctx["log"], re.M)
    if not match:
        raise ValueError("missing cart read through engine/io")
    expected = zlib.crc32(ctx["rom"].read_bytes()[:8192])
    if int(match[1], 16) != expected:
        raise ValueError(f"cart read differs from the ROM: {match[1]} expected {expected:08x}")
    ctx["results"]["io-tick"] = match[2]


def observe_placement(ctx, args):
    if not ctx["cart"]:
        return
    text = ctx["log"]
    heap = re.findall(r"^libheap: used=(\d+) peak=(\d+) calls=(\d+) post_boot_allocations=0 frozen=1$", text, re.M)
    if not heap:
        raise ValueError("missing measured frozen heap counters")
    ctx["results"]["libheap"] = "/".join(heap[-1])
    if not all(f"placement: {label}=" in text for label in ("fb0", "fb1", "z", "stack")):
        raise ValueError("missing actual platform placements")
    hardware = 8388608 if ctx["mode"] == "ares-pak" else 4194304
    if f"hardware_rdram={hardware} sdk_rdram=4194304" not in text:
        raise ValueError("emulated Pak setting / SDK 4 MiB clamp mismatch")
    highest = re.findall(r"highest_owned=([0-9a-f]{8})$", text, re.M)
    if not highest or any(int(value, 16) >= 0x80400000 for value in highest):
        raise ValueError("ownership at or above 0x80400000")
    config = (ctx["build"] / "generated/build_id.h").read_text()
    flag = re.search(r"^#define B64_TEST ([01])$", config, re.M)
    if not flag:
        raise ValueError("missing ROM build test flag")
    checked = 1048576 if hardware == 8388608 and flag[1] == "1" else 0
    if f"guard_checked={checked} guard_changed=0" not in text:
        raise ValueError("above-4-MiB write guard failed")
    ctx["results"]["guard-words"] = checked


BUILTINS = {
    "state": observe_state, "boot-card": observe_card,
    "screenshot": observe_screenshot, "log": observe_log,
    "pools": observe_pools, "io": observe_io,
    "code": lambda ctx, args: code_check(ctx["log"]),
    "placement": observe_placement,
}


def load_checks(paths):
    checks = dict(BUILTINS)
    for i, path in enumerate(paths):
        spec = importlib.util.spec_from_file_location(f"scene_checks_{i}", path)
        if spec is None or spec.loader is None:
            raise ValueError(f"cannot load observable checks: {path}")
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        supplied = getattr(module, "CHECKS", None)
        if not isinstance(supplied, dict):
            raise ValueError(f"{path}: expected CHECKS dictionary")
        for name, check in supplied.items():
            if not isinstance(name, str) or not re.fullmatch(r"[a-z][a-z0-9-]*", name) or not callable(check) or name in checks:
                raise ValueError(f"{path}: invalid/duplicate observable {name}")
            checks[name] = check
    return checks


def validate_observables(meta, checks):
    for name, args in meta["observables"]:
        if name not in checks:
            raise ValueError(f"unknown observable: {name}")
        if name in BUILTINS:
            count = 1 if name in ("screenshot", "log") else 0
            if len(args) != count:
                raise ValueError(f"observable {name} requires {count} operands")
        if name == "state" and "expect-state" not in meta:
            raise ValueError("state observable requires expect-state")
        if name == "boot-card" and "expect-shot" not in meta:
            raise ValueError("boot-card observable requires expect-shot")
        if name in ("boot-card", "code", "io") and meta.get("map"):
            raise ValueError(f"{name} observable requires a scene without a map")
        if name == "screenshot" and not re.fullmatch(r"[0-9a-f]{64}", args[0]):
            raise ValueError("screenshot observable requires lowercase SHA256")
        if name == "log":
            re.compile(args[0])


def positive_seconds(name, default):
    seconds = float(os.environ.get(name, default))
    if not math.isfinite(seconds) or seconds <= 0:
        raise ValueError(f"{name} must be positive finite seconds")
    return seconds


def main():
    global POOLS
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    group = ap.add_mutually_exclusive_group(required=True)
    group.add_argument("--host", action="store_true")
    group.add_argument("--ares", action="store_true")
    ap.add_argument("-j", type=int, default=1)
    ap.add_argument("--checks", type=pathlib.Path, action="append", default=[])
    ap.add_argument("scenes", nargs="+", type=pathlib.Path)
    ns = ap.parse_args()
    if ns.j != 1:
        ap.error("one serial build/run owner is required")
    ares_seconds = positive_seconds("ARES_TIMEOUT", "90") if ns.ares else 0.0
    queue_seconds = positive_seconds("ARES_QUEUE_SECONDS", "600") if ns.ares else 0.0
    checks = load_checks(ns.checks)
    mode = "ares-pak" if ns.ares and os.environ.get("ARES_EXPANSION_PAK") == "true" else "ares" if ns.ares else "host"
    POOLS = pools_table(mode)
    scenes, names = [], set()
    for path in ns.scenes:
        path = path.resolve()
        meta, data = routec.parse(path)
        validate_observables(meta, checks)
        if meta["scene"] in names:
            raise ValueError(f"duplicate scene artifact name: {meta['scene']}")
        names.add(meta["scene"])
        scenes.append((path, meta, data))
    build = pathlib.Path(os.environ["BUILD_DIR"]).resolve()
    for scene, meta, data in scenes:
        out = build / "scenes" / mode / meta["scene"]
        out.mkdir(parents=True, exist_ok=True)
        for pattern in ("ares-test-*.ppm", "boot.ppm", "boot-*.ppm", "engine.log", "wall.txt", "exit.txt"):
            for stale in out.glob(pattern):
                stale.unlink()
        (out / "scene.rbc").write_bytes(data)
        scene_build = build / "scene-builds" / meta["scene"]
        target = "rom" if ns.ares else "host"
        # -j4: a scene's build is a whole build of its own; serial (MAKEFLAGS unset) on a loaded host it
        # overran BUILD_SECONDS (cartset-pp-cp-menu, mp-menu-drop-kept: killed compiling, 2026-12-05)
        command(["make", "--no-print-directory", "-j4", f"BUILD_DIR={scene_build}", f"SCENE={scene}", target], out / "build.log",
                timeout=BUILD_SECONDS)
        rom = scene_build / "build64.z64"
        executable = rom if ns.ares else scene_build / "host/b64-host"
        # Pictures the scene asks for: posed cameras' and play scenes' `at T shot`.
        posed = sum(1 for pose in meta["poses"] if pose["shot"]) + len(meta.get("shots", []))
        if ns.host:
            command([executable, "--cart", rom, "--route", out / "scene.rbc", "--shot", out / "boot.ppm"], out / "engine.log",
                    timeout=positive_seconds("HOST_TIMEOUT", "8"))
            shot = out / "boot.ppm" if (out / "boot.ppm").is_file() else None
            shots = sorted(out.glob("boot-[0-9][0-9].ppm"))
        else:
            # Let the harness's own queue and emulator deadlines and its TERM/KILL cleanup win.
            try:
                command([ROOT / "test/run/ares.sh", out, executable, out / "engine.log", str(ares_seconds)], out / "runner.log",
                        timeout=queue_seconds + ares_seconds + 10)
            except RuntimeError:
                log = out / "engine.log"
                site = check_site(scene_build / "build64.elf", log.read_text(errors="replace")) if log.is_file() else None
                if site:
                    print(f"scene check-failed {meta['scene']}: {site[1]}:{site[2]} {site[3]} (pc {site[0]})", flush=True)
                raise
            shots = sorted(out.glob("ares-test-*.ppm"))
            if len(shots) > max(1, posed):
                raise ValueError("expected at most one fresh guest screenshot")
            shot = shots[0] if shots and not posed else None
        if posed and len(shots) != posed:
            raise ValueError(f"expected {posed} pose pictures, found {len(shots)}")
        ctx = dict(meta=meta, scene=scene, mode=mode, cart=ns.ares, build=scene_build,
                   executable=executable, rom=rom, artifacts=out,
                   log=(out / "engine.log").read_text(errors="replace"), shot=shot,
                   shots=shots if posed else [], results={})
        for name, args in meta["observables"]:
            checks[name](ctx, args)
        if shot is not None:
            ctx["results"]["raw-shot"] = hashlib.sha256(shot.read_bytes()).hexdigest()
        if ns.ares:
            ctx["results"]["wall-s"] = (out / "wall.txt").read_text().strip()
        values = " ".join(f"{key}={value}" for key, value in ctx["results"].items())
        print(f"scene PASS {meta['scene']} {mode}: {values} artifact={shot or out}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, RuntimeError, re.error, subprocess.TimeoutExpired) as error:
        raise SystemExit(f"scene FAIL: {error}")
