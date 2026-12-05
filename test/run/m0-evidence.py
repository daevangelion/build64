# SPDX-License-Identifier: MIT
"""Collect the M0 engine gate's evidence after test/run/m0.sh --ares: the
cart boot card and fatal screens as PNG, the logs, and a summary of the
measured numbers. Also the gate's last word on leaks: no emulator or
display server started from this build directory is alive and none of its
harness runs still holds a slot lock."""
import argparse
import json
import os
import pathlib
import re
import shutil
import struct
import subprocess
import zlib

B64_WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
SLOTS = [B64_WORK / f"locks/ares-slot{i}" for i in range(4)]


def png(ppm, out):
    data = ppm.read_bytes()
    header = b"P6\n320 240\n255\n"
    if not data.startswith(header) or len(data) != len(header) + 320 * 240 * 3:
        raise SystemExit(f"m0-evidence: not a 320x240 P6 capture: {ppm}")
    rows = b"".join(b"\0" + data[len(header) + y * 960:len(header) + (y + 1) * 960] for y in range(240))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    out.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 320, 240, 8, 2, 0, 0, 0))
                    + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def one(directory, pattern):
    found = sorted(directory.glob(pattern))
    if len(found) != 1:
        raise SystemExit(f"m0-evidence: expected one {pattern} in {directory}")
    return found[0]


def state(log):
    match = re.search(r"^scene: ticks=(\d+) state=([0-9a-f]{8})$", log.read_text(errors="replace"), re.M)
    if not match:
        raise SystemExit(f"m0-evidence: no scene result in {log}")
    return match[2]


def own_processes(build):
    """Emulators and display servers whose command line or working directory is under this build."""
    found = []
    for name in ("ares", "Xvfb"):
        listing = subprocess.run(["pgrep", "-x", name], capture_output=True, text=True).stdout.split()
        for pid in listing:
            try:
                command = pathlib.Path(f"/proc/{pid}/cmdline").read_bytes().replace(b"\0", b" ").decode(errors="replace")
                cwd = str(pathlib.Path(f"/proc/{pid}/cwd").resolve())
            except OSError:
                continue
            if str(build) in command or cwd.startswith(str(build)):
                found.append(f"{name}:{pid}")
    return found


def own_slot_holders(build):
    """Slot holders among the harness runs recorded under this build (pid files)."""
    groups = set()
    for path in list(build.rglob("ares.pid")) + list(build.rglob("xvfb.pid")) + list(build.rglob("waiting.pid")):
        groups.add(path.read_text().strip())
    result = subprocess.run(["fuser", *map(str, SLOTS)], capture_output=True, text=True)
    return sorted(set(result.stdout.split()) & groups)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build", required=True, type=pathlib.Path)
    ap.add_argument("--out", required=True, type=pathlib.Path)
    ns = ap.parse_args()
    build = ns.build.resolve()
    ns.out.mkdir(parents=True, exist_ok=True)
    scenes = build / "scenes"
    lines = []
    host, cart = state(scenes / "host/boot/engine.log"), state(scenes / "ares/boot/engine.log")
    pak, shipping = state(scenes / "ares-pak/boot/engine.log"), state(build / "shipping/scenes/ares/boot/engine.log")
    if len({host, cart, pak, shipping}) != 1:
        raise SystemExit(f"m0-evidence: state hash differs host={host} cart={cart} pak={pak} shipping={shipping}")
    lines.append(f"state hash: host={host} cart={cart} cart-with-pak={pak} shipping-cart={shipping} (equal)")
    for label, directory in (("test", build / "scene-builds/boot"), ("shipping", build / "shipping/scene-builds/boot")):
        size = json.loads((directory / "size.json").read_text())
        totals = " ".join(f"{k}={v}" for k, v in size["totals"].items())
        lines.append(f"resident image, {label} build: {size['resident']} of {size['budget']} bytes ({size['status']}; {totals})")
    log = (scenes / "ares/boot/engine.log").read_text(errors="replace")
    for pattern in (r"^(libheap: .*)$", r"^(gpuheap: .*)$", r"^(audioheap: .*)$", r"^(placement: hardware_rdram.*)$",
                    r"^(placement: stack=.*)$", r"^(io: boot-read .*)$", r"^(code: frames .*)$", r"^(log-ring: .*)$"):
        found = re.findall(pattern, log, re.M)
        if found:
            lines.append("cart, 4 MiB: " + found[-1])
    lines.append("cart, 4 MiB, final pool table:")
    lines += ["  " + row for row in re.findall(r"^pool: .*$", log, re.M)[-12:]]
    guard = re.findall(r"^(placement: hardware_rdram.*)$", (scenes / "ares-pak/boot/engine.log").read_text(errors="replace"), re.M)
    lines.append("cart, Pak fitted (guard run): " + guard[-1])
    for label, directory in (("boot", scenes / "ares/boot"), ("clock-wrap", scenes / "ares/clock-wrap"),
                             ("boot with Pak", scenes / "ares-pak/boot"), ("shipping boot", build / "shipping/scenes/ares/boot")):
        lines.append(f"ares wall seconds, {label}: {(directory / 'wall.txt').read_text().strip()}")
    png(one(scenes / "ares/boot", "ares-test-*.ppm"), ns.out / "boot-card-cart-4mib.png")
    png(scenes / "host/boot/boot.ppm", ns.out / "boot-card-host.png")
    png(one(build / "shipping/scenes/ares/boot", "ares-test-*.ppm"), ns.out / "boot-card-cart-shipping.png")
    shutil.copyfile(scenes / "ares/boot/engine.log", ns.out / "boot-cart-4mib.log")
    shutil.copyfile(scenes / "host/boot/engine.log", ns.out / "boot-host.log")
    for probe in ("unloaded", "pool", "heap", "highmem", "check", "missing-loader"):
        run = build / "controls" / probe / "run"
        png(one(run, "ares-test-*.ppm"), ns.out / f"fatal-{probe}.png")
        shutil.copyfile(run / "engine.log", ns.out / f"fatal-{probe}.log")
        reason = re.findall(r"^b64 fatal: (.*)$", (run / "engine.log").read_text(errors="replace"), re.M)
        lines.append(f"negative control, cart {probe}: {reason[0] if reason else 'NO FATAL LINE'}")
    for name in ("pool-negative.log", "unit-negative-host.log", "loader-negative-host.log", "image-negative.log",
                 "hot-negative.log", "formatter-negative.log"):
        text = (build / name).read_text(errors="replace").strip().splitlines()
        first = next((line for line in text if re.search(r"fatal|size_gate|hot-check|formatter_link", line)), "NO REASON")
        lines.append(f"negative control, host {name}: {first}")
    processes, holders = own_processes(build), own_slot_holders(build)
    if processes or holders:
        raise SystemExit(f"m0-evidence: leaked processes={processes} slot holders={holders}")
    lines.append("harness: no emulator or display server from this build is alive; none of its runs holds a slot lock")
    (ns.out / "summary.txt").write_text("\n".join(lines) + "\n")
    print("\n".join(lines))
    print(f"m0 evidence: {ns.out}")


if __name__ == "__main__":
    main()
