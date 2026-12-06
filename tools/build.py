#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build a Blood or Shadow Warrior shareware cart ROM in one command (docs/BUILDING.md).

    python3 tools/build.py --input PATH --out ROM [--build-dir DIR]
        [--n64-inst DIR] [--n64-gccprefix DIR] [--venv DIR | --python PY]
        [--sw-derived DIR] [--jobs N] [--dry-run]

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
  - the Shadow Warrior shareware v1.2 archive (3dsw12.zip, checked by
    SHA-256 and unpacked without running anything:
    tools/cook/shadow/shareware.py);
  - a directory holding its SW.GRP and SW.RTS (each checked by SHA-256).

The pack is cooked exactly as test/run/ship.sh cooks it, with its maps'
static lists (--lists, docs/formats/n64-pack.md 7): shareware, its eight
maps, to BUILD/shareware.pack (ship.sh shareware); registered, the
campaign's 68 maps (test/run/campaign.py MAPS, --art effect=rows:1) to
BUILD/campaign.pack (ship.sh campaign). Then the shipping ROM is linked
(make rom B64_GAME=blood B64_TEST=0 ROUTE_PAD=4096
SCENE=test/scenes/cart-blood.route) in BUILD/rom, its code-frame fit proof
run (make codefit: every map of the pack started on the same build's host,
tools/cook/codefit.py; a map that cannot fit stops the build) and the ROM
copied to ROM. The
ROM's file table records the pack's file name, so the same commit,
toolchain, SDK and data give the same ROM bytes as ship.sh.
Its ELF is archived as $B64_WORK/elf/<build id>.elf (tools/fatal/archive.py),
where tools/fatal/decode.py finds it from a fatal screen's QR code.

The Shadow Warrior shareware is cooked by tools/cook/shadow/cart.py
--cart sw-shareware --lists --ui (its 4 maps, no music, the front end's UI
section) to
BUILD/sw-shareware.pack and linked with B64_GAME=sw and
SCENE=test/scenes/cart-sw.route, the same ROUTE_PAD, codefit and ELF
archive. Its palette swaps (palookup.bin, transluc.bin) are the game's own
tables: made from the archive's SW.GRP by the game's palette setup on the
host (make sw-derived, in BUILD/sw-derived) unless --sw-derived DIR gives
them; checked by SHA-256 either way.

The lists are baked by the engine's host build (make host BAKE_COOK=1,
tools/cook/n64_lists.py, in a scratch directory of the cook's caches): it
links the cart first, so the SDK and toolchain are needed before the cook,
and it compiles with $HOST_CC -m32 (default cc; Debian/Ubuntu package
gcc-multilib), which is checked before anything runs.

The cook runs in ship.sh's venv (tools/cook/venv.py: the pinned packages
of tools/requirements-cook.txt, made on first use, default $B64_COOK_VENV,
else $B64_WORK/venv-cook; one fixed OpenBLAS kernel; its caches in
VENV/content): the tile encoder's float results depend on the numpy and
BLAS build, and the caches do not record it. --python cooks with another
interpreter and the default caches instead (its packs can differ in the
tile bytes).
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
sys.path.insert(1, str(ROOT / "test/run"))
import campaign                                     # noqa: E402
from tools.cook import WORK                         # noqa: E402
from tools.cook import venv                         # noqa: E402
from tools.cook.blood import shareware              # noqa: E402
from tools.cook.shadow import shareware as sw_shareware     # noqa: E402

# test/run/ship.sh's cook of each data set: (pack name, n64_pack arguments)
COOK = {"shareware": ("shareware", ["--data-set", "shareware", "--maps", ",".join(campaign.SHAREWARE_MAPS)]),
        "registered": ("campaign", ["--maps", ",".join(campaign.MAPS), "--art", campaign.EFFECT_ART])}
SW_SHAREWARE = "sw-shareware"       # the Shadow Warrior shareware cart (tools/cook/shadow/cart.py)
ROUTES = {"blood": "test/scenes/cart-blood.route", "sw": "test/scenes/cart-sw.route"}   # the shipping scene by game
REGISTERED = ["blood.rff", "sounds.rff", "gui.rff", "blood.ini", "surface.dat", "tables.dat", "voxel.dat",
              "cryptic/cryptic.ini", *(f"tiles{n:03d}.art" for n in range(18)),
              *(f"blood{t:02d}.ogg" for t in range(2, 10))]
SHARE_ART = "share000.art"
WORK_ELF = WORK / "elf"


def files(root):
    """Lower-case relative names of every file below root."""
    return {p.relative_to(root).as_posix().lower() for p in root.rglob("*") if p.is_file()}


def data_set(path):
    """('shareware' | 'registered' | 'sw-shareware', data directory or None
    for the installer or archive)."""
    if path.is_file():
        return (SW_SHAREWARE if path.stat().st_size == sw_shareware.SIZE else "shareware"), None
    if not path.is_dir():
        raise SystemExit(f"build: --input {path} is neither an installer, an archive nor a data directory")
    names = files(path)
    if "sw.grp" in names:
        return SW_SHAREWARE, path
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


def check_host_cc(build, env, dry_run):
    """Fail early unless $HOST_CC -m32 links a C program: the lists cook's
    host build needs it."""
    cc = shlex.split(env.get("HOST_CC", "cc"))
    probe = build / "m32-probe"
    argv = [*cc, "-m32", "-x", "c", "-", "-o", str(probe)]
    print("+", shlex.join(argv), "<<< 'int main(void) { return 0; }'", flush=True)
    if dry_run:
        return
    build.mkdir(parents=True, exist_ok=True)
    try:
        run = subprocess.run(argv, input="int main(void) { return 0; }\n", text=True, capture_output=True, env=env)
        why = run.stderr.strip().splitlines()[:1] if run.returncode else None
    except OSError as error:
        why = [str(error)]
    probe.unlink(missing_ok=True)
    if why is not None:
        raise SystemExit(f"build: `{shlex.join(argv[:-5])}` cannot build a 32-bit x86 program ({' '.join(why) or 'failed'}). "
                         "The pack's static lists are baked by the engine's host build, which compiles with -m32: "
                         "install gcc-multilib (Debian/Ubuntu: sudo apt install gcc-multilib) or set HOST_CC to a "
                         "compiler that can.")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--input", type=pathlib.Path, required=True, help="installer, shareware or Blood 1.21 directory")
    ap.add_argument("--out", type=pathlib.Path, required=True, help="the ROM to write")
    ap.add_argument("--build-dir", type=pathlib.Path, default=WORK / "builds/rom")
    ap.add_argument("--n64-inst", type=pathlib.Path, help="SDK prefix (default: $N64_INST, else the Makefile's)")
    ap.add_argument("--n64-gccprefix", type=pathlib.Path,
                    help="toolchain prefix (default: $N64_GCCPREFIX, else the Makefile's)")
    python = ap.add_mutually_exclusive_group()
    python.add_argument("--venv", type=pathlib.Path, default=venv.DEFAULT,
                        help="the cook's venv, made from tools/requirements-cook.txt "
                             "(default $B64_COOK_VENV, else $B64_WORK/venv-cook)")
    python.add_argument("--python", type=pathlib.Path, help="cook with this interpreter, not the pinned venv")
    ap.add_argument("--sw-derived", type=pathlib.Path,
                    help="Shadow Warrior: a directory holding palookup.bin "
                         "(default: made from the GRP by make sw-derived in BUILD/sw-derived)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--dry-run", action="store_true", help="print the steps without running them")
    ns = ap.parse_args(argv)
    if ns.jobs < 1:
        ap.error("--jobs must be positive")
    kind, data = data_set(ns.input.resolve())
    build = ns.build_dir.resolve()
    game = "sw" if kind == SW_SHAREWARE else "blood"
    if not (ROOT / ROUTES[game]).is_file():
        raise SystemExit(f"build: the {game} cart's shipping scene {ROUTES[game]} is not in this tree")
    if kind == SW_SHAREWARE and ns.sw_derived and not (ns.sw_derived / "palookup.bin").is_file():
        raise SystemExit(f"build: the Shadow Warrior palette swaps need {ns.sw_derived / 'palookup.bin'} (--sw-derived)")
    name, args = COOK[kind] if kind in COOK else (SW_SHAREWARE, None)
    pack = build / f"{name}.pack"
    env = dict(os.environ)
    # what test/run/ship.sh leaves out of its make: the builds' variables come from the command lines below
    for name in ("MAKEFLAGS", "SCENE", "ROUTE_PAD", "B64_PACK", "B64_GAME", "B64_TEST"):
        env.pop(name, None)
    if ns.n64_inst:
        env["N64_INST"] = str(ns.n64_inst.resolve())
    if ns.n64_gccprefix:
        env["N64_GCCPREFIX"] = str(ns.n64_gccprefix.resolve())
    check_host_cc(build, env, ns.dry_run)
    if data is None:
        unpacker = sw_shareware if kind == SW_SHAREWARE else shareware
        data = build / ("sw-shareware" if kind == SW_SHAREWARE else "shareware")
        print(f"+ unpack {ns.input} -> {data}", flush=True)
        if not ns.dry_run:
            try:
                unpacked = unpacker.unpack(ns.input.read_bytes())
            except (OSError, ValueError) as error:
                raise SystemExit(f"build: {error}")
            for file, blob in sorted(unpacked.items()):
                shareware.write(data / file, blob)
    extra = dict(venv.BLAS) if ns.python else venv.settings(ns.venv)
    if kind == SW_SHAREWARE:
        derived = ns.sw_derived
        if derived is None:
            # the game's own palette setup on the host, over the data's SW.GRP (game/sw/module.mk)
            derived = build / "sw-derived"
            grp = next((p for p in sorted(data.iterdir()) if p.name.lower() == "sw.grp"), data / "SW.GRP") \
                if data.is_dir() else data / "SW.GRP"
            step(["make", "sw-derived", f"BUILD_DIR={build / 'sw-derived-host'}", f"OUT={derived}", f"SW_GRP={grp}"],
                 ns.dry_run, env=env)
        cook = [ns.python or venv.python(ns.venv, ns.dry_run), "-m", "tools.cook.shadow.cart", "--cart", SW_SHAREWARE,
                "--data", data, "--derived", derived.resolve(), "--lists", "--ui", "--jobs", ns.jobs, "-o", pack]
    else:
        cook = [ns.python or venv.python(ns.venv, ns.dry_run), "-m", "tools.cook.n64_pack", "--data", data, *args]
        cook += ["--game", "--tiles", "all", "--sound", "--ui", "--lists", "-o", pack]
    shown = dict(extra, **{k: env[k] for k in ("N64_INST", "N64_GCCPREFIX") if k in env})
    print("+ export", " ".join(f"{k}={v}" for k, v in sorted(shown.items())), flush=True)
    step(cook, ns.dry_run, env=dict(env, **extra))
    make = ["make", f"-j{ns.jobs}", "rom", "codefit", f"BUILD_DIR={build / 'rom'}", f"B64_PACK={pack}", f"B64_GAME={game}",
            "B64_TEST=0", "ROUTE_PAD=4096", f"SCENE={ROUTES[game]}"]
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
    # The fatal screen's ELF archive: tools/fatal/decode.py finds the ELF by the QR record's build id.
    step([sys.executable, "tools/fatal/archive.py", build / "rom/build64.elf", "--dir", WORK_ELF], ns.dry_run)
    return 0


if __name__ == "__main__":
    sys.exit(main())
