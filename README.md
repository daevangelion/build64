# build64

A Nintendo 64 engine for Build-engine games that runs in the console's
stock 4 MiB of memory (no Expansion Pak), cooked from the player's own copy
of the game. It runs **Blood** (with Cryptic Passage) and **Shadow Warrior**
(with Twin Dragon and Wanton Destruction). **Duke Nukem 3D** is playable
as a preview.

- `engine/`, `plat/`, `tools/`: a new engine core (MIT), written from
  specifications behind a Chinese wall. It contains no Build engine code.
  It draws the Build world with the N64's own strengths (triangles,
  Z-buffer, CI textures, vertex shade, fog) and does not try to match the
  original renderer pixel for pixel.
- `game/blood/`: Blood's game logic (GPL-2.0), a C99 port of
  [NBlood](https://github.com/nukeykt/NBlood)'s game code.
- `game/sw/`: Shadow Warrior's game logic (GPL-2.0), a C99 port of the
  game code 3D Realms released in 2005.
- `game/duke/`: Duke Nukem 3D's game logic (GPL-2.0), a C99 port of the
  game code 3D Realms released in 2003.

The games share one front end, each with its own look. Shadow Warrior runs on a
stock 4 MiB console with half-resolution world textures; with an Expansion
Pak it uses full textures and adds the higher display resolutions.

## Documentation

- **[Building guide (docs/BUILDING.md)](docs/BUILDING.md)**: prerequisites,
  the pinned toolchain and SDK, one-command ROM builds from the shareware
  releases or your own Blood 1.21, Shadow Warrior Complete and Duke Nukem
  3D Atomic Edition data, reproducible builds.
- **[Player manual (docs/MANUAL.md)](docs/MANUAL.md)**: controls, menus,
  saving, 2-4 player split screen, emulators and flashcarts.

### Quick start

With the toolchain and SDK built ([docs/BUILDING.md](docs/BUILDING.md)):

```bash
python3 tools/build.py --input /path/to/blood.exe --out blood-shareware.z64   # Blood shareware installer
python3 tools/build.py --input /path/to/Blood --out blood.z64                 # your Blood 1.21 data
python3 tools/build.py --input /path/to/3dsw12.zip --out sw-shareware.z64     # Shadow Warrior shareware
python3 tools/build.py --input /path/to/3dduke13.zip --out duke-shareware.z64  # Duke Nukem 3D shareware
python3 tools/build.py --input /path/to/Duke3D --out duke.z64                 # Duke Nukem 3D: Atomic Edition
```

### Shareware ROMs

Every push to `main` builds the Blood shareware ROM
([`.github/workflows/shareware.yml`](.github/workflows/shareware.yml)) and
publishes it in the
[`shareware-latest`](../../releases/tag/shareware-latest) release. The ROM
is published only inside a zip together with the original, unmodified
shareware installer, as the shareware's terms require ("You may freely
distribute Blood shareware provided that you include all the original files
and that you do not charge for distribution").

It also builds the Shadow Warrior shareware ROM
([`.github/workflows/sw-shareware.yml`](.github/workflows/sw-shareware.yml))
and publishes it in the
[`sw-shareware-latest`](../../releases/tag/sw-shareware-latest) release,
free of charge, inside a zip with the original, unmodified `3dsw12.zip` and
its `LICENSE.TXT`, which require that "all of the Game's files as released
by 3D Realms will be included without modification".

Duke Nukem 3D shareware uses
[`duke-shareware-latest`](../../releases/tag/duke-shareware-latest), with
the unmodified `3dduke13.zip` and the same free distribution and checksum
conventions. See [the archive terms](docs/formats/src-duke-shareware.md).

### Technical reference

Engine design, budgets and milestones: [docs/architecture.md](docs/architecture.md).
The wall and what may be used: [docs/PROVENANCE.md](docs/PROVENANCE.md).
Contributor rules: [AGENTS.md](AGENTS.md).

No registered game data is included in this repository or the public
downloads. To build the full games, supply your own copies.

## Licence

The engine is MIT ([LICENSE](LICENSE)). The game ports are GPL-2.0-only:
[Blood](game/blood/LICENSE), [Shadow Warrior](game/sw/LICENSE) and
[Duke Nukem 3D](game/duke/LICENSE). See [NOTICE.md](NOTICE.md).
