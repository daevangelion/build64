# Oracle (dirty side)

The oracle is NBlood (commit `497385d6`) built for the host inside the
vault (`~/.build64-dirty/oracle/`), with exporters added by the patch in
`test/oracle/patches/` (GPL-2.0-only). Only dirty agents work here. Entry
to the vault is `podman unshare <cmd>`; the scripts below do it themselves.
Everything in this directory except `patches/` is MIT and contains no
third-party code.

It runs headless (SDL dummy video and audio, no window, no sound device),
never reads the wall clock, and advances the simulation only by ticks:
the classic 8-bit software renderer for pictures, the game's own level
loader, the engine in its Blood 1.21 behaviour.

Outputs go to `$B64_WORK/fixtures/` and contain numbers and pictures
only (docs/architecture.md section 9.4). **Their layouts are specified in
`docs/specs/oracle-fixtures.md`**; that document, not this directory, is
what the clean and game sides read.

| Kind | Path | Content |
|---|---|---|
| manifests | `fixtures/manifest/<set>.json` | oracle commit, patch hashes, settings, data file hashes, per capture the input hash and every file's size and hash, per trace the sprite peaks |
| inputs | `fixtures/input/<name>.txt` | the input script a run was made from |
| snapshots | `fixtures/snap/<map>/<run>-t<tick>.snap` | sector, wall, sprite tables, lists, globals at a tick |
| API calls | `fixtures/api/<function>/<map>-<run>-t<tick>.probe` | 20,000 recorded calls per function against that snapshot |
| state traces | `fixtures/trace/<map>/<run>.trace` | per-tick player, sprites, moving sectors and walls, generator state, hash |
| pictures | `fixtures/pic/<map>/<pose>-<W>x<H>.png`, `poses.txt`, `palette-*.rgb` | posed cameras, no HUD or weapon, 320x200 and 640x480 |
| long runs | `fixtures/trace/<map>/play-s<n>.hashes`, `.k300` | per-tick record hashes and complete records every 300 ticks of a play session (pool 2048) |
| campaign | `fixtures/input/camp-<map>.txt`, `fixtures/trace/<map>/camp.hashes`, `camp.k300`, `fixtures/pic/campaign/` | one 3,000-tick session and one start picture for each of the 68 maps |
| multiplayer | `fixtures/mp/<session>/input-p<n>.txt`, `mp.hashes`, `mp.k300`, `mp.mplog` | 35 sessions of 2-4 players (co-op, BloodBath, teams), 3,000 ticks, deaths, frags and table use per tick |

## Use

```
test/oracle/run.sh build            # export 497385d6 from the vault clone, apply patches, build (35 s)
test/oracle/run.sh list             # capture sets
test/oracle/run.sh all              # capture every set into $B64_WORK/fixtures (25 s)
test/oracle/run.sh e1m1             # one set
test/oracle/run.sh verify           # two fresh captures per set, every file hash compared
test/oracle/run.sh check            # re-read every fixture from the manifests; negative control
```

Long play sessions for sizing tables (`play.py`, about 3 minutes each step):

```
test/oracle/run.sh play gen         # make inputs/play-<map>-s<n>.txt with the oracle's autopilot
test/oracle/run.sh play run         # replay at pools 2048, 4096 (+1536 for session 1);
                                    # peaks and comparison -> fixtures/manifest/play-<map>.json;
                                    # per-tick hashes and key records of the 2048 run -> fixtures/trace/<map>/
test/oracle/run.sh play verify      # fresh 2048 replays must reproduce those files byte for byte
test/oracle/run.sh campaign gen     # one autopilot session per map -> inputs/camp-<map>.txt (7 min)
test/oracle/run.sh campaign run     # replay all, start pictures -> fixtures, manifest/campaign.json (5 min)
test/oracle/run.sh campaign verify  # a second full run must be byte-identical
test/oracle/run.sh mp run           # 35 multiplayer sessions -> fixtures/mp, manifest/mp.json
test/oracle/run.sh mp verify        # a second full run must be byte-identical
```

Scratch goes to `$B64_WORK/tmp/oracle` (`B64_ORACLE_TMP`) and is
removed after each capture. `B64_FIXTURES` redirects the output tree.

## Files

| File | Role |
|---|---|
| `oracle.env` | pinned commit, vault paths, the one build line |
| `build.sh` | builds the oracle in the vault from a fresh export plus `patches/*.patch`; installs `run-job.sh` and `USAGE.txt` there |
| `patches/0001-oracle-exporters.patch` | the exporters: a job interpreter and six small hooks (clock and frame presentation off, sprite pool, start-up, posed camera) |
| `patches/0002-oracle-frames-multiplayer.patch` | game frames as drawn (`frame`), game messages (`msglog`), key flags as a 13th input column, multiplayer sessions (`players`, `netopts`, `inputp`, `autopilotmp`, `mplog`, per-player trace fields) |
| `patches/0003-oracle-full-tables.patch` | sessions built to fill the tables: `give` for every player, `apmode 1` (close in with explosives), the first full sprite pool / extension-record table recorded (`FULL.txt`, event log) |
| `mkpatch.sh` | regenerates the last patch from an edited copy of the vault tree (the earlier patches are its base) |
| `run-job.sh` | runs one job file headless (installed into the vault; other dirty agents use it from there) |
| `USAGE.txt` | job-file and input-script reference, installed into the vault for other dirty agents |
| `capture.py` | capture sets -> job files -> oracle -> export through fixed layouts and key allowlists -> manifest; `verify` |
| `b64fix.py` | readers for the fixture files (used by `capture.py`, `check.py`, `mapview.py`) |
| `check.py` | re-reads the fixture tree: sizes, hashes, snapshot structure, every trace hash, PNGs; one flipped byte must be caught |
| `mapview.py` | top-down plot of a snapshot with a trace's path, for choosing poses and routes (output is game-derived: keep it under `$B64_WORK`) |
| `route.py` | closed-loop route builder used to make the E1M1 input scripts |
| `play.py` | long autopilot sessions: input generation, replays at several sprite pools, peaks |
| `campaign.py` | one autopilot session and one start picture for every map the INI and the add-on name |
| `mp.py` | multiplayer sessions in one oracle process: autopilot for every player, two replays, per-tick event log |
| `inputs/*.txt` | input scripts of the E1M1 traces and of the play sessions |
| `poses/*.txt` | camera poses per map (`name x y z ang horiz sect [tick]`; a tick column takes the picture after that many idle ticks) |

Other dirty agents who need their own measurements copy the built tree
(`podman unshare cp -a ~/.build64-dirty/oracle/nblood ~/.build64-dirty/notes/<Name>/`)
and never edit `~/.build64-dirty/oracle/`; see `USAGE.txt` there.

## Settings the port mirrors (architecture D14)

Recorded in every manifest: modern extensions compiled out
(`NOONE_EXTENSIONS=0`); vanilla switch off; sprite pool 2048 (decision D16; job option
`spritepool` and `B64_SPRITE_POOL=4096` for the 1.21 size, independent of
the vanilla switch); `totalclock` pinned to
the tick clock (4 x ticks done; the engine timer is frozen and the driver
sets the clock before every tick and every capture); single player,
skill 2; sound off; cut scenes skipped.

Simulation generators: `wrand` (the game's) and `krand` (`randomseed`)
are in every trace record and snapshot. The game's view-only generator is
not simulation state and is not exported.

Fixed-point replacements of floating point that change a simulation
result (D14) are to be listed here by the game side. None recorded yet.

## How a capture is made

`capture.py` writes one job file per run and passes it to `run-job.sh`
through `podman unshare`. A job is a list of commands (`map`, `input`,
`run <n>`, `snapshot`, `probe`, `trace`/`endtrace`, `pic`; full list in
`USAGE.txt`). The oracle writes raw files into scratch; `capture.py`
parses each one completely, checks it (snapshot lists, trace hashes,
probe counts, picture not flat), copies the binary files whose layout is
fixed by the exporter, converts frames to indexed PNG, and writes text
records and the manifest from allowlisted integer keys only. Pictures are
rendered in their own run: drawing writes light-effect shades into the
world tables, while probes and snapshots leave a trace byte-identical.

Routes were built closed-loop (run, read the trace, adjust) and frozen as
input scripts; E1M1 starts inside a grave whose lid slides open, so every
run begins with 120 idle ticks and a sideways jump.

## Adding a capture

Add a pose file or an input script, add an entry to `SETS` in
`capture.py`, run `run.sh <set>`, then `run.sh verify <set>` and
`run.sh check`. A new exported quantity needs: the exporter (vault tree,
then `mkpatch.sh`, `build.sh`), the reader in `b64fix.py`, the allowlist
in `capture.py`, and its layout in `docs/specs/oracle-fixtures.md`.

# Shadow Warrior (decision D28)

The Shadow Warrior oracle is jfsw (the GPL-2.0 3D Realms source release as
maintained in jonof/jfsw) at commit `befcdd01afe5151cac2f1dabf0a7256c42537284`,
with its three submodules at the commits that commit pins (jfbuild `40a98be5`,
jfmact `731c0cc4`, jfaudiolib `68be97f6`). It is built for the host in the
vault (`~/.build64-dirty/oracle-sw/`) from the pristine clone
`~/.build64-dirty/sw/jfsw`, with the patches in `test/oracle/patches/sw/`
(GPL-2.0-only). Only dirty agents work here. The scripts are in
`test/oracle/sw/` (MIT, no third-party code). It is a separate tree from
the Blood oracle above and shares no files with it.

It runs headless in the same way as the Blood oracle. SDL's dummy video
and audio drivers are used. The engine timer is frozen and the frame is
never presented. The simulation advances only through the game's own tick
function (`domovethings`), one call per tick with that tick's input packet
per player. `totalclock` is pinned to 3 x ticks done (the game runs 40
ticks per second, `synctics` 3). The wall clock is never read. Game data is
`$B64_WORK/data/sw` (read-only).

## Use

```
test/oracle/sw/build.sh                  # export befcdd0 + submodules, apply patches/sw, build (35 s)
test/oracle/sw/capture.py list           # capture sets
test/oracle/sw/capture.py all            # capture every set into $B64_WORK/fixtures/sw (15 s)
test/oracle/sw/capture.py verify         # two fresh captures per set, every file compared with the tree
test/oracle/sw/capture.py check          # re-read every fixture the manifests name; negative control
test/oracle/sw/capture.py route <set>    # rebuild a set's controller script closed-loop (2-6 min)
test/oracle/sw/capture.py derived        # palette lookups + translucency table -> $B64_WORK/data/sw-derived
test/oracle/sw/capture.py shaderow       # the shade-row fixture (fixtures/sw/shade)
test/oracle/sw/sim.py probes             # recorded engine calls -> fixtures/sw/sim (20 s)
test/oracle/sw/sim.py verify             # a fresh capture, every probe file compared with the tree
test/oracle/sw/sim.py check              # re-read every file of fixtures/sw/sim/manifest/probes.json
test/oracle/sw/sim.py heap               # the game's allocations on all 76 maps -> sim/manifest/heap.json (75 s)
test/oracle/sw/audio.py all              # sound probes -> $B64_WORK/fixtures/sw/audio (patch 0020; 3 min)
test/oracle/sw/static.py measure         # sectors and walls that change, all 76 maps -> fixtures/sw/static (patch 0030)
test/oracle/sw/static.py verify          # measure again into scratch, every .changes file compared with the tree
test/oracle/sw/static.py check           # re-read the static fixtures; rule S misses; negative controls
test/oracle/sw/save.py capture           # saves, loads and sizes -> $B64_WORK/fixtures/sw/save (patch 0040; 10 min)
test/oracle/sw/save.py verify            # a fresh capture, every file and point compared with the tree
test/oracle/sw/save.py check             # re-read every file of fixtures/sw/save/manifest/save.json
test/oracle/sw/save.py peaks             # fight-heavy peaks on all 76 maps -> save/manifest/peaks.json
test/oracle/sw/net.py capture            # online-play runs -> $B64_WORK/fixtures/sw/net (patches 0050, 0051; 25 min)
test/oracle/sw/net.py carriers           # players on sector objects -> fixtures/sw/net/carriers.json (3 min)
test/oracle/sw/net.py census             # multiplayer maps: starts, items, movers (no oracle run)
```

Scratch goes to `$B64_ORACLE_TMP` (default `$B64_WORK/tmp/oracle-sw`) and is
removed after each capture. `B64_FIXTURES_SW` redirects the output tree.

`build.sh` applies the patches in file-name order (0001, 0002, 0003, 0010,
0020, 0030, 0040, 0050, 0051); each is made against all the earlier ones
and applies with no offset, fuzz or reject. To change one, edit a copy of the
built tree, run `mkpatch.sh <tree> <patch>` for it (with the `MKPATCH_FILES`
line in its header) and then regenerate every later patch the same way, in
order, so that their context follows. On the binary built from the whole
series every script's fixtures reproduce (2026-12-06), with two known
differences: the save measurement streams (`save/stream/*.sws`) hold the
game's mouse-speed and music-volume settings, which the game reads into
uninitialised variables when `sw.cfg` lacks them (as `run-job.sh` writes
it), so those 8 bytes and the files' hashes change from process to process;
at some long-set points the sprite-record slots and records also differ
(coded sizes move by 1-51 B of about 10-21 KB; every load check is equal);
and
`audio.py`'s call-site labels in `src/sounds.c` are 1-2 lines later than in
its fixtures (patch 0050 adds lines there), counts unchanged.

| File | Role |
|---|---|
| `sw/sw.env` | pinned commit and submodules, vault paths, the one build line |
| `sw/build.sh` | export, patch and build in the vault; installs `run-job.sh`, `USAGE.txt`, writes `BUILD.txt` |
| `sw/mkpatch.sh` | regenerates a patch from an edited copy of the vault tree (earlier patches are its base) |
| `sw/run-job.sh` | runs one job headless for one game (`B64_SW_GAME=sw`, `wt` or `td`) |
| `sw/USAGE.txt` | job commands, input formats and sync bits, for other dirty agents (installed into the vault) |
| `sw/capture.py` | sets -> jobs -> checks -> fixture tree and manifests; `route`, `verify`, `check`, `derived`, `shaderow` |
| `sw/swfix.py` | readers for the trace, snapshot and text formats below |
| `sw/sim.py` | recorded engine calls and allocation counts for `docs/specs/sw-sim.md`; `B64_ORACLE_SW_DIR` runs a copy of the oracle under `notes/` |
| `sw/inputs/<set>-p<n>.txt` | the controller scripts the sets were captured from |
| `patches/sw/0001-sw-oracle-exporters.patch` | the job interpreter (`src/oracle.c`) and hooks: timer frozen and frames not presented (jfbuild `sdlayer2.c`), a sprite pool below `MAXSPRITES` (jfbuild `engine.c`), local multiplayer in release builds and the job entry point (`src/game.c`) |
| `patches/sw/0002-sw-oracle-palette.patch` | `palookup`, `transluc`, `shaderow` for the cook (`docs/specs/sw-data.md` 2 and 3) |
| `patches/sw/0003-sw-oracle-probes.patch` | `probe` (recorded engine calls) and `heap` (the game's allocations, sizes kept in a side table in `src/game.c`) for `docs/specs/sw-sim.md` |
| `patches/sw/0010-sw-oracle-pictures.patch` | `pic` and `picplayer` (posed and player-eye 3D views with the view code's choices) for `docs/specs/sw-view.md`; `sw/view.py` (`survey`, `shift`, `pics`, `check`, `sky`) |
| `sw/audio.py` | sound probes for `docs/specs/sw-audio.md`: `feedback`, `girl`, `voices`, `data` (patch 0020's job commands, `sw/USAGE.txt`) |
| `patches/sw/0020-sw-oracle-audio.patch` | sound probes (`src/oracle_audio.c`): `sound`, `soundlog`, `teleport`, `voiceprobe`; call-site log of the game's sound-state queries (jfaudiolib `fx_man.h`); a tick-clocked SDL output (jfaudiolib `driver_sdl.c`). Without `sound` every fixture is unchanged. Regenerate with the `MKPATCH_FILES` line in its header |
| `sw/static.py` | static sectors for `docs/specs/sw-static.md`: `measure`, `rule`, `check`, `verify`, `survey` |
| `patches/sw/0030-sw-oracle-static.patch` | static-sector measurement (`src/oracle_static.c`): `watch`, `drawwatch`, `triggerall`; a hook at the start of the engine's `drawrooms` (jfbuild `engine.c`), set only inside a `drawwatch`. Without these commands every fixture is unchanged. Regenerate with the `MKPATCH_FILES` line in its header |
| `sw/save.py`, `sw/savefmt_gen.py` | saves for `docs/specs/sw-save.md`: `inputs` (long-play scripts `sw/inputs/save-*.txt`), `capture`, `verify`, `check`, `peaks`; the generator of patch 0040's member tables (run in gdb on the oracle binary) |
| `patches/sw/0040-sw-oracle-save.patch` | saved games (`src/oracle_save.c`, `src/oracle_savefmt.h`): `savegame`, `loadgame`, `god`, `roam`, `saveslots`, `savebase`, `savestream`; the save's screen picture left blank under `savegame` (`src/draw.c`); bytes written before compression (jfbuild `cache1d.c`); four functions added to the game's table of saveable functions (`src/panel.c`). Without these commands every fixture is unchanged. Regenerate with the `MKPATCH_FILES` line in its header |
| `sw/net.py` | online-play measurements for `docs/specs/sw-net.md`: `capture` (multiplayer runs with the game's prediction probed and the per-tick changes coded per client), `carriers`, `census`, `analyse` |
| `patches/sw/0050-sw-oracle-net.patch` | online-play probes (`src/oracle_net.c`): `botinput`, `netpredict`, `nettrace`, `netso`; hooks around each player's move (`src/player.c`) and in `PlaySound` (`src/sounds.c`). Without them every fixture is unchanged. Regenerate with the `MKPATCH_FILES` line in its header |
| `patches/sw/0051-sw-oracle-net-panel.patch` | net trace version 2 (`src/oracle_net.c` only): each player's weapon-layer sprites counted by class, with the number changed or added per tick (`docs/specs/sw-net.md` 3.2). Without `nettrace` nothing changes |

Other dirty agents copy the built tree
(`podman unshare cp -a ~/.build64-dirty/oracle-sw/jfsw ~/.build64-dirty/notes/<Name>/`)
and never edit `~/.build64-dirty/oracle-sw/`.

## The three games

`run-job.sh` gives the game its data in the run directory, which is the
game's only search path (a `user_profiles_disabled` marker, no config
carried over):

- `sw`: `SW.GRP`.
- `wt`: `WT.GRP` selected as the game GRP (`SWGRP`). The game then uses its
  Wanton level table. Levels 1-4 are SW's own maps (`$BULLET.MAP` is
  byte-identical in both GRPs); Wanton Destruction's own maps start at
  level 5 (`$WHIRL.MAP`, "Chinatown").
- `td`: `SW.GRP` plus Twin Dragon's loose maps, ART, VOC, ANM and IAF files from
  `dragon/`, linked under lower-case names. The game's file search finds a
  loose file before a GRP entry, so the add-on's 16 maps and
  `TILES021-023.ART` replace SW's. The game runs as the registered SW, with
  SW's level table (Twin Dragon's own executable only renamed levels).
  Its first map is level 5, `$WHIRL.MAP` ("Home Sweet Home").

Every capture checks that the loaded map file is the expected one: the CRC-32
and size the game reports in `info` must equal those of the GRP entry or of
the add-on's loose file.

## Settings the port mirrors

Recorded in every manifest (`settings`, `state`):

| Setting | Value |
|---|---|
| compiler | GCC 16.2.1, x86-64, `-O2 -fomit-frame-pointer -funsigned-char -fno-strict-aliasing -std=c99` (jfsw's own flags plus unsigned plain `char`, as in the Blood oracle and the port; the game's `CHAR` type is `signed char` explicitly, so packet `angvel`/`aimvel` stay signed) |
| renderer | classic 8-bit software renderer only, C helpers (`USE_ASM=0`), no Polymost/OpenGL |
| clock | `totalclock` = 3 x ticks done before and after every tick, `ototalclock` equal to it, so the game's own input sampling (`faketimerhandler`) never runs |
| game | skill 2 (`Skill`), auto-aim on, auto-run off, mouse aiming off |
| sound | music device none (`sw.cfg`: `MusicDevice = -1`); effects device SDL dummy (the game crashes at map start with no effects device); effects, music, ambient sounds and voices switched off (`gs`) |
| sprite pool | 4096 slots (the original game's `MAXSPRITES`, map format 7; jfbuild's own is 16384); job option `spritepool`. Indices are handed out lowest first, freed slots reused last-in first-out, so a smaller pool changes nothing until it runs out |
| C library generator | seeded with 1 just before the map loads |
| level exits | counted and cleared, so the run stays on its map (`info`: `level_exits_ignored`, `first_exit_tick`); none of the four sets exits |
| multiplayer | one process, the game's local multiplayer (`FakeMultiNumPlayers`; the patch enables its player insertion in release builds). The network code is never entered (`CommEnabled` false). The options are set as the multiplayer menu sets them; deathmatch has no monsters (`Skill` -1) |

Generators:

| Generator | Simulation state? | Exported |
|---|---|---|
| `krand` (`randomseed`, 16 bits) | **yes**: the game's `RANDOM_P2`, `RANDOM_RANGE` and `RANDOM` macros. `InitTimingVars` sets it to 17 at the end of map start, so it is 17 at tick 0 of every set | state and the number of draws since map start in every trace record and snapshot |
| C library `rand()` (`STD_RANDOM_*`) | **no** in these sets: sound choice, quake view shake, lava texture, menu (the game's own note in `net.c`: "Use STD_RANDOM_RANGE for draw code"). The exception is the AI bot players (`jplayer.c`), whose decisions draw from it; no set uses them | not exported |

## Capture sets (`$B64_WORK/fixtures/sw`)

| Set | Game | Map | Players | Sectors / walls / live sprites at tick 0 | End of the 600 ticks |
|---|---|---|---|---|---|
| `swbullet` | SW | level 1, `$BULLET.MAP` (Seppuku Station) | 1 | 486 / 3314 / 788 | alive, health 35, 2 kills; peak 865 live sprites |
| `tdwhirl` | Twin Dragon | level 5, `$WHIRL.MAP` (Home Sweet Home) | 1 | 748 / 6161 / 418 | dies between ticks 400 and 500 (killed by enemies); the run continues on the death sequence |
| `wtwhirl` | Wanton Destruction | level 5, `$WHIRL.MAP` (Chinatown) | 1 | 622 / 4536 / 678 | alive, health 100 |
| `dmtank` | SW deathmatch | level 23, `TANK.MAP` (Heavy Metal), WangBang with respawn, no monsters, markers on, nuke on, no limits | 2 | 151 / 1622 / 238 | player 0 dead (kills -1: killed itself), player 1 health 94; peak 439 live sprites |

Each set is one 600-tick run made from a controller script
(`sw/inputs/<set>-p<n>.txt`). The script was built closed-loop by
`capture.py route` and then frozen. It runs a fixed plan of action blocks:
idle, walk, run, strafe both ways, weapon key 2, fire, running jumps,
crouch-walk, look up and down and centre, walk while tapping operate,
turn 180, run, run while firing and turning, run, walk. Before each
movement block, 8 headings were tried and the one that went farthest from
the start and from earlier block ends was kept. In `dmtank` both players
follow the plan, and each turns toward the other before its two firing
blocks.

| Kind | Path | Content |
|---|---|---|
| manifests | `manifest/<set>.json` | oracle commit, submodules, patch hashes, build flags, compiler, binary hash; settings; SHA-256 of every data file the game read (`SW.GRP`, `WT.GRP`, and for Twin Dragon every linked `dragon/` file); per capture the input files, map-start `state` (counts, settings, map CRC and size, start positions), `end` (health, deaths, kills, krand draws, last hashes), `peaks`, and every file's size and SHA-256 |
| packets | `input/<set>-<run>-p<n>.txt` | the input packets of player n, tick by tick (below): **the replay input** |
| snapshots | `snap/<set>/<run>-t0.snap`, `-t300`, `-t600` | world tables at map start (tick 0), mid-run and at the end |
| trace | `trace/<set>/<run>.trace` | every tick: inputs, players, generators, sprites, sector heights, wall positions, state hash, world hash |
| hashes | `trace/<set>/<run>.hashes` | text, one line per record: `tick statehash worldhash` (16 lower-case hex digits each) |
| shade rows | `shade/bullet.shaderow`, `manifest/shade.json` | the shade-row fixture (below) |
| recorded calls | `sim/snap/<set>/<run>-t<tick>.snap`, `sim/api/<function>/<set>-<run>-t<tick>.probe`, `sim/manifest/probes.json` | `docs/specs/oracle-fixtures.md` 7 layout (functions 23-26: `docs/specs/sw-sim.md` 3); the snapshots equal the capture sets' own |
| allocations | `sim/manifest/heap.json` | per map of the three games, 3,000 ticks of zero packets: bytes, blocks and USER records at map start and at peak (`docs/specs/sw-sim.md` 6) |

Checks made by every capture: the run from the controller scripts and a
second run fed only the recorded packets give byte-identical traces. Every
trace record is rebuilt from the differences and its state hash
recomputed. The packet files equal the trace's inputs. The snapshots at
ticks 0, 300 and 600 agree with trace records 0, 300 and 600 (live sprites,
`randomseed`, draws, clock), and every sprite list in them is walked. The
loaded map file is checked by CRC. `verify` makes two fresh captures and
compares every file with the fixture tree. `check` re-reads every file
named by the manifests (sizes, SHA-256, full trace parse and hash, `.hashes`
against the trace, snapshot lists, packet tick counts). Its negative
control is one flipped byte in a trace, which must be caught.

Last state hashes (record 600): `swbullet` `3ef39af0e4152cb1`, `tdwhirl`
`b29eefe49fd7dc64`, `wtwhirl` `53e3058fcd7397e9`, `dmtank` `620b1de64b4c3250`.

## Layouts

All binary files are little-endian, with no padding. Sector (40 bytes),
wall (32 bytes) and sprite (44 bytes) records are the Blood oracle's
(`docs/specs/oracle-fixtures.md` 5), in jfbuild's field order (`filler`
where NBlood has `fogpal`/`blend`).

**Packets** (`input/*.txt`, job `packets`/`record`): text, `#` comments,
`count vel svel angvel aimvel bits` per line for `count` ticks. This is the
game's own per-tick input packet (`SW_PACKET`) as it goes into the player's
input queue. `vel`/`svel` are world-x/world-y momentum (i16), not
forward/strafe. `angvel`/`aimvel` are i8. `bits` holds the sync bits (i32):
0-3 weapon key + 1, 4-6 inventory hot key + 1, 8 centre view, 12 look up,
13 look down, 16 run, 17 shoot, 18 operate, 19 jump, 20 crawl, 25 turn 180,
31 space bar (set with operate); the full list is in `sw/USAGE.txt`. A port
replays a set by putting these packets into its input queue, one per player
per tick, with the settings above.

**Controller scripts** (`sw/inputs`, job `input`): `count forward strafe turn
aim bits`. The oracle turns forward/strafe into the packet's momentum with
the player's angle before the tick, exactly as the game's `getinput` does.
Only the oracle reads these; the fixtures hold the packets.

**Trace** (`.trace`): header, 32 bytes: `B64T`, i32 version = **2**,
`numsectors`, `numwalls`, NP = 48 x players, sprite block size 64, R =
records (ticks + 1), NI = 5 x players. Then R records (record 0 is the
state at map start; sprite, sector and wall parts are differences from the
previous record, and record 0 lists everything):

| Part | Type | Content |
|---|---|---|
| tick | i32 | k |
| input | NI x i32 | per player: `vel`, `svel`, `angvel`, `aimvel`, `bits` of the packet consumed in tick k (zero in record 0) |
| players | NP x i32 | 48 fields per player, below |
| generators | u32, i32 | `krand` draws since map start, `randomseed` |
| live | i32 | live sprites (`statnum` < 1024) |
| changed | i32 C, C x 64 bytes | new or changed sprite blocks, ascending index: i32 index, 44-byte sprite record, i32 `xchange`, `ychange`, `zchange` (the game's per-sprite movement vector), i32 health (-1 = no game record) |
| removed | i32 D, D x i32 | indices no longer live, ascending |
| sectors | i32 S, S x 16 bytes | i32 index, i32 `ceilingz`, `floorz`, i16 `ceilingheinum`, `floorheinum` |
| walls | i32 W, W x 12 bytes | i32 index, `x`, `y` |
| state hash | u64 | FNV-1a 64 over tick, the player fields, the two generator words, L, every live sprite block ascending, every sector's four values, every wall's x and y (the Blood rule, `oracle-fixtures.md` 8.4); the input is not hashed |
| world hash | u64 | FNV-1a 64 over the engine tables in full: every sector record, every wall record, every live sprite as i32 index + 44-byte record (ascending), `headspritesect[0..numsectors-1]` (i16), `headspritestat[0..1024]` (i16), for every live sprite ascending its `prevspritesect`, `nextspritesect`, `prevspritestat`, `nextspritestat` (i16), then the free list (status 1024) walked from its head, one i16 per slot |

Player fields (i32, in this order): `x y z ang sectnum horiz horizbase
horizoff xvect yvect jump_speed jump_count z_speed hiz loz lo_sect hi_sect
lo_sprite hi_sprite flags flags2 health max_health armor wpn_flags weapon
weapon_type wpn_first_type inventory_num key_mask kills dive_tics sprite
bob_z ammo0..ammo13`. `lo_sect`/`hi_sect` are the sector indices of the
floor and ceiling found under and over the player (-1 none), and
`lo_sprite`/`hi_sprite` the sprite indices. `health` and `weapon` come from
the player sprite's game record. `key_mask` bit k is set when key k is held.
`horiz` is 100 when level.

**Snapshot** (`.snap`): the Blood layout (`oracle-fixtures.md` 5), `B64S`
version 1, with these header differences: `MAXSECTORS` 4096, `MAXWALLS`
16384, P = the sprite pool (4096). Offset 48 holds `krand` draws since map
start (Blood: `wrand`). Offset 52 holds `totalclock` = 3 x tick. Offset 68,
the engine compatibility number, is 0. Tile records come from jfbuild's
`picanm` (byte 7: speed in bits 0-3, type in bits 6-7). At tick 0 the free
list does not start after the map's sprites: map start frees and reuses
slots. For example, `swbullet` has 788 live sprites, the highest live
index is 1057 and the free list starts at 904. A port must rebuild the
lists exactly as the game does.

**Shade rows** (`shade/bullet.shaderow`, text). From player 0's start on
`$BULLET.MAP`, the farthest solid one-sided wall hit by a level ray is
found: wall 1978, `pal` 21, 21,049 units away, visibility 512. Sprites in
the way and animated or x-flipped walls are skipped. That wall's tile is
filled with one colour, the colour whose 32 rows differ most. The classic
renderer then draws the view at 640x480 once per shade. The centre pixel is
read back, and the rows of the wall's lookup table that give that pixel
are listed. The distance row is 20 at shade 0. Shades -128, -20, -5, 0, 4,
8, 12, 16, 20, 24, 28, 31, 32, 40, 64 and 127 give rows 0, 0, 15, 20, 24, 28,
then 31 for every shade from 12 up. So row = clamp(distance row + shade, 0,
31): 32 rows, no halving (`docs/specs/sw-data.md` 3).

**Palette data for the cook** (`$B64_WORK/data/sw-derived/`, `capture.py
derived`): `palookup.bin` in the `SWPL` layout of `docs/specs/sw-data.md` 2
(32 rows; 31 tables: pals 0-11, 13-30, 32), `transluc.bin` (65,536 bytes),
`manifest.json`. Both are dumped after the game's boot, before any map.
They are identical for the three games. The pal 0 table is PALETTE.DAT's
shade table and `transluc.bin` is PALETTE.DAT's translucency table, byte
for byte.

The trace, packet and hash layouts here are dirty-side documentation. A
clean- or game-readable spec of them (as `docs/specs/oracle-fixtures.md` is
for Blood) is Main's to write from this section.

## Adding a capture

Add an entry to `SETS` in `sw/capture.py` and run `capture.py route <set>`
(the scripts go to `sw/inputs/`). Then run `capture.py <set>`, `capture.py
verify <set>` and `capture.py check`. A new exported quantity needs four
things: the exporter (edit a copy of the vault tree, then `sw/mkpatch.sh
<tree> <patch>`, then `sw/build.sh`), the reader in `sw/swfix.py`, the
manifest keys in `sw/capture.py`, and its layout here.
