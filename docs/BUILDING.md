# Building build64

build64 builds a **stock 4 MiB Nintendo 64 ROM** (`.z64`) of **Blood** from
game data you supply: the free Blood shareware v1.11, or your own copy of
Blood 1.21 with Cryptic Passage. No game data is in this repository.

## 1. Repositories used

| Component | Repository | Branch / commit |
| --- | --- | --- |
| build64 | this repository | `main` |
| libdragon | [`daevangelion/libdragon`](https://github.com/daevangelion/libdragon/tree/tlbcode) | `tlbcode` (`dde6197a28aaa26b721685bfd5f2eabd32e89aa5`) |

tiny3d is not used (architecture decision D4).

## 2. Host prerequisites (Linux x86-64)

```bash
# Debian / Ubuntu 24.04
sudo apt install build-essential ca-certificates git make python3 python3-venv
```

- Python 3.12 or newer. `tools/build.py` cooks in a venv it makes from
  `tools/requirements-cook.txt` (numpy 2.5.5 and Pillow 13.0.0, pinned by
  hash; needs network access once). Running the cook tools by hand outside
  that venv needs numpy and Pillow (`python3-numpy python3-pil`).
- `ffmpeg`: only for registered data (its CD audio tracks become the
  cart's music).
- `gcc-multilib`: only for the host build and tests (`make host`, `make
  unit`), which compile with `-m32`. The ROM does not need it.

## 3. Toolchain and SDK (once)

The toolchain is libdragon's GCC 16.2.0 package
(`gcc-toolchain-mips64-x86_64.deb` of its `toolchain-continuous-prerelease`
release, generated 2026-09-15), pinned by SHA-256. The script downloads it,
checks it, unpacks it without `dpkg` and checks `mips64-elf-gcc --version`.
It then builds libdragon from the pinned commit (fetched from the fork, or
`--libdragon <local clone>`) and installs it with a `MANIFEST.json` that
`make sdk-check` reads.

```bash
python3 plat/n64/build_sdk.py toolchain --prefix ~/sdks/mips64-toolchain
python3 plat/n64/build_sdk.py sdk --prefix ~/sdks/n64-sdk-build64 --toolchain ~/sdks/mips64-toolchain
```

Both prefixes must be new (or empty) directories. These two paths are the
Makefile's defaults (`N64_GCCPREFIX`, `N64_INST`); install elsewhere and
set those variables instead.

## 4. One-command ROM

`tools/build.py --input` takes the shareware installer, a directory of
shareware files, or a Blood 1.21 directory, cooks the pack and links the
shipping ROM.

### Blood shareware

```bash
# the public installer, checked by size and SHA-256 (or use your own copy)
python3 -m tools.cook.blood.shareware --fetch ~/dl/blood-shareware-1.11.exe
python3 tools/build.py --input ~/dl/blood-shareware-1.11.exe --out build64-blood-shareware.z64
```

The installer is never run: `tools/cook/blood/shareware.py` reads its
`SHARE.SHR` archive in Python, skips the executables and checks all 17 data
files against their SHA-256 (`docs/formats/src-sw-installer.md`).
`-o DIR` writes them out, for example to use the directory as `--input`.

### Registered Blood 1.21

```bash
python3 tools/build.py --input /path/to/blood --out build64-blood.z64
```

The directory must hold (file names in any case):

| Files | Contents |
| --- | --- |
| `BLOOD.RFF`, `SOUNDS.RFF`, `GUI.RFF` | the game's archives |
| `TILES000.ART` ... `TILES017.ART` | the tiles |
| `BLOOD.INI`, `SURFACE.DAT`, `TABLES.DAT`, `VOXEL.DAT` | episodes, tables |
| `blood02.ogg` ... `blood09.ogg` | the CD audio tracks 2 to 9 |
| `cryptic/` with `CRYPTIC.INI`, its maps and ART files | Cryptic Passage |

The pack holds the campaign's 68 maps (every map less BB9,
`docs/formats/n64-pack.md` 5). The shareware pack holds its eight maps
(E1M1 to E1M8), no music.

### Flags

- `--build-dir DIR`: intermediate files (default `$B64_WORK/builds/rom`)
- `--n64-inst DIR`, `--n64-gccprefix DIR`: the SDK and toolchain prefixes
- `--venv DIR`: the cook's venv (default `$B64_WORK/venv-cook`, made on
  first use); `--python PY` cooks with another interpreter instead (not
  reproducible, see 5)
- `--jobs N`: parallel `make` jobs
- `--dry-run`: print the steps without running them

## 5. Under the hood

`tools/build.py` runs:

1. **Cook** (`docs/formats/n64-pack.md` 5), with the venv's Python and
   `OPENBLAS_CORETYPE=Haswell OPENBLAS_NUM_THREADS=1
   B64_CONTENT=VENV/content`:
   ```bash
   VENV/bin/python -m tools.cook.n64_pack --data-set shareware --data DIR \
     --maps e1m1,e1m2,e1m3,e1m4,e1m5,e1m6,e1m7,e1m8 --tiles all --game --sound --ui -o BUILD/blood.pack
   ```
   (registered: no `--data-set`, `--data DIR` and the 68 maps). The
   shareware cook reads only the data directory, the repository, Python and
   its own caches, and only files that are the shareware's.
2. **ROM**:
   ```bash
   make -j"$(nproc)" rom BUILD_DIR=BUILD/rom B64_PACK=BUILD/blood.pack B64_GAME=blood \
     B64_TEST=0 ROUTE_PAD=4096 SCENE=test/scenes/cart-blood.route
   ```
   The ROM is `BUILD/rom/build64.z64`.

### Reproducible ROMs

A ROM is reproducible byte for byte only with all of these:

- the same commit and data;
- the toolchain and an SDK built by `plat/n64/build_sdk.py`. Its location
  does not matter: the ROM holds a symbol table with the debug info's file
  names (libdragon's `n64sym`), and the Makefile and the script map the
  SDK, toolchain and build directories out of the debug info. An SDK built
  another way can give other bytes;
- the cook in the pinned venv with the OpenBLAS settings above, its own
  caches (`B64_CONTENT`), on the same C library. The tile encoder's
  floating-point results depend on the numpy and BLAS build (system numpy,
  another version or another BLAS kernel change bytes of the tile store)
  and on the C library's `cbrt` (glibc 2.39 and 2.44 differ in the last
  bit), and the caches do not record which one made them;
- the pack named `blood.pack` (the ROM's file table records the name).

The link (`make rom`) does not depend on the host: the same pack gives the
same ROM on any host. To reproduce a released ROM, run the workflow's build
steps on Ubuntu 24.04 (glibc 2.39), for example from a checkout of the
release's commit:

```bash
mkdir -p out && podman run --rm -v "$PWD":/src:ro -v "$PWD/out":/out docker.io/library/ubuntu:24.04 bash -euxc '
  apt-get update && apt-get install -y --no-install-recommends build-essential ca-certificates git make python3 python3-venv
  git clone /src /build64 && cd /build64
  python3 plat/n64/build_sdk.py toolchain --prefix ~/sdks/mips64-toolchain
  python3 plat/n64/build_sdk.py sdk --prefix ~/sdks/n64-sdk-build64 --toolchain ~/sdks/mips64-toolchain
  python3 -m tools.cook.blood.shareware --fetch ~/dl/blood-shareware-1.11.exe
  python3 tools/build.py --input ~/dl/blood-shareware-1.11.exe --out /out/build64-blood-shareware.z64'
```

The CI workflow `.github/workflows/shareware.yml` runs these steps on
Ubuntu 24.04 and publishes the shareware ROM only inside a zip that also
holds the unmodified installer and the shareware's terms
(`SHAREWARE-TERMS.txt`), as the shareware's licence asks.

## 6. Work root and overrides

| Variable | Default | Use |
| --- | --- | --- |
| `B64_WORK` | `$HOME/work/build64` | data, caches (`content/`), scratch (`builds/`, `tmp/`), fixtures and evidence |
| `N64_INST` | `$HOME/sdks/n64-sdk-build64` | the SDK prefix |
| `N64_GCCPREFIX` | `$HOME/sdks/mips64-toolchain` | the toolchain prefix |
| `BUILD_DIR` | `$B64_WORK/builds/default` | `make` output |
| `TMPDIR` | `$BUILD_DIR/tmp` (under `make`) | scratch |
| `B64_CONTENT` | `$B64_WORK/content` | the cook's caches (`tools/build.py` sets `VENV/content`) |
| `B64_SND_CACHE` | `$B64_CONTENT/snd-codec` | encoded sound cache (registered data) |

The cook's defaults for the data are `$B64_WORK/data/blood` (registered)
and `$B64_WORK/data/blood-sw` (shareware); `--data` overrides them.

For controls, menus, saving and multiplayer, see [MANUAL.md](MANUAL.md).
