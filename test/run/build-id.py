#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054 (originally ac3n64 04134cc).
"""Source-content identity: the build flag, the cross toolchain's binaries and
every source, generator, makefile and linker script that shapes the image."""
import argparse
import hashlib
import pathlib
import subprocess
ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument("-o", required=True)
ap.add_argument("--test", choices=("0", "1"), default="0")
ap.add_argument("--scene-test-source", action="append", default=[])
ap.add_argument("--toolchain-prefix", required=True)
args = ap.parse_args()
root = pathlib.Path(__file__).resolve().parents[2]
hash_ = hashlib.sha256()
hash_.update(f"B64_TEST={args.test}".encode())
for source in sorted(args.scene_test_source):
    hash_.update(b"SCENE_TEST_SOURCE=" + source.encode() + b"\0")
prefix = pathlib.Path(args.toolchain_prefix)
cc = prefix / "bin/mips64-elf-gcc"
cc1 = pathlib.Path(subprocess.check_output([cc, "-print-prog-name=cc1"], text=True).strip())
for name, binary in (("gcc", cc), ("cc1", cc1),
                     ("as", prefix / "bin/mips64-elf-as"),
                     ("ld", prefix / "bin/mips64-elf-ld")):
    with binary.open("rb") as source:
        hash_.update(b"TOOLCHAIN:" + name.encode() + b"\0" +
                     hashlib.file_digest(source, "sha256").digest())
paths = [root / "Makefile"]
for directory in ("engine", "plat", "game", "include/b64", "tools"):
    paths.extend(p for p in (root / directory).rglob("*") if p.suffix in (".c", ".h", ".S", ".def", ".mk", ".py", ".ld"))
paths.append(pathlib.Path(__file__).resolve())
for path in sorted(paths):
    hash_.update(str(path.relative_to(root)).encode() + b"\0" + path.read_bytes())
text = f'#define B64_TEST {args.test}\n#define B64_BUILD_ID "{hash_.hexdigest()[:12].upper()}"\n'
out = pathlib.Path(args.o)
out.parent.mkdir(parents=True, exist_ok=True)
if not out.exists() or out.read_text() != text:
    out.write_text(text)
