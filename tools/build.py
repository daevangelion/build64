#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build a Blood, Shadow Warrior or Duke Nukem 3D cart ROM in one command
(docs/BUILDING.md).

    python3 tools/build.py --input PATH --out ROM [--build-dir DIR]
        [--game sw|td|wt] [--n64-inst DIR] [--n64-gccprefix DIR] [--venv DIR | --python PY]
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
  - a directory holding its SW.GRP and SW.RTS (each checked by SHA-256);
  - a registered Shadow Warrior directory (Shadow Warrior Complete):
    SW.GRP, SW.RTS, WT.GRP, dragon/ (Twin Dragon) and the CD audio tracks
    2..14 as music/Track02.ogg..Track14.ogg (names in any case). --game
    picks its cart: sw Shadow Warrior (SW.GRP), td Twin Dragon (SW.GRP and
    dragon/ with its TILES021..023.ART), wt Wanton Destruction (WT.GRP);
    each also needs SW.RTS and the music; default sw when the directory has
    SW.GRP, else wt. Its music needs ffmpeg.
  - the pinned Duke Nukem 3D 1.3d shareware archive (3dduke13.zip);
  - a Duke Nukem 3D 1.3d shareware or Atomic Edition directory holding
    DUKE3D.GRP (any case; checked by SHA-256 by the cook).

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

A registered Shadow Warrior cart is cooked by tools/cook/shadow/cart.py
--cart sw|td|wt --lists --ui (every map of the game, the 13 tracks, the
front end's UI section) to BUILD/CART.pack, over BUILD/sw-data (links named
as the cook opens them to the directory's files) and the palette swaps made
from the cart's GRP (WT.GRP for wt, else SW.GRP) as above, and linked with
B64_GAME=sw and SCENE=test/scenes/cart-sw.route (sw) or
test/scenes/cart-tdwt.route (td, wt), the same ROUTE_PAD, codefit and ELF
archive.

The Duke Nukem 3D cart (architecture D30): the game's CON compiler builds
the compiled scripts from the GRP on the host (make duke-con, in
BUILD/duke-con: con.bin and con-names.txt, docs/specs/duke-cook.md 4), then
tools/cook/duke/cart.py --con-dir BUILD/duke-con --lists --ui --complete
cooks BUILD/duke.pack over BUILD/duke-data (links named as the cook opens
them) and refuses any pack that lacks a shipping section (the CON image,
the MIDI songs and bank, the UI, every map's lists); it is linked with
B64_GAME=duke and SCENE=test/scenes/cart-duke.route, the same ROUTE_PAD,
codefit and ELF archive.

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
from tools.cook.duke import shareware as duke_shareware     # noqa: E402
from tools.cook.shadow import shareware as sw_shareware     # noqa: E402

# test/run/ship.sh's cook of each data set: (pack name, n64_pack arguments)
COOK = {"shareware": ("shareware", ["--data-set", "shareware", "--maps", ",".join(campaign.SHAREWARE_MAPS)]),
        "registered": ("campaign", ["--maps", ",".join(campaign.MAPS), "--art", campaign.EFFECT_ART])}
SW_SHAREWARE = "sw-shareware"       # the Shadow Warrior shareware cart (tools/cook/shadow/cart.py)
SW_CARTS = ("sw", "td", "wt")       # the registered Shadow Warrior carts (cart.py --cart, build.py --game)
ROUTES = {"shareware": "test/scenes/cart-blood.route", "registered": "test/scenes/cart-blood.route",
          SW_SHAREWARE: "test/scenes/cart-sw.route", "sw": "test/scenes/cart-sw.route",
          "td": "test/scenes/cart-tdwt.route", "wt": "test/scenes/cart-tdwt.route"}    # the shipping scene by cart
REGISTERED = ["blood.rff", "sounds.rff", "gui.rff", "blood.ini", "surface.dat", "tables.dat", "voxel.dat",
              "cryptic/cryptic.ini", *(f"tiles{n:03d}.art" for n in range(18)),
              *(f"blood{t:02d}.ogg" for t in range(2, 10))]
SHARE_ART = "share000.art"
# What each registered Shadow Warrior cart reads (tools/cook/shadow/source.py: the game's layers, the taunts,
# the 13 CD tracks), lower case, and the names the cook opens the top-level files by.
SW_TRACKS = [f"music/track{t:02d}.ogg" for t in range(2, 15)]
SW_FILES = {"sw": ["sw.grp", "sw.rts", *SW_TRACKS],
            "td": ["sw.grp", *(f"dragon/tiles{n:03d}.art" for n in (21, 22, 23)), "sw.rts", *SW_TRACKS],
            "wt": ["wt.grp", "sw.rts", *SW_TRACKS]}
SW_NAMES = {"sw.grp": "SW.GRP", "wt.grp": "WT.GRP", "sw.rts": "SW.RTS", "dragon": "dragon", "music": "music"}
SW_TITLES = {"sw": "Shadow Warrior", "td": "Twin Dragon", "wt": "Wanton Destruction"}
DUKE = "duke"                       # the Duke Nukem 3D cart (tools/cook/duke/cart.py)
ROUTES[DUKE] = "test/scenes/cart-duke.route"
# What the Duke cart reads (tools/cook/duke/source.py), lower case, and the names it opens them by.
DUKE_NAMES = {duke_shareware.GRP.lower(): duke_shareware.GRP}
WORK_ELF = WORK / "elf"


def files(root):
    """Lower-case relative names of every file below root (links to
    directories followed)."""
    return {(pathlib.Path(top) / f).relative_to(root).as_posix().lower()
            for top, _, names in os.walk(root, followlinks=True) for f in names if os.path.isfile(pathlib.Path(top) / f)}


def data_set(path, game=None):
    """('shareware' | 'registered' | 'sw-shareware' | 'sw' | 'td' | 'wt' | 'duke',
    data directory or None for the installer or archive); game: --game."""
    if path.is_file():
        if path.name.lower() == duke_shareware.ARCHIVE or path.stat().st_size == duke_shareware.SIZE:
            if game:
                raise SystemExit(f"build: --game picks a Shadow Warrior cart; {path} is Duke Nukem 3D data")
            return DUKE, None
        kind = SW_SHAREWARE if path.stat().st_size == sw_shareware.SIZE else "shareware"
        if game and kind != SW_SHAREWARE:
            raise SystemExit(f"build: --game picks a Shadow Warrior cart; {path} is not Shadow Warrior data")
        if game not in (None, "sw"):
            raise SystemExit(f"build: {path} is the Shadow Warrior shareware, the game sw only (--game {game})")
        return kind, None
    if not path.is_dir():
        raise SystemExit(f"build: --input {path} is neither an installer, an archive nor a data directory")
    names = files(path)
    if duke_shareware.GRP.lower() in names:
        if game:
            raise SystemExit(f"build: --game picks a Shadow Warrior cart; {path} is Duke Nukem 3D data")
        return DUKE, path
    if game or "sw.grp" in names or "wt.grp" in names:
        grp = next((p for p in path.iterdir() if p.name.lower() == "sw.grp"), None)
        if grp is not None and grp.stat().st_size == sw_shareware.FILES["SW.GRP"][0]:
            if game not in (None, "sw"):
                raise SystemExit(f"build: {path} holds the Shadow Warrior shareware, the game sw only (--game {game})")
            return SW_SHAREWARE, path
        kind = game or ("sw" if "sw.grp" in names else "wt")
        missing = [n for n in SW_FILES[kind] if n not in names]
        if missing:
            raise SystemExit(f"build: {path} cannot make the {SW_TITLES[kind]} cart (--game {kind}): missing "
                             f"{', '.join(missing)} (layout in tools/build.py --help)")
        if shutil.which("ffmpeg") is None:
            raise SystemExit("build: the Shadow Warrior music needs ffmpeg on PATH")
        return kind, path
    if SHARE_ART in names:
        return "shareware", path
    missing = [n for n in REGISTERED if n not in names]
    if missing:
        raise SystemExit(f"build: {path} is not a Blood 1.21 data directory (missing {', '.join(missing)}; "
                         "layout in tools/build.py --help)")
    if shutil.which("ffmpeg") is None:
        raise SystemExit("build: the registered data's music needs ffmpeg on PATH")
    return "registered", path


def stage(data, stage, dry_run, names=SW_NAMES):
    """stage with links named as the cook opens them (names: SW_NAMES for
    tools/cook/shadow/source.py, DUKE_NAMES for tools/cook/duke/source.py)
    to the data directory's files, whose names may be in any case."""
    print(f"+ link {data} -> {stage}", flush=True)
    if dry_run:
        return
    shutil.rmtree(stage, ignore_errors=True)        # links only: their targets stay
    stage.mkdir(parents=True)
    for p in sorted(data.iterdir()):
        name = names.get(p.name.lower())
        if name is not None:
            (stage / name).symlink_to(p)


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
    ap.add_argument("--input", type=pathlib.Path, required=True,
                    help="installer, archive, shareware, Blood 1.21, Shadow Warrior or Duke Nukem 3D directory")
    ap.add_argument("--out", type=pathlib.Path, required=True, help="the ROM to write")
    ap.add_argument("--game", choices=SW_CARTS,
                    help="Shadow Warrior's cart: sw, td (Twin Dragon) or wt (Wanton Destruction) "
                         "(default: sw when the directory has SW.GRP, else wt)")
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
    kind, data = data_set(ns.input.resolve(), ns.game)
    build = ns.build_dir.resolve()
    shadow = kind == SW_SHAREWARE or kind in SW_CARTS
    game = "sw" if shadow else DUKE if kind == DUKE else "blood"
    if not (ROOT / ROUTES[kind]).is_file():
        raise SystemExit(f"build: the {kind} cart's shipping scene {ROUTES[kind]} is not in this tree")
    if shadow and ns.sw_derived and not (ns.sw_derived / "palookup.bin").is_file():
        raise SystemExit(f"build: the Shadow Warrior palette swaps need {ns.sw_derived / 'palookup.bin'} (--sw-derived)")
    name, args = COOK[kind] if kind in COOK else (kind, None)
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
        unpacker = {DUKE: duke_shareware, SW_SHAREWARE: sw_shareware, "shareware": shareware}[kind]
        data = build / ("duke-shareware" if kind == DUKE else kind)
        print(f"+ unpack {ns.input} -> {data}", flush=True)
        if not ns.dry_run:
            try:
                unpacked = unpacker.unpack(ns.input.read_bytes())
            except (OSError, ValueError) as error:
                raise SystemExit(f"build: {error}")
            for file, blob in sorted(unpacked.items()):
                shareware.write(data / file, blob)
    extra = dict(venv.BLAS) if ns.python else venv.settings(ns.venv)
    if kind in SW_CARTS:
        stage(data, build / "sw-data", ns.dry_run)
        data = build / "sw-data"
    if kind == DUKE:
        stage(data, build / "duke-data", ns.dry_run, DUKE_NAMES)
        data = build / "duke-data"
    if shadow:
        derived = ns.sw_derived
        if derived is None:
            # the game's own palette setup on the host, over the cart's GRP (game/sw/module.mk)
            derived = build / "sw-derived"
            want = "wt.grp" if kind == "wt" else "sw.grp"
            grp = next((p for p in sorted(data.iterdir()) if p.name.lower() == want), data / want.upper()) \
                if data.is_dir() else data / want.upper()
            step(["make", "sw-derived", f"BUILD_DIR={build / 'sw-derived-host'}", f"OUT={derived}", f"SW_GRP={grp}"],
                 ns.dry_run, env=env)
        cook = [ns.python or venv.python(ns.venv, ns.dry_run), "-m", "tools.cook.shadow.cart", "--cart", kind,
                "--data", data, "--derived", derived.resolve(), "--lists", "--ui", "--jobs", ns.jobs, "-o", pack]
    elif kind == DUKE:
        # the game's CON compiler on the host over the GRP (duke-cook.md 4), then the cart
        con = build / "duke-con"
        step(["make", "duke-con", f"BUILD_DIR={build / 'duke-con-host'}", f"OUT={con}",
              f"DUKE_GRP={data / duke_shareware.GRP}"], ns.dry_run, env=env)
        cook = [ns.python or venv.python(ns.venv, ns.dry_run), "-m", "tools.cook.duke.cart", "--data", data,
                "--con-dir", con, "--lists", "--ui", "--complete", "--jobs", ns.jobs,
                "--report", build / "duke.json", "-o", pack]
    else:
        cook = [ns.python or venv.python(ns.venv, ns.dry_run), "-m", "tools.cook.n64_pack", "--data", data, *args]
        cook += ["--game", "--tiles", "all", "--sound", "--ui", "--lists", "-o", pack]
    shown = dict(extra, **{k: env[k] for k in ("N64_INST", "N64_GCCPREFIX") if k in env})
    print("+ export", " ".join(f"{k}={v}" for k, v in sorted(shown.items())), flush=True)
    step(cook, ns.dry_run, env=dict(env, **extra))
    make = ["make", f"-j{ns.jobs}", "rom", "codefit", f"BUILD_DIR={build / 'rom'}", f"B64_PACK={pack}", f"B64_GAME={game}",
            "B64_TEST=0", "ROUTE_PAD=4096", f"SCENE={ROUTES[kind]}"]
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
