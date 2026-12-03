# build64

A Nintendo 64 engine for Build-engine games that runs in the console's
stock 4 MiB of memory (no Expansion Pak), cooked from the player's own copy
of the game. The first game is Blood.

- `engine/`, `plat/`, `tools/`: a new engine core (MIT), written from
  specifications behind a Chinese wall. It contains no Build engine code.
  It draws the Build world with the N64's own strengths (triangles,
  Z-buffer, CI textures, vertex shade, fog) and does not try to match the
  original renderer pixel for pixel.
- `game/blood/`: Blood's game logic (GPL-2.0), a C99 port of
  [NBlood](https://github.com/nukeykt/NBlood)'s game code.

## Documentation

- **[Building guide (docs/BUILDING.md)](docs/BUILDING.md)**: prerequisites,
  the pinned toolchain and SDK, one-command ROM builds from the shareware
  installer or your own Blood 1.21 data, reproducible builds.
- **[Player manual (docs/MANUAL.md)](docs/MANUAL.md)**: controls, menus,
  saving, 2-4 player split screen, emulators and flashcarts.

### Quick start

With the toolchain and SDK built ([docs/BUILDING.md](docs/BUILDING.md)):

```bash
python3 tools/build.py --input /path/to/blood.exe --out blood-shareware.z64   # the shareware installer
python3 tools/build.py --input /path/to/Blood --out blood.z64                 # your Blood 1.21 data
```

### Shareware ROM

Every push to `main` builds the Blood shareware ROM
([`.github/workflows/shareware.yml`](.github/workflows/shareware.yml)) and
publishes it in the
[`shareware-latest`](../../releases/tag/shareware-latest) release. The ROM
is published only inside a zip together with the original, unmodified
shareware installer, as the shareware's terms require ("You may freely
distribute Blood shareware provided that you include all the original files
and that you do not charge for distribution").

### Technical reference

Engine design, budgets and milestones: [docs/architecture.md](docs/architecture.md).
The wall and what may be used: [docs/PROVENANCE.md](docs/PROVENANCE.md).
Contributor rules: [AGENTS.md](AGENTS.md).

No registered Blood data is in this repository or in anything built by it.
For the full game you need your own copy.

## Licence

Everything outside `game/` is MIT ([LICENSE](LICENSE)). `game/blood/` is
GPL-2.0-only ([game/blood/LICENSE](game/blood/LICENSE)); a ROM that links
it is distributed under the GPL. See [NOTICE.md](NOTICE.md).
