# SPDX-License-Identifier: MIT
"""The shipping cooks' interpreter (docs/BUILDING.md 5): a venv with the
pinned packages of tools/requirements-cook.txt (made on first use, default
$B64_COOK_VENV, else $B64_WORK/venv-cook), one fixed OpenBLAS kernel
(OPENBLAS_CORETYPE=Haswell, one thread) and its own caches
(B64_CONTENT=VENV/content). The tile
encoder's float results depend on the numpy and BLAS build and the caches
do not record it, so tools/build.py and test/run/ship.sh both cook here and
give the same packs.

    python3 -m tools.cook.venv [--venv DIR]

makes or updates the venv and prints the `env` arguments of a cook, one per
line: the settings, then the interpreter (test/run/ship.sh)."""
import argparse
import os
import pathlib
import shlex
import subprocess
import sys

from . import WORK

ROOT = pathlib.Path(__file__).resolve().parents[2]
REQUIREMENTS = ROOT / "tools/requirements-cook.txt"
DEFAULT = pathlib.Path(os.environ.get("B64_COOK_VENV", WORK / "venv-cook"))
BLAS = {"OPENBLAS_CORETYPE": "Haswell", "OPENBLAS_NUM_THREADS": "1"}


def settings(venv):
    """The environment of a cook in `venv`."""
    return dict(BLAS, B64_CONTENT=str(pathlib.Path(venv).absolute() / "content"))


def python(venv, dry_run=False, log=sys.stdout):
    """The venv's interpreter with the pinned packages installed (made or
    brought up to date when its copy of the requirements differs); the
    commands are echoed to `log`."""
    venv = pathlib.Path(venv).absolute()
    interpreter = venv / "bin/python"
    stamp = venv / REQUIREMENTS.name
    want = REQUIREMENTS.read_text()
    if stamp.is_file() and stamp.read_text() == want:
        return interpreter
    steps = [] if interpreter.exists() else [[sys.executable, "-m", "venv", venv]]
    steps.append([interpreter, "-m", "pip", "install", "--quiet", "--require-hashes", "--no-deps", "-r", REQUIREMENTS])
    for argv in steps:
        print("+", shlex.join(map(str, argv)), file=log, flush=True)
        if not dry_run:
            subprocess.run([str(a) for a in argv], check=True, cwd=ROOT, stdout=log)
    if not dry_run:
        stamp.write_text(want)
    return interpreter


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--venv", type=pathlib.Path, default=DEFAULT,
                    help="the venv (default $B64_COOK_VENV, else $B64_WORK/venv-cook)")
    ns = ap.parse_args(argv)
    interpreter = python(ns.venv, log=sys.stderr)
    for key, value in sorted(settings(ns.venv).items()):
        print(f"{key}={value}")
    print(interpreter)
    return 0


if __name__ == "__main__":
    sys.exit(main())
