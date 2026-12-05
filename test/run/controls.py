# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054.
"""Negative controls through the production path: each must fail, for the
stated reason. --host: pool one byte too small, call into an unloaded unit,
scene naming a map with no loader linked, and the three link gates of
`make rom` on the linked cart (resident image row too small, hot list out
of order, a libc formatter engine in the symbol table). --cart: the first
three on ares at 4 MiB plus allocation after boot and a write above 4 MiB,
a failed check (a conditional trap, resolved to its file:line), and the
harness's own lifetime controls (deadline, TERM, TERM while queued, KILL):
no emulator, display server or slot lock of ours may survive.
--probe NAME (repeatable) runs only the named cart controls.
"""
import argparse
import ctypes
import fcntl
import importlib.util
import os
import pathlib
import re
import signal
import shutil
import subprocess
import sys
import time
sys.dont_write_bytecode = True
ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILD = pathlib.Path(os.environ["BUILD_DIR"])
TMP = pathlib.Path(os.environ["TMPDIR"])
B64_WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
SLOTS = [B64_WORK / f"locks/ares-slot{i}" for i in range(4)]
POOLS = ROOT / "include/b64/pools.def"
# The boot card borrows the tile cache row; game state stays empty on both platforms.
STATE_BYTES = int(re.search(r"B64_POOL\(state,\s*(\d+),", POOLS.read_text())[1]) * 1024
POOL_REASON = f"pool state overflow request={STATE_BYTES} used=0 budget={STATE_BYTES-1}"
# A map scene in a ROM without a cart pack (the loader is linked since M1).
LOADER_REASON = "scene: map e1m1 needs a pack and this ROM has none"
# The check probe's site: the line of plat/n64/sys.c that carries this marker.
CHECK_MARKER = "/* the check probe's site (test/run/controls.py) */"
spec = importlib.util.spec_from_file_location("scene", ROOT / "test/run/scene.py")
scene = importlib.util.module_from_spec(spec)
spec.loader.exec_module(scene)


class SlotsBusy(RuntimeError):
    pass


def reject(args, reason, artifact):
    scene.command(args, artifact, timeout=100, expected=1)
    if reason not in artifact.read_text(errors="replace"):
        raise RuntimeError(f"negative control wrong reason: {artifact}")
    print(f"negative control PASS exit=1 reason='{reason}' artifact={artifact}")


def missing_loader_route():
    lines = (ROOT / "test/scenes/boot.route").read_text().splitlines()
    lines = [line for line in lines if not line.startswith(("observe ", "expect-shot"))]
    lines = ["scene missing-loader" if line == "scene boot" else line for line in lines]
    return "\n".join(lines) + "\nobserve state\nmap e1m1\n"


def groups(out):
    return [int(path.read_text()) for path in (out / "xvfb.pid", out / "ares.pid") if path.exists()]


def own_slot_holders(out):
    ours = set(groups(out))
    result = subprocess.run(["fuser", *map(str, SLOTS)], capture_output=True)
    if result.returncode not in (0, 1):
        raise RuntimeError("fuser failed: " + result.stderr.decode())
    found = []
    for value in result.stdout.split():
        pid = int(value)
        try:
            group = os.getpgid(pid)
        except ProcessLookupError:
            continue
        if group in ours:
            found.append(pid)
    return found


def no_leak(out):
    # The test controller is a subreaper, so SIGKILLed harnesses' children can
    # be reaped here instead of depending on init's orphan-reaping latency.
    until = time.monotonic() + 5
    while True:
        live = []
        for group in groups(out):
            try:
                while os.waitpid(-group, os.WNOHANG)[0]:
                    pass
            except ChildProcessError:
                pass
            try:
                os.killpg(group, 0)
                live.append(group)
            except ProcessLookupError:
                pass
        if not live:
            break
        if time.monotonic() >= until:
            raise RuntimeError(f"surviving own process groups: {live}")
        time.sleep(0.02)
    if own_slot_holders(out):
        raise RuntimeError("own slot holder after cleanup")


def stop_groups(out):
    for group in groups(out):
        try:
            os.killpg(group, signal.SIGTERM)
        except ProcessLookupError:
            pass


def wait_file(process, path, timeout=20):
    until = time.monotonic() + timeout
    while not path.exists():
        if process.poll() is not None or time.monotonic() >= until:
            raise RuntimeError(f"harness did not reach {path.name}")
        time.sleep(0.02)


def harness_tests(rom):
    # Linux-only harness already depends on Xvfb, flock, setsid and fuser.
    if ctypes.CDLL(None).prctl(36, 1, 0, 0, 0):
        raise RuntimeError("cannot enable child subreaper for SIGKILL control")
    for mode in ("deadline", "SIGTERM", "lock-wait", "SIGKILL"):
        out = BUILD / "controls" / ("harness-" + mode)
        out.mkdir(parents=True, exist_ok=True)
        for name in ("ares.pid", "xvfb.pid", "waiting.pid", "slot.txt", "xvfb.dir"):
            (out / name).unlink(missing_ok=True)
        args = [ROOT / "test/run/ares.sh", out, rom, out / "engine.log", "0.1" if mode == "deadline" else "90"]
        if mode == "deadline":
            scene.command(args, out / "runner.log", timeout=20 + 600, expected=124)
        else:
            held = []
            process = None
            try:
                if mode == "lock-wait":
                    # Wait for and hold every shared slot, never disturb a
                    # foreign holder. The queued harness must die before launch.
                    deadline = time.monotonic() + 120
                    for path in SLOTS:
                        file = path.open("a")
                        held.append(file)
                        while True:
                            try:
                                fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)
                                break
                            except BlockingIOError:
                                if time.monotonic() >= deadline:
                                    raise SlotsBusy("ares harness control: slots busy (120 second queue deadline)")
                                time.sleep(0.02)
                process = subprocess.Popen(list(map(str, args)), cwd=ROOT, start_new_session=True,
                                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, close_fds=True)
                wait_file(process, out / ("waiting.pid" if mode == "lock-wait" else "ares.pid"), timeout=20 if mode == "lock-wait" else 620)
                if mode == "lock-wait":
                    time.sleep(0.3)  # let it reach the queue loop with every slot refused
                if mode == "SIGKILL":
                    until = time.monotonic() + 10
                    while not own_slot_holders(out):
                        if process.poll() is not None or time.monotonic() >= until:
                            raise RuntimeError("emulator never inherited slot lock")
                        time.sleep(0.01)
                    process.kill()
                else:
                    os.killpg(process.pid, signal.SIGTERM)
                output, _ = process.communicate(timeout=10)
                (out / "runner.log").write_bytes(output)
                expected = -9 if mode == "SIGKILL" else 143
                if process.returncode != expected:
                    raise RuntimeError(f"{mode}: expected {expected}, got {process.returncode}")
                if mode == "SIGKILL":
                    if not own_slot_holders(out):
                        raise RuntimeError("SIGKILL released slot while emulator survived")
                    slot = int((out / "slot.txt").read_text())
                    lock = subprocess.run(["flock", "-n", str(SLOTS[slot]), "true"])
                    if lock.returncode != 1:
                        raise RuntimeError("SIGKILL allowed the occupied emulator slot to be reused")
                    stop_groups(out)
                if mode == "lock-wait" and groups(out):
                    raise RuntimeError("signal during lock wait launched children")
            finally:
                for file in held:
                    file.close()
                if process is not None and process.poll() is None:
                    os.killpg(process.pid, signal.SIGTERM)
                    process.communicate(timeout=10)
                stop_groups(out)
        no_leak(out)
        directory = out / "xvfb.dir"
        if directory.exists():
            scratch = pathlib.Path(directory.read_text().strip())
            if scratch.parent.resolve() != TMP.resolve() or not scratch.name.startswith("xvfb."):
                raise RuntimeError("invalid own Xvfb scratch directory")
            if scratch.exists():
                if mode != "SIGKILL":
                    raise RuntimeError(f"{mode}: harness left its display scratch behind")
                shutil.rmtree(scratch)
        print(f"ares harness selftest PASS {mode}: own groups reaped, own slot FDs released (foreign holders ignored)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    modes = ap.add_mutually_exclusive_group(required=True)
    modes.add_argument("--host", action="store_true")
    modes.add_argument("--cart", action="store_true")
    ap.add_argument("--skip-harness-selftests", action="store_true",
                    help="explicitly exclude lifecycle tests while shared slots are busy")
    ap.add_argument("--probe", action="append", default=[], help="cart controls to run (default all)")
    ns = ap.parse_args()
    if ns.host:
        executable = BUILD / "host/b64-host"
        reject([executable, "--pool-small"], POOL_REASON, BUILD / "pool-negative.log")
        reject([executable, "--unloaded"], "code unit test not loaded", BUILD / "unit-negative-host.log")
        route = TMP / "missing-loader.route"
        bytecode = TMP / "missing-loader.rbc"
        route.write_text(missing_loader_route())
        scene.command([sys.executable, ROOT / "tools/routec/routec.py", route, "-o", bytecode])
        reject([executable, "--route", bytecode], LOADER_REASON, BUILD / "loader-negative-host.log")
        alternate = TMP / "small-image.def"
        alternate.write_text(re.sub(r"B64_POOL\(image,\s*\d+,", "B64_POOL(image, 1,", POOLS.read_text()))
        reject([sys.executable, ROOT / "test/run/size_gate", BUILD / "build64.elf", "--pools", alternate], "size_gate OVER pool=image", BUILD / "image-negative.log")
        # The other two link gates of `make rom`, against the same linked cart:
        # a hot list whose first two entries are swapped, and a symbol table
        # that still holds a libc formatter engine.
        hot = (ROOT / "plat/n64/hot.ld").read_text().splitlines()
        entries = [i for i, line in enumerate(hot) if re.fullmatch(r"\s+\*\S+\(\S+\)", line)]
        hot[entries[0]], hot[entries[1]] = hot[entries[1]], hot[entries[0]]
        swapped = TMP / "swapped-hot.ld"
        swapped.write_text("\n".join(hot) + "\n")
        reject([sys.executable, ROOT / "test/run/hot-check.py", BUILD / "build64.map", swapped], "hot-check FAIL: hot order differs", BUILD / "hot-negative.log")
        # The hot data block: two of its .bss entries swapped, one renamed to
        # a variable that does not exist, and the .sdata pad naming another
        # D-cache set than the one the map has.
        hot = (ROOT / "plat/n64/hot.ld").read_text()
        block = re.search(r"^\.bss\s*:\s*\{(.*?)^\}", hot, flags=re.S | re.M)
        data = [m for m in re.finditer(r"^[ \t]+\*\S+\(\S+\)$", block[1], flags=re.M)] if block else []
        pad = re.search(r"^\.sdata\s*:\s*\{[^}]*?ALIGN\(ABSOLUTE\(\.\) \+ (0x[0-9a-fA-F]+), 0x2000\) - (0x[0-9a-fA-F]+)", hot, flags=re.M)
        if len(data) < 2 or not pad or pad[1] != pad[2]:
            raise RuntimeError("hot data controls: plat/n64/hot.ld has no .bss block of two entries or no .sdata pad")
        first, second = data[0][0], data[1][0]
        # the first two entries swapped in place (pad statements may lie between them)
        body = (block[1][:data[0].start()] + second + block[1][data[0].end():data[1].start()] + first +
                block[1][data[1].end():])
        k = int(pad[1], 16)
        other = "%#x" % (k + 0x400 if k + 0x400 < 0x2000 else k - 0x400)
        for name, text, reason in [
                ("hot-data-order", hot.replace(block[1], body, 1), "hot-check FAIL: hot data order differs in .bss"),
                ("hot-data-missing", hot.replace(first, re.sub(r"\((\S+)\)$", r"(\1_missing)", first), 1),
                 "hot-check FAIL: hot data entry matches no linked section"),
                ("hot-data-set", hot.replace(pad[0], pad[0].replace(pad[1], other), 1),
                 "hot-check FAIL: hot data .sdata starts at")]:
            variant = TMP / (name + ".ld")
            variant.write_text(text)
            reject([sys.executable, ROOT / "test/run/hot-check.py", BUILD / "build64.map", variant], reason, BUILD / (name + "-negative.log"))
        nm = TMP / "nm-with-printf"
        nm.write_text("#!/bin/sh\nprintf '%s\\n' 'main T 80000400 10' '_vfprintf_r T 80001000 400'\n")
        nm.chmod(0o755)
        reject([sys.executable, ROOT / "test/run/fmt-link-gate.py", BUILD / "build64.elf", "--nm", nm], "formatter_link OVER: retained libc printf/float engines: _vfprintf_r", BUILD / "formatter-negative.log")
        return 0
    if ns.skip_harness_selftests:
        print("SKIP four harness lifecycle self-tests (explicit exclusion; a quiet-window run is still required)")
    else:
        harness_tests(BUILD / "scene-builds/boot/build64.z64")
    for probe, reason in [("unloaded", "code unit test not loaded"), ("pool", POOL_REASON),
                          ("heap", "allocation after boot"), ("highmem", "highmem guard changed words=1"),
                          ("check", "b64 fatal: CHECK FAILED AT "), ("missing-loader", LOADER_REASON)]:
        if ns.probe and probe not in ns.probe:
            continue
        build = BUILD / "controls" / probe
        out = build / "run"
        out.mkdir(parents=True, exist_ok=True)
        for stale in out.glob("ares-test-*.ppm"):
            stale.unlink()
        route = TMP / (probe + ".route")
        source = missing_loader_route() if probe == "missing-loader" else (ROOT / "test/scenes/boot.route").read_text() + f"\nprobe {probe}\n"
        route.write_text(source)
        scene.command(["make", "--no-print-directory", f"BUILD_DIR={build}", f"SCENE={route}", "rom"], build / "build.log", timeout=scene.BUILD_SECONDS)
        env = dict(os.environ, ARES_EXPANSION_PAK="true" if probe == "highmem" else "false")
        scene.command([ROOT / "test/run/ares.sh", out, build / "build64.z64", out / "engine.log", "90"], out / "runner.log", timeout=700, expected=1, env=env)
        text = (out / "engine.log").read_text(errors="replace")
        if reason not in text or (probe == "unloaded" and "EXCEPTION 2 EPC" not in text) or (probe == "heap" and "post_boot_allocations=1 frozen=1" not in text):
            raise RuntimeError(f"cart negative control wrong reason: {out / 'engine.log'}\n{text}")
        if "TESTHARNESS exit 1" not in text:
            raise RuntimeError(f"cart negative control did not leave through the guest's fatal path: {out / 'engine.log'}")
        if probe == "check":
            sys_c = ROOT / "plat/n64/sys.c"
            line = next(i for i, row in enumerate(sys_c.read_text().splitlines(), 1) if CHECK_MARKER in row)
            site = scene.check_site(build / "build64.elf", text)
            if not site or (site[1], site[2], site[3]) != ("plat/n64/sys.c", line, "sys_test_probe"):
                raise RuntimeError(f"cart check control: site {site}, expected plat/n64/sys.c:{line} sys_test_probe")
            reason += f"{site[0]} = {site[1]}:{site[2]} {site[3]}"
        shots = sorted(out.glob("ares-test-*.ppm"))
        if len(shots) != 1:
            raise RuntimeError("cart negative control: expected one fatal screen capture")
        no_leak(out)
        print(f"negative control PASS cart {probe} exit=1 reason='{reason}' artifact={out / 'engine.log'} fatal-screen={shots[0]}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except SlotsBusy as error:
        print(error, file=sys.stderr)
        raise SystemExit(75)
