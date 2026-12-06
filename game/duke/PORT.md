# game/duke: port working table

Reference: the Duke Nukem 3D game sources at 55c5f95 (`$B64_WORK/ref/duke-game/src`, 22 files,
39,256 lines; `docs/PROVENANCE.md` 5). Licence GPL-2.0-only (`LICENSE`). D30. Stage: bring-up
(host simulation equal to the oracle; no cart build yet).

## 1. Files

Every reference file is ported unchanged except as listed in section 4, with two header lines
(SPDX, "Derived from Duke Nukem 3D src/<file> at 55c5f95"). CRLF line ends became LF. Build
settings mirrored from the oracle (`duke-oracle-fixtures.md` 1, 12): plain char unsigned,
`-fno-strict-aliasing`, `-fwrapv`.

| Reference | Lines | Verdict |
|---|---:|---|
| `actors.c`, `player.c`, `sector.c`, `premap.c`, `global.c`, `sounds.c`, headers | | port |
| `game.c` | 10,422 | split under provcheck's 256 KiB: `game.c` (lines 1-3,294: text, status bar, messages, map-start helpers, EGS) and `game2.c` (spawn onwards; game.c's names it uses are declared at its top) |
| `gamedef.c` | 3,379 | the run time (parse, execute, move, ...) is game code; the CON compiler is fenced with `DUKE_CON_COMPILER` and built only into the host tool (section 2.1); the tool leaves the run time out (`DUKE_CON_TOOL`) |
| `menues.c` | 4,539 | not ported (front end: engine/ui; saves: SpecDuke2's save spec) |
| `rts.c` | 264 | not ported yet (RTS taunts) |

PC-only code is fenced with `DUKE_PC_FRONTEND` (never defined): game.c's network packet loop,
PC input sampling, sync check, frame-rate and coordinate read-outs, shareware screens and PC
shutdown, typed messages, the PC frame (`displayrest`, `drawbackground`, `view`, the
floor-over-floor rooms, `displayrooms`); game2.c's typed cheats, non-shared keys, command
line, start-up, logo, `app_main`, demos, `moveloop`, the order and bonus screens and the PC
controller set-up; player.c's `getinput`; sounds.c's device start-up and shutdown; premap.c's
loading screens, `loadboard`, the window title and the frame drawn inside `enterlevel`;
global.c's PC music buffer.

Port glue (new): `b64duke.h` (the older engine names on b64/), `b64duke.c` (wrappers, the
counted `krand`), `dukeutil.c` (pragmas.h's fill/copy helpers, string helpers), `dukelib.h` and
`compat/*.h` (stand-ins for the original's library headers), `stubs.c` (section 3),
`b64game.c` (b64/game.h), `dukeinput.c` (`game_declare`, the packet), `dukecon.c` (the CON
image), `dukehash.c` (the oracle's hashes), `tool/con.c`, `test/host.c`, `test/replay.c`.

## 2. Bring-up state

### 2.1 The CON image (`make duke-con OUT=DIR [DUKE_GRP=FILE]`)

`tool/con.c` runs the game's own compiler (gamedef.c `loadefs`, as `compilecons` does) on the
GRP's GAME.CON (with DEFS.CON, USER.CON) and writes `DIR/con.bin` (layout in `dukecon.c`:
`DCON`, version 1, the three files' SHA-256, the 16,207 script words big endian with their
encoded positions, per tile 0..5,124 the actor entry and type, then every global the compiler
writes) and `DIR/con-names.txt` (425 sound, song and map names). Measured: 16,207 words, 1,795
labels, script words' SHA-256 `c797e030…0c60` (duke-data.md 7's), image 121,340 bytes. At
run time `duke_con_load` reads the image through `eng_res(ENG_RES_CON, 0)` at `game_init`:
the cart runs the words in place (big endian), the host swaps them into a copy.

### 2.2 The host harness and the oracle's sets

`make duke-host`, `make duke-run [DUKE_MAP=e1l1] [DUKE_TICKS=600]`, `make duke-trace`.
`duke-host` reads DUKE3D.GRP at run time (TABLES.DAT checked against the generated tables,
PALETTE.DAT, ART headers with tile 560 empty as the cook writes it, the v7 map), binds the
world as the engine's loader does (pool 2,048, head lists, BUILD_VARIANT_3DR, the start sector
by `updatesector`), then `game_init`, `game_new(0, 2)` (or `game_new_match` for 2+ inputs:
dukematch, monsters off, items respawn, markers, friendly fire), `game_map_start`, and
`game_tick` per tick with the recorded packets. Every record's three hashes (DOF 4.2,
`dukehash.c`) are compared with `play.hashes`; on a mismatch the trace is rebuilt to that
record and the differing player fields, globals, sprite blocks, sectors and walls are printed.
Level exits are undone and counted as the oracle does; `--restart` restarts the map after a
single player's death (the `long` set).

Measured 2026-12-06 (fixtures of oracle binary b1bc5e23…): e1l1, e1l2, e2l1, dm (E2L11, two
players) 601 of 601 ticks equal (all three hashes, every record 0..601); long (E1L1, 10,000
ticks, two restarts) 10,001 of 10,001 records equal. Negative controls (e1l1 and dm, packets
one tick late from tick 20) caught at tick 21.

Findings the replay needed:
- The world hash walks the oracle's free list of 4,096 slots: the port's 2,048-slot list
  followed by 2,048..4,095 (never taken; `dukehash.c`).
- The sound switch is simulation state: each MUSICANDSFX sprite's second counter copies
  `SoundToggle` every tick (actors.c movefx). The oracle runs with sound and music off and
  `FX_VoiceAvailable` answering yes (ambient sprites set their first counter at tick 1): the
  port keeps both (stubs.c), so playback must come from outside the simulation (audio spec).
- `krand` draws (DOF global 0) count from a map's first start; a restart keeps counting.

## 3. Stubs (stubs.c)

| # | What | Replaced by |
|---|---|---|
| 3.1 | video globals and the PC renderer's calls the ported code names (drawrooms, rotatesprite, setview, palettes, tile cache) | game_view / game_draw_2d from SpecDuke2's view spec (not written yet); `loadtile` is `eng_tile_hint`; `allocatepermanenttile` sets the run-time tile's size |
| 3.2 | events, timer, group-file reads, network sends | the engine's frame loop, `eng_res`, the engine's network |
| 3.3 | the audio library with no device (FXDevice, MusicDevice -1; sound and music switches off; a voice always available) | snd.h playback outside the simulation (SpecDuke2's audio spec) |
| 3.4 | menues.c's menus, `palto`, `playanm`, `dobonus`, demos, the multiplayer save request (bit 17, never sent), `lastsavedpos` -1 (a death restarts the map) | engine/ui, B64V cutscenes, game_save/game_load |

## 4. Changes to ported code

- Tile sizes read as `tilesiz[t].x/.y` (the engine's table); `picanm[t].num/.sf`.
- `script` is a pointer to the CON image's words outside the compiler build (`global.c`,
  `duke3d.h`); the per-tile entries `actorscrptr` point into it.
- `gotpic` and the `show2d*` bit arrays are cleared by the bound map's sizes (the original's
  `sizeof` of arrays; the engine's are pointers).
- `enterlevel` takes the start from the bound map (`duke_load_level`) in place of
  `loadboard`; the frame it drew and the window title are fenced.
- `gameexit` ends the run with `sys_error` naming the message.
- `krand` counts its draws (`duke_krand`, DOF global 0) around the engine's 3DR generator;
  the utility library's distances are the engine's `build_dist2d/3d`.
- funct.h's own declaration of `updatesectorz` removed (the engine's; int32_t is long on the
  cart).
- Debt: the sources compile with `-w` (implicit declarations stay errors).

## 5. Rows, image and code units

### 5.1 Rows (`dukemem.c`)

Game state row (`eng_game_state_alloc` at game_init, zeroed): the actor records (4,096 x 72),
player records and starts (16 each), effector points (2 x 2,048 i32), cyclers, animated walls,
the debris queue (1,024), frags (16 x 16), the message slots (192 x 64: compiled, some written in
play) and the view's interpolation lists (3 x 2,048): **373,056 B** (`duke-host` prints it).
The records hold no pointers (the player's base palette is an id, `DUKE_PAL_*`); the
interpolation lists point at world fields (view state). Map row (`eng_map_alloc` at every map
start): the bots' sector search, 2 x numsectors x 2 B, at most 3,392 B (E4L10, 845 sectors).
The engine's map row for the sprite pool of 4,096 (duke-sim.md 5.2): the sprite table 180,224 B,
the side storage (lists, bit arrays, caches) 49,968 B on E4L10 (E4L9 49,600, E2L8 48,880).
Gameres: the CON image (121,340 B) is read in place: script words and per-tile actor entries
(cart; the host keeps swapped copies), the actor types and the name tables (levels, files,
sounds, songs, episodes, skills); only the numbers and the message slots are copied.
Removed from the image: the PC tile cache arrays (the camera tile's two words remain), the demo
buffer, the PC music buffer; the input queue is 2 packets (MOVEFIFOSIZ, was 256: no network
prediction in the game).

### 5.2 Image and units

`make elf B64_GAME=duke B64_TEST=0`, size_gate (2026-12-06, pool 2,048): resident **700,568 B** (text
544,392, rodata 46,524, data 18,708, bss 87,596) against the 712 KiB row (729,088 B): 28,520 B free.
Code unit `gstart` (`dukeunit.h`, `units.def`; 16,384 B, 4 frames, transient): game_init's rows
and CON load (`DUKE_GSTART_BOOT`) and a map start (`DUKE_GSTART_LEVEL`: newgame, enterlevel,
prelevel, the player resets, the precache, the warp elevators). The harness builds the game with
`-finstrument-functions`; `test/guard.c` stops an entry into gstart outside `eng_code_run`
(exit 4): every `duke-trace` set runs with it, and its negative control (map-start code called
from resident code) is caught. No AI family needs a unit at this image size.

### 5.3 Combat peak (`make duke-fight`, test/fight.c)

The player invulnerable with every weapon and full ammunition, put in front of the next enemy
every 150 ticks, firing 3 ticks of 4 and changing weapon every 45 ticks; the hardest skill (4,
monsters respawn), 6,000 ticks. Measured 2026-12-06: E4L11 peak 1,382 live sprites, highest
index 1,382; E2L5 674 live, highest index 673; no fatal at a pool of 2,048. 1.5 x 1,382 = 2,073:
the pool is 4,096 (duke-sim.md 5.2, Main 2026-12-06), the original's own limit.

### 5.4 The oracle's game hash

DOF 7.1's moving surfaces (binary 20370d1a): kind 0 a sector field, 1 a wall field (sliding doors
move wall x and y), the record's index and the field's byte offset (`dukehash.c`). The world hash's
free list is the pool's own (4,096 = the oracle's).

## 6. Open

- The view, sound, saves, front-end hooks and bots wait on SpecDuke2's specs.
