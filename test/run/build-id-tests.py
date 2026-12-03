# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054.
"""Content identity controls; synthetic tool bytes are not compilation evidence."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
ROOT = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="b64-build-id-", dir=os.environ.get("TMPDIR")) as tmp:
    root = Path(tmp) / "source"
    tool = root / "test/run/build-id.py"
    tool.parent.mkdir(parents=True)
    shutil.copyfile(ROOT / "test/run/build-id.py", tool)
    sources = [root / "Makefile", root / "engine/probe.c", root / "engine/code/units.py", root / "tools/routec/routec.py"]
    for path in sources:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("# synthetic identity fixture\n")
    prefix = Path(tmp) / "toolchain"
    (prefix / "bin").mkdir(parents=True)
    cc1 = prefix / "cc1"
    cc1.write_bytes(b"synthetic compiler body")
    gcc = prefix / "bin/mips64-elf-gcc"
    gcc.write_text("#!/bin/sh\nprintf '%s\\n' '" + str(cc1) + "'\n")
    gcc.chmod(0o755)
    assembler = prefix / "bin/mips64-elf-as"
    linker = prefix / "bin/mips64-elf-ld"
    assembler.write_bytes(b"synthetic assembler")
    linker.write_bytes(b"synthetic linker")
    out = Path(tmp) / "build_id.h"
    command = [sys.executable, tool, "--toolchain-prefix", prefix, "-o", out]
    def identity():
        subprocess.run(command, check=True)
        return out.read_bytes()
    previous = identity()
    stamp = out.stat().st_mtime_ns
    assert identity() == previous and out.stat().st_mtime_ns == stamp
    for path in [*sources, cc1, assembler, linker, gcc, tool]:
        path.write_bytes(path.read_bytes() + b"\n")
        current = identity()
        assert current != previous, str(path)
        previous = current
    print("build-id PASS: stable content/mtime; C/Makefile/unit/route generators/compiler/assembler/linker/identity-generator changes detected")
