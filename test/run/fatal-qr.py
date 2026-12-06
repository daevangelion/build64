#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Checks ported from MIT tr64 919541d test/run/fatal_qr.py and fatal-tests.py.
"""Cart proof of the fatal screen's QR crash record (libdragon crashqr).

    test/run/fatal-qr.py [--only a,b] [--sheet PNG] [--pak-mode 0|1|2]

For each planted fault (B64_TEST=1 boot scene with a route probe: a load
through a null pointer, a store to an unmapped address, a call into the
unloaded unit `test`, a game-form check trap, a `b64 fatal` error (the
state pool's overflow), a load from a bad address inside unit `net`, a
failing assertf (kind assert, the `break` path)) it links the cart, runs it
on ares through test/run/ares.sh and requires:
  * the screenshot holds exactly one QR symbol, at the bottom right, and it
    decodes (zxing-cpp and OpenCV) to the text the cart logged (`fatal-qr:`,
    the last one: the symbol with the stack walk);
  * tools/fatal/decode.py, run on the screenshot alone, finds the ELF in an
    archive by the record's build id (tools/fatal/archive.py fills one here,
    under the build directory, as the delivery tools fill $B64_WORK/elf)
    without a warning and resolves the PC (or the
    RA's call site) to the probe's function and source line, and the code
    unit where the fault is in one; the record's first frame is the expected
    caller (an error's or assert's is its origin, not the fatal plumbing);
  * the record's PC, SR, Cause and BadVAddr equal the log's fatal-context.
Needs a Python with numpy, zxing-cpp, opencv-python-headless and Pillow
(PYTHON=<venv>/bin/python). --sheet writes a contact sheet of the screens
(ImageMagick montage). Builds and runs go under BUILD_DIR/fq/<probe>
(default $B64_WORK/builds/FatalQr), the agent's own scratch.
--pak-mode N runs each with the Expansion Pak and the screen in mode N
(architecture D27: 0 320x240, 1 640x240, 2 640x400 interlaced; the build's
B64_PAK_MODE), under BUILD_DIR/fq-pakN/<probe>. The screenshot is the
screen's own size; one whose pixels are not square (640x240, 640x400) is
decoded as the television shows it, its rows stretched to 4:3.
"""
import argparse
import importlib.util
import os
import pathlib
import re
import subprocess
import sys

sys.dont_write_bytecode = True
ROOT = pathlib.Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("scene", ROOT / "test/run/scene.py")
scene = importlib.util.module_from_spec(spec)
spec.loader.exec_module(scene)
try:
    import cv2
    import numpy
    import zxingcpp
    from PIL import Image
except ImportError as error:
    raise SystemExit(f"fatal-qr: {error}: run with a venv holding numpy, zxing-cpp, opencv-python-headless, Pillow")
WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
BUILD_BASE = pathlib.Path(os.environ.get("BUILD_DIR", WORK / "builds/FatalQr"))
SYS_C = ROOT / "plat/n64/sys.c"
NET_C = ROOT / "engine/net/net_link.c"


def line_of(path, marker):
    return next(i for i, row in enumerate(path.read_text().splitlines(), 1) if marker in row)


# probe -> (log reason, {decode.py line prefix: regex the line must match})
def cases():
    site = lambda marker: rf"sys_test_probe \(.*plat/n64/sys\.c:{line_of(SYS_C, marker)}\b"
    loop = r"main \(.*plat/n64/main\.c:\d+"
    return {
        "null-load": ("EXCEPTION 2 EPC", {"PC": site("the null-load probe's site"), "kind": r"TLBL", FRAME1: loop}),
        "bad-store": ("EXCEPTION 3 EPC", {"PC": site("the bad-store probe's site"), "kind": r"TLBS", FRAME1: loop}),
        "unloaded": ("code unit test not loaded", {"PC": r"\[code unit test\]", "RA": r"code_call \(.*engine/code/code\.c:\d+",
                                                   FRAME1: r"code_call \(.*engine/code/code\.c:\d+"}),
        "check": ("CHECK FAILED AT", {"PC": site("the check probe's site"), "kind": r"Tr trap", FRAME1: loop}),
        "pool": ("pool state overflow", {"kind": r"error", "RA": r"engine/mem/\w+\.c:\d+", "message": r"pool state overflow",
                                         FRAME1: r"engine/mem/\w+\.c:\d+"}),
        "net-fault": ("EXCEPTION 2 EPC", {"PC": rf"b64_unit_net \(.*engine/net/net_link\.c:{line_of(NET_C, 'case 0x0F:')}\b.*\[code unit net\]",
                                          "unit ": r"net \(slot", FRAME1: r"engine/code/code\.c:\d+"}),
        "assert": ("ASSERT one==0", {"kind": r"assert", "RA": site("the assert probe's site"), "message": r"'one==0",
                                     FRAME1: site("the assert probe's site")}),
    }


FRAME1 = "  #1 "    # decode.py's first frame line


def decode_shot(path):
    image = Image.open(path).convert("RGB")
    k = image.width / 320
    if image.width * 3 != image.height * 4:
        # the screen's pixels are not square (640x240, 640x400): as the television shows it
        image = image.resize((image.width, image.width * 3 // 4), Image.NEAREST)
        image.save(path)
    found = zxingcpp.read_barcodes(image, formats=zxingcpp.BarcodeFormat.QRCode)
    if len(found) != 1:
        raise AssertionError(f"{path}: zxing-cpp found {len(found)} symbols")
    other, points, _ = cv2.QRCodeDetectorAruco().detectAndDecode(cv2.imread(str(path)))
    if other != found[0].text:
        raise AssertionError(f"{path}: OpenCV decoded {other!r}, zxing-cpp {found[0].text!r}")
    if points is None or points.reshape(-1, 2)[:, 0].min() < (89 + 12 - 2) * k or points.reshape(-1, 2)[:, 1].min() < (9 + 12 - 2) * k:
        raise AssertionError(f"{path}: the symbol is not in the bottom right corner: {points}")
    return found[0].text


def run(probe, reason, expect, ns):
    pak = ns.pak_mode is not None
    build = BUILD_BASE / (f"fq-pak{ns.pak_mode}" if pak else "fq") / probe
    out = build / "run"
    out.mkdir(parents=True, exist_ok=True)
    for stale in list(out.glob("ares-test-*.ppm")) + [out / "engine.log"]:
        stale.unlink(missing_ok=True)
    route = build / f"{probe}.route"
    route.write_text((ROOT / "test/scenes/boot.route").read_text() + f"\nprobe {probe}\n")
    scene.command(["make", "--no-print-directory", "-j4", f"BUILD_DIR={build}", f"SCENE={route}", "B64_TEST=1", "rom",
                   *([f"B64_PAK_MODE={ns.pak_mode}"] if pak else [])], build / "build.log", timeout=scene.BUILD_SECONDS)
    archive = build.parent / "elf"
    archived = subprocess.run([sys.executable, ROOT / "tools/fatal/archive.py", build / "build64.elf", "--dir", archive],
                              check=True, capture_output=True, text=True).stdout.strip()
    scene.command([ROOT / "test/run/ares.sh", out, build / "build64.z64", out / "engine.log", "90"], out / "runner.log",
                  timeout=700, expected=1, env=dict(os.environ, ARES_EXPANSION_PAK="true" if pak else "false"))
    log = (out / "engine.log").read_text(errors="replace")
    if reason not in log or "TESTHARNESS exit 1" not in log or "NESTED FATAL" in log:
        raise AssertionError(f"{probe}: wrong or nested fatal: {out / 'engine.log'}")
    shots = sorted(out.glob("ares-test-*.ppm"))
    if len(shots) != 1:
        raise AssertionError(f"{probe}: {len(shots)} fatal screenshots")
    png = build / f"{probe}.png"
    Image.open(shots[0]).convert("RGB").save(png)
    text = decode_shot(png)
    logged = re.findall(r"^fatal-qr: (LDCR\..*\.)$", log, re.M)
    if not logged or logged[-1] != text:
        raise AssertionError(f"{probe}: screen symbol {text!r} is not the last logged one {logged[-1:]}")
    ran = subprocess.run([sys.executable, ROOT / "tools/fatal/decode.py", "--image", png],
                         capture_output=True, text=True, env=dict(os.environ, CRASHQR_ELF_DIR=str(archive)))
    if ran.returncode or "WARNING" in ran.stdout:
        raise AssertionError(f"{probe}: decode.py exit {ran.returncode}:\n{ran.stdout}{ran.stderr}")
    lines = ran.stdout.splitlines()
    for prefix, pattern in expect.items():
        line = next((l for l in lines if l.startswith(prefix)), "")
        if not re.search(pattern, line):
            raise AssertionError(f"{probe}: decode.py line {prefix!r} {line!r} lacks {pattern!r}\n{ran.stdout}")
    context = re.search(r"^fatal-context: pc=([0-9a-f]{8}) origin=[0-9a-f]{8} sr=([0-9a-f]{8}) cause=([0-9a-f]{8}) "
                        r"badvaddr=([0-9a-f]{8})", log, re.M)
    want = {"PC": context[1], "SR": context[2], "Cause": context[3]}
    for key, value in want.items():
        line = next(l for l in lines if l.startswith(key + " "))
        if value.upper() not in line:
            raise AssertionError(f"{probe}: decode.py {line!r}, the log says {key} {value}")
    if not any(l.startswith("BadVAddr") and l.rstrip().endswith(context[4].upper()) for l in lines):
        raise AssertionError(f"{probe}: BadVAddr differs from the log's {context[4]}")
    (build / "decode.txt").write_text(ran.stdout)
    print(f"fatal-qr PASS {probe}: {len(text)} chars, ELF {archived}; " +
          "; ".join(next(l for l in lines if l.startswith(p)).strip()[:110] for p in expect))
    return png


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--only")
    ap.add_argument("--sheet", type=pathlib.Path)
    ap.add_argument("--pak-mode", type=int, choices=(0, 1, 2))
    ns = ap.parse_args()
    shots = []
    for probe, (reason, expect) in cases().items():
        if ns.only and probe not in ns.only.split(","):
            continue
        shots.append(run(probe, reason, expect, ns))
    if ns.sheet:
        subprocess.run(["magick", "montage", "-label", "%t", *[str(s) for s in shots], "-tile", "3x", "-geometry", "+4+4",
                        "-background", "gray30", str(ns.sheet)], check=True)
        print(f"fatal-qr: contact sheet {ns.sheet}")
    print(f"fatal-qr PASS: {len(shots)} planted faults decoded to their function and line")


if __name__ == "__main__":
    main()
