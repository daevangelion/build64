# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054 (its fmt, log-burst and unwind host tests).
"""Standalone -m32 host tests of engine/core: the integer formatter against
libc (and its refusals), the log ring under a burst, the bounded MIPS
unwinder on synthetic prologs."""
import importlib.util
import os
import shlex
import sys
from pathlib import Path
sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("scene", ROOT / "test/run/scene.py")
scene = importlib.util.module_from_spec(spec)
spec.loader.exec_module(scene)
build = Path(os.environ["BUILD_DIR"]).resolve() / "core-tests"
build.mkdir(parents=True, exist_ok=True)
cc = shlex.split(os.environ.get("HOST_CC", "cc"))
for name, sources in (("fmt", ["engine/core/fmt.c", "engine/test/fmt-test.c"]),
                      ("log", ["engine/core/fmt.c", "engine/core/log.c", "engine/test/log-burst-test.c"]),
                      ("unwind", ["engine/core/unwind.c", "engine/test/unwind-test.c"])):
    scene.command([*cc, "-m32", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-I", ROOT, "-I", ROOT / "include",
                   *[ROOT / source for source in sources], "-o", build / name], build / (name + "-build.log"), timeout=60)
    scene.command([build / name], build / (name + ".log"), timeout=10)
    print((build / (name + ".log")).read_text().strip())
