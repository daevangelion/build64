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
| `menues.c` | 4,539 | not ported (front end: engine/ui; saves: `dukesave.c`, section 2.4) |
| `rts.c` | 264 | not ported: no cart has taunts (Main 2026-12-06); the taunt paths (game.c's network message, game2.c's Alt + F keys and their 7-tick counter) are PC-only (`DUKE_PC_FRONTEND`) |

PC-only code is fenced with `DUKE_PC_FRONTEND` (never defined): game.c's network packet loop,
PC input sampling, sync check, frame-rate and coordinate read-outs, shareware screens and PC
shutdown, typed messages, the PC quote lines (`operatefta`), the PC frame (`moveclouds`,
`displayrest`, `drawbackground`, the floor-over-floor rooms, `displayrooms`; section 2.3);
game2.c's typed cheats, non-shared keys, command
line, start-up, logo, `app_main`, demos, `moveloop`, the order and bonus screens and the PC
controller set-up; player.c's `getinput`; sounds.c's device start-up and shutdown; premap.c's
loading screens, `loadboard`, the window title and the frame drawn inside `enterlevel`;
global.c's PC music buffer.

Port glue (new): `b64duke.h` (the older engine names on b64/), `b64duke.c` (wrappers, the
counted `krand`), `dukeutil.c` (pragmas.h's fill/copy helpers, string helpers), `dukelib.h` and
`compat/*.h` (stand-ins for the original's library headers), `stubs.c` (section 3),
`b64game.c` (b64/game.h; the front end's services: episodes and skills from the CON,
levels E1L1..E1L7 and E2..E4 L1..L11 by their CON file names, `game_level_stats` with the
original's 26-a-second times as engine ticks, `game_new`'s skill the menu's index, the game's
less 1; duke-ui.md 4.2, 4.3), `dukeinput.c` (`game_declare`, the packet), `dukecon.c` (the CON
image), `dukehash.c` (the oracle's hashes), `b64view.c` (the view, section 2.3), `dukesave.c`
(saves, section 2.4), `tool/con.c`, `test/host.c`, `test/replay.c`, `test/viewcheck.c`,
`test/saves.c`.

## 2. Bring-up state

### 2.1 The CON image (`make duke-con OUT=DIR [DUKE_GRP=FILE]`)

`tool/con.c` runs the game's own compiler (gamedef.c `loadefs`, as `compilecons` does) on the
GRP's GAME.CON (with DEFS.CON, USER.CON) and writes `DIR/con.bin` (layout in `dukecon.c`:
`DCON`, version 2, the three files' SHA-256, the 16,207 script words big endian with their
encoded positions, the 207 tiles with an actor as a sorted list of tile, type and entry, the
compiler's numbers, then the string tables packed: names, message slots, betaname),
`DIR/con-names.txt` (425 sound, song and map names) and `DIR/con-sounds.txt` (the 374 defined
sounds: number, file, pitch start and end, priority, flags; the cook's UI sound records).
Measured: 16,207 words, 1,795 labels (never in the image), script words' SHA-256
`c797e030…0c60` (duke-data.md 7's), image 80,372 bytes (version 1: 121,340). At run time
`duke_con_load` reads the image through `eng_res(ENG_RES_CON, 0)` at `game_init`: the cart
runs the words in place (big endian), the host swaps them into a copy.

Version 2's bytes: header 120, script words 64,828, actor list 1,656 (207 x 8; version 1 kept
5,125 entries and types, 25,628), numbers 4,088 (par and designer times, the sound table's
pitches, priorities, flags and volumes, 23 scalars), strings 9,680 (sound files 5,328, quotes
2,452, songs 640, level names 616, level files 500, episode and skill names 136, betaname 8;
version 1's fixed-size arrays were 26,676). 16-bit script words would save about 30 KB more
(12,157 words fit 16 bits, 4,015 are encoded positions below 16,207, 35 numbers reach 65,536):
not done, the interpreter reads the words as `int` at 234 `insptr` sites and the actor records
keep encoded positions the hashes see.

### 2.2 The host harness and the oracle's sets

`make duke-host`, `make duke-run [DUKE_MAP=e1l1] [DUKE_TICKS=600]`, `make duke-trace`.
`duke-host` reads DUKE3D.GRP at run time (TABLES.DAT checked against the generated tables,
PALETTE.DAT, ART headers with tile 560 empty as the cook writes it, the v7 map), binds the
world as the engine's loader does (pool 2,048, head lists, BUILD_VARIANT_3DR, the start sector
by `updatesector`), then `game_init`, `game_new(0, 1)` (the front end's skill index: the
game's skill 2, LET'S ROCK) (or `game_new_match` for 2+ inputs:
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

### 2.3 The view (`b64view.c`, docs/specs/duke-view.md)

`game_view` is displayrooms' camera at the latest state (duke-sim.md 1.4: fraction 65,536, so
the original's interpolation of moving sectors changes nothing and is not run): position,
look-aside, view height, earthquake, the shrunk eye, the 4-step clamps, `horiz` -99..299, the
camera through a security camera (4.3, `horiz` 100 + its shade), third person (game.c `view`,
the pull-back per player as view state, the simulation's resets taken over), tilt
(`rotscrnang` with screen tilting on), the base palette id (`ps[].palette`: 0, 1, 5), the tint
(9.3: fade, else spit), `over_side` NONE (2.3), no tile views (view screens show their ART
still, Main 2026-12-06). It also works out the values of the engine's duke-view.md 13 fields:
the mirror (3.2: nearest by the wall's first point, none when that one is broken), the field
of view (1<<22)/(yrepeat+28), the live sky (`pskybits`, `pskyoff`, `parallaxyscale`, sticky
scale by premap.c), the cloud sectors' ceiling panning (6.3, offsets stepped once per 7 clock
units by the viewer's angle), handed over in the engine's fields `mirror` (k + 1, -1 none),
`fov_q16`, `sky_bits`/`sky_scale`/`sky_off` and the cloud sectors' surface overrides with
`GAME_SURFACE_PAN` (`xpan`/`ypan`). `game_view_sprites` runs game2.c `animatesprites` on
the engine's list (mirror flag in the mirror and tile passes; "not drawn" is cstat bit 15;
appends bounded by the list's capacity). `game_draw_2d`: the camera overlay or the weapon
(player.c `displayweapon`) and scuba mask on ENG_2D_VIEW, the status bar or mini HUD and the
inventory bar (game.c `coolgaugetext`, redrawn whole every frame) on ENG_2D_HUD_BOTTOM, the
frag bars on ENG_2D_HUD_TOP, the crosshair (`eng_crosshair`, ENG_2D_VIEW | ENG_2D_BLEND50).
Quotes: game.c `FTA` sends a new quote to the player's view with `eng_msg_to` (kill quotes
115, 116 at priority 1), `adduserquote` with `eng_msg`. Defaults the view reads (b64game.c
game_init): screen size 8, screen tilting and shadows on.

Drawing writes no game state (duke-view.md 12): the frame's visibility and flash end are the
view's per player (relaxed after each drawn frame, the simulation's writes taken over when its
value or `lastvisinc` changes); the actors' displayed pictures are `duke_view_dispicnum`
(4,096 x 2 = 8,192 B of bss, outside the state row), written by the simulation wherever it
writes the record's `dispicnum` (EGS, spawn, gamedef.c's -4 and 0) so a reused slot starts
afresh; the player sprite's view offset is on the list entry; the clouds' offsets are the
view's; the static flips and weapon shake use the view's own generator.

`make duke-view` (test/viewcheck.c; host `--pic DIR`, `--view-record FILE`, `--view`,
`--view-poison N`, `--pic-shift N`). Measured 2026-12-06: the camera records of the four
pose sets (40 `.pose` files: player 0 at ticks 0, 300, 600 at both sizes and 4 posed cameras
at tick 0, each drawn 16 times at its tick as the oracle's jobs) all agree (camera, eye height
by the 5.1 rule, visibility including the relaxation after a shot, field of view, sky); the
`pic/e1l1` and `pic/e2l1` start records (mirror list, mirror chosen, sky offsets and scale,
visibility) equal. The five oracle sets replayed with every player's view drawn after every
tick (camera, mirror and own pass, 2D layer): every record equal, the world, tile and row bytes,
the settings record and the hash unchanged by each frame, the status bar drawn, the player's
sprite hidden in its own view and shown in the mirror. Negative controls caught: a view that
writes the player's visibility, an actor record's `dispicnum` (outside the hashes: caught by
the byte check), a sector's panning; a camera moved by one unit.

### 2.4 Saves (`dukesave.c`, docs/specs/duke-save.md)

`game_save`, `game_save_sink`, `game_load`, `game_save_tables`, `game_save_free` on the engine's
save path (5.1), in code unit `gsave`. The stream (5.2, layout in `dukesave.c`): a header with
the compiled script's CRC-32 (`duke_script_crc`, computed at the CON load: 1,738,266,956, the
oracle's; another script's save is refused), the globals the simulation reads (the generators
and the draws since map start, the every-other-tick counter, the ticks since map start that
give `totalclock`, the conveyor friction, the counters), `user_defs` (a load keeps the front
end's options: parental lock, auto-run, crosshair, screen size, brightness, detail, mouse
flip), the player record, the start records, frags, cyclers, animated walls, effector points,
sprite queue, mirrors, clouds, the 64 sector animations and the interpolation list (targets as
tokens of table, index and member), the world tables and lists, the 2D map's sector bits, the
actor records. Free records (5.3): sprite slots keep picnum, filler, sectnum, statnum; actor
records keep the hit angle, floorz, ceilingz. Single player only (5.6).

The load differs from the reference's (section 2's rule): it puts the every-other-tick counter,
`totalclock` and the generators back as saved, rewrites no animated wall and resets no timing
state; the effects stop and the level's song starts again (duke-audio.md 6.2); the view takes
the loaded visibility, flash and pull-back over and its displayed pictures from the actor records.
A new game (`game_new`, `game_new_match`) zeroes the state row's tables but the message slots,
and the flash clock, the pull-back and the god switch: the state a new process starts from, so
the base is the same whatever was played before (7.2.5; the oracle's runs start there).

`make duke-save` (test/saves.c; host `--save-at T,...`, `--save-neg KIND`, `--god`): every
point of section 7.1 saved, the base rebuilt (map, `game_new`, map start) and compared with the
first map start's byte for byte, XOR, free records cleared, coded, loaded; every later tick's
three hashes equal `save/trace/<set>/cont.hashes`. Negative controls caught: the reference's
every-other-tick reset (e1l1 at 302), its wall rewrite (e2l1 at 301), Blood's keep ranges
(e2l1 at 301).

## 3. Stubs (stubs.c)

| # | What | Replaced by |
|---|---|---|
| 3.1 | video globals and the PC renderer's calls the ported code names (drawrooms, setview, palettes, tile cache) | game_view, game_view_sprites, game_draw_2d (`b64view.c`, section 2.3; `rotatesprite` is `eng_rotatesprite` there, inside game_draw_2d only); `loadtile` is `eng_tile_hint`; `allocatepermanenttile` sets the run-time tile's size |
| 3.2 | events, timer, group-file reads, network sends | the engine's frame loop, `eng_res`, the engine's network |
| 3.3 | the audio library with no device (FXDevice, MusicDevice -1; sound and music switches off; a voice always available; `FX_SetReverb` nothing, N7) | sounds.c's sound layer on the engine's voices (duke-audio.md; `duke_snd_tick` each tick), outside the state row |
| 3.4 | menues.c's menus, `palto`, `playanm`, `dobonus`, demos, the multiplayer save request (bit 17, never sent), `lastsavedpos` -1 (a death restarts the map) | engine/ui, B64V cutscenes, game_save/game_load |

## 4. Changes to ported code

- The v1.3d shareware GRP uses the same CON compiler and DCON v2 layout.
  Section 42's edition word is 1 for shareware and absent for Atomic;
  the loader checks for CON conversion 13 and 14 respectively. Shareware
  exposes only L.A. Meltdown's six packed slots despite the additional
  names in USER.CON. Secret exits and returns keep their CON/map routing
  when the target exists; the boss or the episode boundary returns to the
  title instead of asking for an unavailable map. The 1.3d `sizeto`
  compatibility rule no longer writes to the in-place script.
- `duke_random_scrap` sequences the seven old `RANDOMSCRAP` draws before
  `EGS`. In the E1L1 oracle trace at tick 111, all 16 pieces from fan
  sprite 553 use right-to-left argument order (`zvel` through `x`).
  Without sequencing, N64 GCC chose the opposite order even though the
  draw count and final seed matched.

- Tile sizes read as `tilesiz[t].x/.y` (the engine's table); `picanm[t].num/.sf`.
- `script` is a pointer to the CON image's words outside the compiler build (`global.c`,
  `duke3d.h`); a tile's entry and actor type are looked up in the image's actor list
  (`ACTORSCR(t)`, `ACTORTYPE(t)`: a binary search of 207 records); the name tables are
  pointers into the image.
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
Gameres: the CON image (80,372 B, 2.1) is read in place: script words (cart; the host keeps a
swapped copy), the actor list and the strings, through 595 name pointers (2,380 B, image);
only the numbers, the message slots and betaname are copied.
Removed from the image: the PC tile cache arrays (the camera tile's two words remain), the demo
buffer, the PC music buffer; the input queue is 2 packets (MOVEFIFOSIZ, was 256: no network
prediction in the game).

### 5.2 Image and units

`make elf B64_GAME=duke B64_TEST=0`, size_gate (2026-12-07, pool 4,096, with the view, the sound
layer and MIDI music): resident **707,512 B** (text 559,176, rodata 49,364, data 17,492, bss
78,116) against the 712 KiB row (729,088 B): 21,576 B free. Without the view unit and with the
original's voice tables it was 732,088 B: the voice counts and owners (`Sound[]`,
`SoundOwner[]`, 23,400 B) are never written under R1 and are gone (`ifnosounds` answers as
their zeros did: false for sprite 0 only), the PC sound cache's loader is PC-only.
Code unit `view` (closure of every map start, `eng_code_units` in `game_map_start`): the code
only the view's resident entries reach (`animatesprites`, `displayweapon` and the weapon
animations, the status bar, mini HUD, inventory and frag bar, `view`, `cameratext`, the view's
helpers; about 28 KB of text). `game_view`, `game_view_sprites` and `game_draw_2d` stay
resident: engine units (init, net) name them. The guard checks the closure too; `duke-view`'s
negative control draws with the closure empty and is stopped. Code unit `gsave` (transient,
`game_decl_t.save_unit`): a save's stream (section 2.4).
Code frames (tools/cook/codefit.py on a `--no-audio` pack, 2026-12-07): view 7 pages, gstart 3,
gsave 1 of 32 frames; all 41 maps start in single player (used 10, pause 8, need 18) and in a
match (used 12, pause 5, need 17), peak 10 and 12; the negative control on E1L1 fits with its
slack planted and fails with one frame more, gsave counted as 19 pages fits, 20 fails.
`test/run/unit-refs.py`: PASS (11 units, both controls caught).
Code unit `gstart` (`dukeunit.h`, `units.def`; 3 pages, transient): game_init's rows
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

- Front-end hooks and bots wait on SpecDuke2's specs.
- Sound: the pause path and BONUSMUSIC follow the front end's music option.
