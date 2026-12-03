#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build a Blood cart ROM in one command (docs/BUILDING.md).

    python3 tools/build.py --input PATH --out ROM [--build-dir DIR]
        [--n64-inst DIR] [--n64-gccprefix DIR] [--venv DIR | --python PY]
        [--jobs N] [--dry-run]

PATH is one of:
  - the Blood shareware v1.11 installer (blood.exe, checked by SHA-256 and
    unpacked without running it: tools/cook/blood/shareware.py);
  - a directory holding the shareware's data files (BLOOD.RFF, SOUNDS.RFF,
    GUI.RFF, SHARE000.ART, BLOOD.INI, SURFACE.DAT, TABLES.DAT, VOXEL.DAT;
    any case), each checked against the shareware's SHA-256;
  - a Blood 1.21 data directory: BLOOD.RFF, SOUNDS.RFF, GUI.RFF,
    TILES000.ART..TILES017.ART, BLOOD.INI, SURFACE.DAT, TABLES.DAT,
    VOXEL.DAT, the CD audio tracks 2..9 as blood02.ogg..blood09.ogg, and
    Cryptic Passage in a cryptic/ subdirectory with its CRYPTIC.INI (names
    in any case). Its music needs ffmpeg.

The pack is cooked as docs/formats/n64-pack.md 5 says for the data set
(shareware: its eight maps; registered: the campaign's 68 maps) to
BUILD/blood.pack, then the shipping ROM is linked (make rom B64_GAME=blood
B64_TEST=0 ROUTE_PAD=4096 SCENE=test/scenes/cart-blood.route) in BUILD/rom
and copied to ROM. The ROM's file table records the pack's file name, so
the same commit, toolchain, SDK and data give the same ROM bytes.
Cook caches go under $B64_WORK/content (default $HOME/work/build64).

The cook runs in a venv with the pinned packages of
tools/requirements-cook.txt (made on first use, default
$B64_WORK/venv-cook) and one fixed OpenBLAS kernel
(OPENBLAS_CORETYPE=Haswell, one thread), with its caches in the venv
(B64_CONTENT=VENV/content): the tile encoder's float results depend on the
numpy and BLAS build, and the caches do not record it. --python cooks with
another interpreter and the default caches instead (its packs can differ
in the tile bytes).
"""
import argparse
import os
import pathlib
import shlex
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools.cook import WORK                         # noqa: E402
from tools.cook.blood import shareware              # noqa: E402

REQUIREMENTS = ROOT / "tools/requirements-cook.txt"
COOK_ENV = {"OPENBLAS_CORETYPE": "Haswell", "OPENBLAS_NUM_THREADS": "1"}
SHAREWARE_MAPS = "e1m1,e1m2,e1m3,e1m4,e1m5,e1m6,e1m7,e1m8"
CAMPAIGN_MAPS = (   # n64-pack.md 5: the 69 maps of the extract less BB9
    "e1m1,e1m2,e1m3,e1m4,e1m5,e1m6,e1m7,e1m8,"
    "e2m1,e2m2,e2m3,e2m4,e2m5,e2m6,e2m7,e2m8,e2m9,e3m1,e3m2,e3m4,e3m5,e3m7,e3m3,e3m6,"
    "e3m8,e4m1,e4m2,e4m3,e4m5,e4m6,e4m8,e4m7,e4m9,e4m4,bb2,bb3,bb4,bb1,bb5,bb6,bb7,bb8,"
    "e6m1,e6m3,e6m8,e6m2,e6m4,e6m9,e6m5,e6m6,e6m7,dm1,dm2,dm3,cp01,cp02,cp03,cp04,"
    "cp05,cp06,cp07,cp08,cp09,cpbb01,cpbb02,cpbb03,cpbb04,cpsl")
REGISTERED = ["blood.rff", "sounds.rff", "gui.rff", "blood.ini", "surface.dat", "tables.dat", "voxel.dat",
              "cryptic/cryptic.ini", *(f"tiles{n:03d}.art" for n in range(18)),
              *(f"blood{t:02d}.ogg" for t in range(2, 10))]
SHARE_ART = "share000.art"


def files(root):
    """Lower-case relative names of every file below root."""
    return {p.relative_to(root).as_posix().lower() for p in root.rglob("*") if p.is_file()}


def data_set(path):
    """('shareware' | 'registered', data directory or None for the installer)."""
    if path.is_file():
        return "shareware", None
    if not path.is_dir():
        raise SystemExit(f"build: --input {path} is neither the installer nor a data directory")
    names = files(path)
    if SHARE_ART in names:
        return "shareware", path
    missing = [n for n in REGISTERED if n not in names]
    if missing:
        raise SystemExit(f"build: {path} is not a Blood 1.21 data directory (missing {', '.join(missing)}; "
                         "layout in tools/build.py --help)")
    if shutil.which("ffmpeg") is None:
        raise SystemExit("build: the registered data's music needs ffmpeg on PATH")
    return "registered", path


def step(argv, dry_run, **kw):
    print("+", shlex.join(map(str, argv)), flush=True)
    if not dry_run:
        subprocess.run([str(a) for a in argv], check=True, cwd=ROOT, **kw)


def cook_python(venv, dry_run):
    """The venv's interpreter with the pinned packages installed (made or
    brought up to date when its copy of the requirements differs)."""
    python = venv / "bin/python"
    stamp = venv / REQUIREMENTS.name
    want = REQUIREMENTS.read_text()
    if stamp.is_file() and stamp.read_text() == want:
        return python
    if not python.exists():
        step([sys.executable, "-m", "venv", venv], dry_run)
    step([python, "-m", "pip", "install", "--quiet", "--require-hashes", "--no-deps", "-r", REQUIREMENTS], dry_run)
    if not dry_run:
        stamp.write_text(want)
    return python


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--input", type=pathlib.Path, required=True, help="installer, shareware or Blood 1.21 directory")
    ap.add_argument("--out", type=pathlib.Path, required=True, help="the ROM to write")
    ap.add_argument("--build-dir", type=pathlib.Path, default=WORK / "builds/rom")
    ap.add_argument("--n64-inst", type=pathlib.Path, help="SDK prefix (default: $N64_INST, else the Makefile's)")
    ap.add_argument("--n64-gccprefix", type=pathlib.Path,
                    help="toolchain prefix (default: $N64_GCCPREFIX, else the Makefile's)")
    python = ap.add_mutually_exclusive_group()
    python.add_argument("--venv", type=pathlib.Path, default=WORK / "venv-cook",
                        help="the cook's venv, made from tools/requirements-cook.txt (default $B64_WORK/venv-cook)")
    python.add_argument("--python", type=pathlib.Path, help="cook with this interpreter, not the pinned venv")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--dry-run", action="store_true", help="print the steps without running them")
    ns = ap.parse_args(argv)
    if ns.jobs < 1:
        ap.error("--jobs must be positive")
    kind, data = data_set(ns.input.resolve())
    build = ns.build_dir.resolve()
    pack = build / "blood.pack"
    if data is None:
        data = build / "shareware"
        print(f"+ unpack {ns.input} -> {data}", flush=True)
        if not ns.dry_run:
            try:
                unpacked = shareware.unpack(ns.input.read_bytes())
            except (OSError, ValueError) as error:
                raise SystemExit(f"build: {error}")
            for name, blob in sorted(unpacked.items()):
                shareware.write(data / name, blob)
    env = dict(os.environ)
    env.pop("MAKEFLAGS", None)
    extra = dict(COOK_ENV)
    if ns.python is None:
        extra["B64_CONTENT"] = str(ns.venv.absolute() / "content")
    cook = [ns.python or cook_python(ns.venv.absolute(), ns.dry_run), "-m", "tools.cook.n64_pack", "--data", data]
    cook += (["--data-set", "shareware", "--maps", SHAREWARE_MAPS] if kind == "shareware" else
             ["--maps", CAMPAIGN_MAPS])
    cook += ["--tiles", "all", "--game", "--sound", "--ui", "-o", pack]
    print("+ export", " ".join(f"{k}={v}" for k, v in sorted(extra.items())), flush=True)
    step(cook, ns.dry_run, env=dict(env, **extra))
    make = ["make", f"-j{ns.jobs}", "rom", f"BUILD_DIR={build / 'rom'}", f"B64_PACK={pack}", "B64_GAME=blood",
            "B64_TEST=0", "ROUTE_PAD=4096", "SCENE=test/scenes/cart-blood.route"]
    if ns.n64_inst:
        make.append(f"N64_INST={ns.n64_inst.resolve()}")
    if ns.n64_gccprefix:
        make.append(f"N64_GCCPREFIX={ns.n64_gccprefix.resolve()}")
    step(make, ns.dry_run, env=env)
    print(f"+ cp {build / 'rom/build64.z64'} {ns.out}", flush=True)
    if not ns.dry_run:
        ns.out.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(build / "rom/build64.z64", ns.out)
        print(f"build: {kind} ROM {ns.out} ({ns.out.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
