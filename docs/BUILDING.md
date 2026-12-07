# Building build64

build64 builds a **stock 4 MiB Nintendo 64 ROM** (`.z64`) of **Blood** or
**Shadow Warrior** from game data you supply: the free Blood shareware
v1.11 or your own copy of Blood 1.21 with Cryptic Passage; the free Shadow
Warrior shareware v1.2 or your own copy of Shadow Warrior Complete, which
gives three carts (Shadow Warrior, Twin Dragon, Wanton Destruction); or
**Duke Nukem 3D** from your own Atomic Edition. No game data is in this
repository.

## 1. Repositories used

| Component | Repository | Branch / commit |
| --- | --- | --- |
| build64 | this repository | `main` |
| libdragon | [`daevangelion/libdragon`](https://github.com/daevangelion/libdragon/tree/tlbcode) | `tlbcode` (`87ae4713d92227df32d9fee8fe2637786bd827c4`) |

tiny3d is not used (architecture decision D4).

## 2. Host prerequisites (Linux x86-64)

```bash
# Debian / Ubuntu 24.04
sudo apt install build-essential ca-certificates gcc-multilib git make python3 python3-venv
```

- Python 3.12 or newer. `tools/build.py` cooks in a venv it makes from
  `tools/requirements-cook.txt` (numpy 2.5.5 and Pillow 13.0.0, pinned by
  hash; needs network access once). Running the cook tools by hand outside
  that venv needs numpy and Pillow (`python3-numpy python3-pil`).
- `ffmpeg`: only for registered Blood or Shadow Warrior data (its CD audio
  tracks become the cart's music).
- The shareware carts' MIDI music (architecture D31) is played with
  instruments cooked from FluidR3_GM (MIT licence, `docs/formats/n64-midi.md`
  1): the first shareware cook downloads it once (119 MB package, checked
  by SHA-256) into `$B64_WORK/content/soundfont/` (`B64_SOUNDFONT_DIR`);
  put `FluidR3_GM.sf2` there by hand to cook offline.
- `gcc-multilib` (32-bit x86 C library for `cc -m32`): the ROMs need it.
  The cook bakes each map's static lists with the engine's host build,
  which compiles with `-m32` (as do `make host` and `make unit`);
  `tools/build.py` checks `$HOST_CC -m32` (default `cc`) before it starts.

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
shareware files, or a Blood 1.21 directory (or the Shadow Warrior
shareware archive or its files, a Shadow Warrior Complete directory, or a
Duke Nukem 3D Atomic Edition directory), cooks the pack and links the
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
`docs/formats/n64-pack.md` 5; `test/run/ship.sh campaign`). The shareware
pack holds its eight maps (E1M1 to E1M8), no music (`test/run/ship.sh
shareware`).

### Shadow Warrior shareware

```bash
# the public archive, checked by size and SHA-256 (or use your own copy)
python3 -m tools.cook.shadow.shareware --fetch ~/dl/3dsw12.zip
python3 tools/build.py --input ~/dl/3dsw12.zip --out build64-sw-shareware.z64
```

`tools/cook/shadow/shareware.py` opens the archive and its inner
`SWSW12.SHR` ZIP in Python, never decompresses the executables and checks
the 7 data files against their SHA-256
(`docs/formats/src-sw-shareware.md`); `-o DIR` writes them out, and a
directory holding `SW.GRP` and `SW.RTS` is also an `--input`. The pack
(`tools/cook/shadow/cart.py --cart sw-shareware --lists --ui`) holds the
shareware's 4 maps, its tiles, effects, taunts and two cutscenes, the front
end's UI section, no music
(its MIDI songs are not synthesised), edition 3. Its palette swaps are the
game's own tables, `palookup.bin` and `transluc.bin`, made from the
archive's `SW.GRP` by the game's palette setup on the host (`make
sw-derived OUT=DIR SW_GRP=FILE`, in `BUILD/sw-derived`) unless `--sw-derived
DIR` gives them, checked by SHA-256 either way. The ROM links `B64_GAME=sw`
with `SCENE=test/scenes/cart-sw.route`.

### Registered Shadow Warrior, Twin Dragon, Wanton Destruction

```bash
python3 tools/build.py --input /path/to/shadow-warrior --out build64-sw.z64
python3 tools/build.py --input /path/to/shadow-warrior --game td --out build64-td.z64
python3 tools/build.py --input /path/to/shadow-warrior --game wt --out build64-wt.z64
```

The directory is Shadow Warrior Complete's (the GOG layout). Each game is
its own cart: `--game sw` (the default when the directory has `SW.GRP`,
else `wt`), `td` or `wt`. Each cart needs (file names in any case; checked
by name, not by SHA-256, before anything runs, and a missing file is named):

| Files | `sw` | `td` | `wt` | Contents |
| --- | --- | --- | --- | --- |
| `SW.GRP` | yes | yes | | Shadow Warrior's archive |
| `dragon/` with `TILES021.ART` ... `TILES023.ART` | | yes | | Twin Dragon: its maps, tiles, sounds and cutscene, over `SW.GRP` |
| `WT.GRP` | | | yes | Wanton Destruction's archive |
| `SW.RTS` | yes | yes | yes | the taunts (its entries 1 to 10) |
| `music/Track02.ogg` ... `Track14.ogg` | yes | yes | yes | the CD audio tracks 2 to 14 |

The pack (`tools/cook/shadow/cart.py --cart sw|td|wt --lists --ui`, to
`BUILD/sw.pack`, `td.pack` or `wt.pack`) holds the game's maps, each with
its static lists:

| Cart | Maps | Pack |
| --- | --- | --- |
| `sw` | the game's 28 | 57,503,776 bytes |
| `td` | 28: Twin Dragon's 16 in place of the same-named Shadow Warrior maps, and the other 12 | 61,810,752 bytes |
| `wt` | 32: its 28 and its four extra multiplayer maps | 59,238,176 bytes |

and, in every cart, the game's whole tile set with its half-resolution set
(`docs/formats/n64-tiles.md` 6), every sound effect and the taunts, the
13 CD tracks as music (decoded by ffmpeg; which track a map plays is the
game's), the four cutscenes and the logo, and the front end's UI section.
The palette swaps are made as for the shareware, from the cart's GRP
(`WT.GRP` for `wt`, else `SW.GRP`; the same bytes for the three). The cook
reads the directory through `BUILD/sw-data`, links named as it opens them.
The ROM links `B64_GAME=sw` with `SCENE=test/scenes/cart-sw.route` (`sw`)
or `test/scenes/cart-tdwt.route` (`td`, `wt`).

**Expansion Pak.** The carts run on a stock 4 MiB console, which draws the
world's textures from the half-resolution set; with an Expansion Pak the
full set is read and textures are drawn at full resolution.

### Duke Nukem 3D

The one-command builder accepts the original **1.3d shareware** archive
or a directory containing its `DUKE3D.GRP`:

```bash
python3 -m tools.cook.duke.shareware --fetch 3dduke13.zip
python3 tools/build.py --input 3dduke13.zip --out build64-duke-shareware.z64
```

The fetch verifies the original ZIP, the nested `DN3DSW13.SHR` and the
GRP by size and SHA-256. No DOS executables run. To extract just the GRP,
use `python3 -m tools.cook.duke.shareware --archive 3dduke13.zip -o DIR`,
then pass `DIR` to `--input`. The shareware ROM uses the six original
maps (E1L1–E1L6), all seven original MIDI songs, the shareware CON scripts
and art, and no ANM cutscenes (the original GRP has none).

The `duke-shareware` workflow packages the ROM with the unchanged
`3dduke13.zip`, the terms and source link, and the FluidR3_GM MIT licence.
`SHA256SUMS` covers the package and each member. Pushes to the release
repository's `main` update `duke-shareware-latest`; `v*` tags publish
`<tag>-duke-shareware`.

For your own **Atomic Edition** (GOG, version 1.5):

```bash
python3 tools/build.py --input /path/to/duke3d --out build64-duke.z64
```

Both editions use only their pinned `DUKE3D.GRP` (name in any case for
extracted input); loose files are not read. First the game's CON compiler
runs on the host over the GRP (`make duke-con`, to `BUILD/duke-con`), then
the cook (`tools/cook/duke/cart.py --con-dir BUILD/duke-con --lists --ui
--complete`, to `BUILD/duke.pack`) writes the whole tile set (no
half-resolution set: the cart is stock 4 MiB first), the maps with
their static lists, the sound effects the scripts name (no taunts), the
cutscenes if present, the compiled scripts, the MIDI songs with their instrument
bank (`docs/architecture.md` D31) and the front end's UI section, and
refuses a pack that lacks any of them. It reads the directory through
`BUILD/duke-data`, links named as it opens them. The ROM links
`B64_GAME=duke` with `SCENE=test/scenes/cart-duke.route`.

### Flags

- `--build-dir DIR`: intermediate files (default `$B64_WORK/builds/rom`)
- `--game sw|td|wt`: the Shadow Warrior Complete cart (above)
- `--n64-inst DIR`, `--n64-gccprefix DIR`: the SDK and toolchain prefixes
- `--venv DIR`: the cook's venv (default `$B64_COOK_VENV`, else
  `$B64_WORK/venv-cook`, made on first use); `--python PY` cooks with
  another interpreter instead (not reproducible, see 5)
- `--jobs N`: parallel `make` jobs
- `--sw-derived DIR`: Shadow Warrior's `palookup.bin` from elsewhere (above)
- `--dry-run`: print the steps without running them

## 5. Under the hood

`tools/build.py` runs:

1. **Cook** (`docs/formats/n64-pack.md` 5), as `test/run/ship.sh` cooks
   (both through `tools/cook/venv.py`), with the venv's Python and
   `OPENBLAS_CORETYPE=Haswell OPENBLAS_NUM_THREADS=1
   B64_CONTENT=VENV/content`:
   ```bash
   VENV/bin/python -m tools.cook.n64_pack --data DIR --data-set shareware \
     --maps e1m1,e1m2,e1m3,e1m4,e1m5,e1m6,e1m7,e1m8 --game --tiles all --sound --ui --lists -o BUILD/shareware.pack
   ```
   (registered: no `--data-set`, the 68 maps of `test/run/campaign.py`,
   `--art effect=rows:1`, `-o BUILD/campaign.pack`; Shadow Warrior:
   `tools/cook/shadow/cart.py`, section 4). The
   shareware cook reads only the data directory, the repository, Python and
   its own caches, and only files that are the shareware's. `--lists`
   (`n64-pack.md` 7) adds each map's static lists, baked by the engine's
   host build (`make host BAKE_COOK=1`, about a minute, in a scratch
   directory of the cook's caches that it removes): that build links the
   cart first, so it needs the SDK and toolchain, and `gcc-multilib`.
2. **ROM**:
   ```bash
   make -j"$(nproc)" rom BUILD_DIR=BUILD/rom B64_PACK=BUILD/shareware.pack B64_GAME=blood \
     B64_TEST=0 ROUTE_PAD=4096 SCENE=test/scenes/cart-blood.route
   ```
   The ROM is `BUILD/rom/build64.z64`, the same bytes as `test/run/ship.sh`'s
   ROM of that data set.
3. **ELF archive**: `tools/fatal/archive.py BUILD/rom/build64.elf` copies the
   ROM's ELF to `$B64_WORK/elf/<build id>.elf` (as `test/run/ship.sh` and
   `tools/net/hw-build.sh` do for theirs).

### Reading a crash

Every cart build's fatal screen shows the text of the crash on the left and
a QR code of its full record on the right (libdragon `crashqr.h`; the build
id on the screen's `ELF` row names the archived ELF). Photograph the screen
(the code is 231 pixels of a 320 x 240 picture: fill most of the frame,
square on, no glare), then either:

- scan it with a phone's QR reader and paste the text (`LDCR.1....`):
  `tools/fatal/decode.py 'LDCR.1....'`, or
- copy the photo over: `tools/fatal/decode.py --image photo.jpg` (needs the
  Python modules `zxing-cpp` or `opencv-python-headless`, and `pillow`).

It finds the ELF in `$B64_WORK/elf` by the record's build id (`--elf FILE`
names one) and prints the cause, the function and source line of the PC,
of the RA's call site and of each frame, the code unit of any address in
one, the registers, the CP0 values and the TLB entries.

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
- the pack's file name (`shareware.pack`, `campaign.pack`,
  `sw-shareware.pack`, `sw.pack`, `td.pack`, `wt.pack`: the ROM's file
  table records it).

The link (`make rom`) does not depend on the host: the same pack gives the
same ROM on any host. To reproduce a released ROM, run the workflow's build
steps on Ubuntu 24.04 (glibc 2.39), for example from a checkout of the
release's commit:

```bash
mkdir -p out && podman run --rm -v "$PWD":/src:ro -v "$PWD/out":/out docker.io/library/ubuntu:24.04 bash -euxc '
  apt-get update && apt-get install -y --no-install-recommends build-essential ca-certificates gcc-multilib git make python3 python3-venv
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
`.github/workflows/sw-shareware.yml` does the same for the Shadow Warrior
shareware (release `sw-shareware-latest`, with the unmodified `3dsw12.zip`);
it is switched off until the shareware's terms are settled
(`src-sw-shareware.md` 3).

## 6. Work root and overrides

| Variable | Default | Use |
| --- | --- | --- |
| `B64_WORK` | `$HOME/work/build64` | data, caches (`content/`), scratch (`builds/`, `tmp/`), fixtures and evidence |
| `N64_INST` | `$HOME/sdks/n64-sdk-build64` | the SDK prefix |
| `N64_GCCPREFIX` | `$HOME/sdks/mips64-toolchain` | the toolchain prefix |
| `BUILD_DIR` | `$B64_WORK/builds/default` | `make` output |
| `TMPDIR` | `$BUILD_DIR/tmp` (under `make`) | scratch |
| `B64_COOK_VENV` | `$B64_WORK/venv-cook` | the shipping cooks' venv (`tools/build.py`, `test/run/ship.sh`) |
| `B64_CONTENT` | `$B64_WORK/content` | the cook's caches (`tools/build.py` and `test/run/ship.sh` set `VENV/content`) |
| `HOST_CC` | `cc` | the host build's compiler (`-m32`) |
| `B64_SND_CACHE` | `$B64_CONTENT/snd-codec` | encoded sound cache (registered data) |
| `B64_TILE_VIEWS` | `0` | `make` variable: 1 compiles the render-to-tile path (TV cameras, `docs/specs/sw-view.md` 5.4) that no game uses; only `engine/test/scene-tvcam.c` needs it |

`B64_GAME` also selects the engine's 3D Realms paths (`B64_SW`,
`engine/test/module.mk`): on with `B64_GAME=sw` or `duke`, the test game or
no game; off in Blood's builds, which compile them out (the game's view of
the frame, the pad tables, the 40 Hz schedule, picanm save records, gotpic
from the renderer, blend levels and large skies, packet runs), and the pool
table (`include/b64/pools-sw.def`, `pools-duke.def`, else `pools.def`).

The cook's defaults for the data are `$B64_WORK/data/blood` (registered)
and `$B64_WORK/data/blood-sw` (shareware); `--data` overrides them.

For controls, menus, saving and multiplayer, see [MANUAL.md](MANUAL.md).

## 7. PC build (`make pc`)

`make pc` links the engine and the game of the host build (`-m32`, the
same 4 MiB memory model) with `plat/sdl`: an SDL2 window, an OpenGL 3.3
core (or OpenGL ES 3.0) back end of the cart's drawing interface, the
keyboard, mouse and SDL game controllers, and the mixer's output on the
audio device. It reads the game's data from a built ROM, the way the host
build does, so it needs the cart toolchain and a cooked pack (section 4 or
5). Extra packages: the 32-bit SDL2 and GL libraries (Debian/Ubuntu
`libsdl2-dev:i386`, Arch `lib32-sdl2-compat lib32-mesa`).

```bash
make -j4 pc BUILD_DIR=BUILD B64_GAME=blood B64_PACK=BUILD/blood.pack
BUILD/pc/b64-pc --cart BUILD/build64.z64
```

The ROM and the PC binary come from the same `make` (the host model is laid
out from the cart's link). Without `--route` the PC runs the shipping
cart's front end (`test/scenes/cart-blood.route`; `SCENE=` picks another)
in real time at the 30 Hz tick, one picture per loop. Options:
`--window WxH` (default 960x720), `--res WxH` (the picture's own size;
default: the window's 4:3 area, which follows resizing), `--fullscreen`,
`--vsync`, `--present-linear` (smooth scaling of the picture to the
window), `--nosound`, `--mouse-sens UNITS` (angle units per mouse count,
default 0.75), `--mouse-invert`. Saves and settings go to the user's data
directory (`B64_SAVE_FILE` overrides). Headless: `SDL_VIDEODRIVER=offscreen`.

Keys (pad equivalents, `plat/sdl/input.c`): W/S or Up/Down forward and back
(menus up/down), Left/Right turn, A/D strafe, mouse turn and look, left
mouse or right Ctrl fire, right mouse or F alt fire, Space jump, Enter
select, E use, Backspace back, left Ctrl or C crouch, Q/Tab or the wheel
previous/next weapon, 1-0 weapons, [ ] previous item / use item,
PageUp/PageDown look, Home centre, Esc pause, F10 mouse capture.

Online play (`docs/design/net-qw.md`, D26): MULTIPLAYER > ONLINE on the
main menu opens the server screen (JOIN SERVER): ADDRESS (`HOST:PORT` of a
`b64-server`, whose default port is 27464) and NAME (default PLAYER) are
text fields (Enter on a row edits it, Enter or Esc ends), CONNECT joins.
The link is direct UDP (`B64_NET_UDP`, no bridge). `--connect HOST:PORT
[--name NAME]` joins at start without the menu (the default front-end
route only; the address also fills the server screen). While joining the
LOADING screen shows; Esc opens the online menu (RESUME, DISCONNECT) over
the running game; a drop or DISCONNECT returns to the title, which shows
the reason. Online the PC draws every loop pass (every refresh with
`--vsync`), between ticks at the fraction of a tick.
With `B64_NET_SOCKET=PATH` (and no `--connect`) the PC speaks the cart's
SC64 byte stream to `tools/net/bridge.py --listen PATH` instead: JOIN
SERVER joins at once, as on the cart, and `--join` joins from the start
(the hardware rehearsal, `docs/design/net.md` 7.2). `--input-route FILE
[--input-slot K]` (test tooling) plays a compiled route's input for player
K, by each usercmd's server tick, in place of the keyboard and pads.

`--route FILE` runs a compiled scene as the host does (no clock, pictures
with `--shot`, a `pc-frames:` timing line; `--finish` waits for the GPU at
each frame). `test/run/pc-compare.py --build BUILD --res 640x480 --res
1280x960` (after `make host` in the same `BUILD_DIR` with
`SCENE=test/scenes/cart-blood.route`) plays `test/scenes/pc-e1m1.route` on
both builds, checks their state hashes are equal, compares the pictures
with the host's software back end and times the PC's frames.
