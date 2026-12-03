#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054 plat/n64/build_sdk.py: no tiny3d (architecture
# D4: not linked), no host paths, the pinned toolchain package installed here.
"""The pinned toolchain and SDK (docs/BUILDING.md).

    plat/n64/build_sdk.py toolchain --prefix DIR [--deb FILE]
    plat/n64/build_sdk.py sdk --prefix DIR [--toolchain DIR] [--libdragon REPO] [--jobs N]

toolchain  install libdragon's GCC 16.2.0 package (its toolchain-continuous-
           prerelease asset of 2026-09-15, checked by size and SHA-256;
           downloaded unless --deb names a local copy) into DIR, a new
           directory, and check the compiler's version
sdk        build libdragon (fork daevangelion/libdragon, branch tlbcode, at
           the pinned commit) with the toolchain (default $N64_GCCPREFIX)
           and install it into DIR, a new directory, with MANIFEST.json
           (what `make sdk-check` reads). --libdragon is a clone URL
           (default the fork) or a local repository holding the commit.
           Sources are exported from the commit (git archive) into a scratch
           directory under $TMPDIR; the checkout is never edited.
"""
import argparse
import hashlib
import io
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request

LIBDRAGON_URL = "https://github.com/daevangelion/libdragon"
LIBDRAGON_REV = "dde6197a28aaa26b721685bfd5f2eabd32e89aa5"     # branch tlbcode; Makefile LIBDRAGON_REV
TOOLCHAIN_URL = ("https://github.com/DragonMinded/libdragon/releases/download/"
                 "toolchain-continuous-prerelease/gcc-toolchain-mips64-x86_64.deb")
TOOLCHAIN_SIZE = 105_106_762
TOOLCHAIN_SHA256 = "fac8e6572493a66468b7d45df41b042f90b1a630ec96aa218bd5fb1f320a0a4d"
TOOLCHAIN_ROOT = "opt/libdragon/"       # where the package installs
COMPILER = "mips64-elf-gcc (GCC) 16.2.0"


def run(*args, **kw):
    print("+", " ".join(map(str, args)), flush=True)
    return subprocess.run([str(a) for a in args], check=True, **kw)


def new_dir(path, what):
    if path.exists() and (not path.is_dir() or any(path.iterdir())):
        raise SystemExit(f"build_sdk: {what} {path} exists and is not empty")
    path.mkdir(parents=True, exist_ok=True)


def compiler(toolchain):
    gcc = toolchain / "bin/mips64-elf-gcc"
    line = subprocess.run([gcc, "--version"], check=True, capture_output=True, text=True).stdout.splitlines()[0]
    if line != COMPILER:
        raise SystemExit(f"build_sdk: {gcc} reports {line!r}, expected {COMPILER!r}")
    return line


def deb_data(deb):
    """The data.tar member of a Debian package (an ar archive)."""
    if deb[:8] != b"!<arch>\n":
        raise SystemExit("build_sdk: toolchain package is not an ar archive")
    at = 8
    while at + 60 <= len(deb):
        name = deb[at:at + 16].decode("ascii").strip().rstrip("/")
        size = int(deb[at + 48:at + 58].decode("ascii").strip())
        if name.startswith("data.tar"):
            return deb[at + 60:at + 60 + size]
        at += 60 + size + (size & 1)
    raise SystemExit("build_sdk: toolchain package has no data.tar")


def toolchain(ns):
    if ns.deb:
        deb = ns.deb.read_bytes()
    else:
        print(f"build_sdk: downloading {TOOLCHAIN_URL}", flush=True)
        with urllib.request.urlopen(TOOLCHAIN_URL, timeout=600) as response:
            deb = response.read(TOOLCHAIN_SIZE + 1)
    digest = hashlib.sha256(deb).hexdigest()
    if (len(deb), digest) != (TOOLCHAIN_SIZE, TOOLCHAIN_SHA256):
        raise SystemExit(f"build_sdk: toolchain package {len(deb)} bytes sha256 {digest}, "
                         f"expected {TOOLCHAIN_SIZE} bytes sha256 {TOOLCHAIN_SHA256}")
    new_dir(ns.prefix, "--prefix")
    with tarfile.open(fileobj=io.BytesIO(deb_data(deb))) as tar:
        members = []
        for member in tar.getmembers():
            name = member.name.removeprefix("./")
            if not name.startswith(TOOLCHAIN_ROOT) or name == TOOLCHAIN_ROOT:
                continue
            member.name = name[len(TOOLCHAIN_ROOT):]
            if member.islnk():
                member.linkname = member.linkname.removeprefix("./").removeprefix(TOOLCHAIN_ROOT)
            members.append(member)
        tar.extractall(ns.prefix, members, filter="tar")
    print(f"build_sdk: {compiler(ns.prefix)} in {ns.prefix}", flush=True)


def export(repo, revision, destination):
    """The tree of `revision` from a local repository or a clone URL, via
    git archive (a shallow fetch of the one commit for a URL)."""
    if pathlib.Path(repo).is_dir():
        git = ["git", "-C", repo]
    else:
        bare = destination.parent / "libdragon.git"
        run("git", "init", "-q", "--bare", bare)
        git = ["git", "-C", bare]
        run(*git, "fetch", "-q", "--depth", "1", repo, revision)
    commit = run(*git, "rev-parse", "--verify", revision + "^{commit}", capture_output=True, text=True).stdout.strip()
    if commit != revision:
        raise SystemExit(f"build_sdk: {repo} has {commit} for {revision}")
    destination.mkdir()
    archive = subprocess.Popen([*map(str, git), "archive", revision], stdout=subprocess.PIPE)
    with archive.stdout:
        with tarfile.open(fileobj=archive.stdout, mode="r|") as tar:
            tar.extractall(destination, filter="tar")
        while archive.stdout.read(65536):     # the tar's padding after its end: git blocks until it is read
            pass
    if archive.wait():
        raise SystemExit("build_sdk: git archive failed")


def sdk(ns):
    if ns.toolchain is None:
        raise SystemExit("build_sdk: give --toolchain or set N64_GCCPREFIX")
    if ns.jobs < 1:
        raise SystemExit("build_sdk: --jobs must be positive")
    line = compiler(ns.toolchain)
    new_dir(ns.prefix, "--prefix")
    with tempfile.TemporaryDirectory(prefix="build64-sdk-") as scratch:
        source = pathlib.Path(scratch) / "libdragon"
        export(ns.libdragon, LIBDRAGON_REV, source)
        env = dict(os.environ, N64_INST=str(ns.prefix.resolve()), N64_GCCPREFIX=str(ns.toolchain.resolve()))
        env.pop("MAKEFLAGS", None)
        # libdragon maps its own directory to "libdragon"; the toolchain's
        # headers too, so that the library's debug info (whose file names
        # n64sym puts in a ROM) does not depend on where the toolchain is.
        remap = " ".join(f"-ffile-prefix-map={p}=mips64-toolchain"
                         for p in sorted({str(ns.toolchain.absolute()), str(ns.toolchain.resolve())}))
        run("make", "-C", source, f"-j{ns.jobs}", "install-mk", "libdragon", env=dict(env, CFLAGS=remap, CXXFLAGS=remap))
        run("make", "-C", source, "-j1", "tools", env=env)
        run("make", "-C", source, "install", "tools-install", env=env)
    manifest = dict(package="n64-sdk-build64", libdragon_rev=LIBDRAGON_REV, libdragon=LIBDRAGON_URL, compiler=line)
    (ns.prefix / "MANIFEST.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"build_sdk: installed {ns.prefix}", flush=True)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="step", required=True)
    tc = sub.add_parser("toolchain", help="install the pinned GCC toolchain package")
    tc.add_argument("--prefix", type=pathlib.Path, required=True)
    tc.add_argument("--deb", type=pathlib.Path, help="a local copy of the package")
    tc.set_defaults(step_fn=toolchain)
    lib = sub.add_parser("sdk", help="build and install the pinned libdragon")
    lib.add_argument("--prefix", type=pathlib.Path, default=os.environ.get("N64_INST"),
                     required="N64_INST" not in os.environ)
    lib.add_argument("--toolchain", type=pathlib.Path, default=os.environ.get("N64_GCCPREFIX"))
    lib.add_argument("--libdragon", default=LIBDRAGON_URL, help="clone URL or local repository")
    lib.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    lib.set_defaults(step_fn=sdk)
    ns = ap.parse_args(argv)
    ns.step_fn(ns)
    return 0


if __name__ == "__main__":
    sys.exit(main())
