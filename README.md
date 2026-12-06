# build64

A Nintendo 64 engine for Build-engine games that runs in the console's
stock 4 MiB of memory (no Expansion Pak), cooked from the player's own copy
of the game. Two games run on it: **Blood** (with Cryptic Passage) and
**Shadow Warrior** (with Twin Dragon and Wanton Destruction).

- `engine/`, `plat/`, `tools/`: a new engine core (MIT), written from
  specifications behind a Chinese wall. It contains no Build engine code.
  It draws the Build world with the N64's own strengths (triangles,
  Z-buffer, CI textures, vertex shade, fog) and does not try to match the
  original renderer pixel for pixel.
- `game/blood/`: Blood's game logic (GPL-2.0), a C99 port of
  [NBlood](https://github.com/nukeykt/NBlood)'s game code.
- `game/sw/`: Shadow Warrior's game logic (GPL-2.0), a C99 port of the
  game code 3D Realms released in 2005.

Both games share one front end: the same menus, options, saves and 2-4
player split screen, each in its own game's look. Shadow Warrior runs on a
stock 4 MiB console with half-resolution world textures; with an Expansion
Pak it uses full textures and adds the higher display resolutions.

## Documentation

- **[Building guide (docs/BUILDING.md)](docs/BUILDING.md)**: prerequisites,
  the pinned toolchain and SDK, one-command ROM builds from the shareware
  releases or your own Blood 1.21 and Shadow Warrior data, reproducible
  builds.
- **[Player manual (docs/MANUAL.md)](docs/MANUAL.md)**: controls, menus,
  saving, 2-4 player split screen, emulators and flashcarts.

### Quick start

With the toolchain and SDK built ([docs/BUILDING.md](docs/BUILDING.md)):

```bash
python3 tools/build.py --input /path/to/blood.exe --out blood-shareware.z64   # Blood shareware installer
python3 tools/build.py --input /path/to/Blood --out blood.z64                 # your Blood 1.21 data
python3 tools/build.py --input /path/to/3dsw12.zip --out sw-shareware.z64     # Shadow Warrior shareware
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

### Technical reference

Engine design, budgets and milestones: [docs/architecture.md](docs/architecture.md).
The wall and what may be used: [docs/PROVENANCE.md](docs/PROVENANCE.md).
Contributor rules: [AGENTS.md](AGENTS.md).

No registered Blood or Shadow Warrior data is in this repository or in
anything built by it. For the full games you need your own copies.

## Licence

Everything outside `game/` is MIT ([LICENSE](LICENSE)). `game/blood/` and
`game/sw/` are GPL-2.0-only ([game/blood/LICENSE](game/blood/LICENSE),
[game/sw/LICENSE](game/sw/LICENSE)); a ROM that links either is
distributed under the GPL. See [NOTICE.md](NOTICE.md).
