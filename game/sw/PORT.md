# game/sw: port working table

Reference: the Shadow Warrior game sources at befcdd0 (`$B64_WORK/ref/sw-game/src`, 127 files,
130,730 lines; `docs/PROVENANCE.md` 5). Licence GPL-2.0-only (`LICENSE`). D28. Stage: bring-up.

## 1. Files

Every reference file is ported unchanged except as listed in section 4, with two header lines.
Build settings mirrored from the original: plain char signed, `-fno-strict-aliasing`, `-fwrapv`.

| Reference | Lines | Verdict |
|---|---:|---|
| `startgtk_game.c`, `GameListSource.h` | 803 | not ported (PC start-up window) |
| `brooms.c` | 738 | not ported (editor) |
| `swconfig.c`, `setup.c`, `common.h` | 909 | not ported (PC configuration, key set-up) |
| `demo.c`, `sync.c` | 1,212 | not ported (demos, PC sync check: stubs 3.3) |
| `menus.c`, `console.c` | 6,882 | not ported yet (front end, cheat console: engine/ui) |
| `anim.c` | 410 | its pacing and cues ported as `swcut.c` (`game_cutscene`, section 2.2); the ANM player is the engine's (engine/cut) |
| `rts.c` | 339 | not ported yet (RTS voices, S11) |
| `scrip2.c` | 953 | not ported yet (voxel and parental-lock scripts: the cook's, S8) |
| `save.c` | 1,301 | ported as `swsave.c` (game_save, game_load, game_save_sink, game_save_tables, game_save_free; section 2.4); the PC file, picture and header are not |
| `weapon.c` | 22,063 | split under provcheck's 256 KiB: `weapon.c`, `weapon2.c`, `weapon3.c`, `weapon_p.h` (prototypes and the externs a later part needs; generated from the reference's definitions, each part starts with the include lines and replays the earlier parts' preprocessor directives) |
| `game.c` | 5,982 | PC start-up, loader, key/title/menu/bonus/stat screens, packet loop, PC input and the 2D map fenced with `#ifdef SW_PC_FRONTEND` |
| `bunny coolg coolie eel girlninj goro hornet lava ninja ripper ripper2 serp skel skull sumo zilla zombie` (.c) | 17,715 | port; the families are code units (section 5.3; zombie stays resident) |
| `net.c` | | ported as `swnet.c` (header names src/net.c): an object named net.o under game/ would join the engine's `net` code unit (`engine/code/units.def`, `*/cart/game/*/net.o`) |

Port glue (new): `b64sw.h` (the older engine names on b64/), `b64sw.c` (wrappers), `swlib.h` and
`compat/*.h` (stand-ins for the original's library headers), `stubs.c` (section 3), `b64game.c`
(b64/game.h), `unported.c` (3.16), `swunit.h`/`swunit.c`/`swentry.h`/`units.def` (code units, 5.3),
`b64view.c` (game_view, game_view_sprites, game_draw_2d, from draw.c's drawscreen; section 2.1),
`palfade.c` (menus.c's SetFadeAmt and DoPaletteFlash, the flash state only), `test/host.c` +
`test/report.c` + `test/viewcheck.c` (harness), `test/guard.c` + `test/units.py` +
`test/unitcheck.py` (code units).

## 2. Bring-up state

Cart link: `make elf B64_GAME=sw` (game objects -Os, the oracle's char/aliasing/overflow flags,
`-w -fpermissive` as section 4 records, units from `units.def`); `make rom B64_GAME=sw` stops at
`test/run/size_gate` (the image row, section 5.3). `make sw-units` (after the elf) and
`make sw-unitcheck`: section 5.3.

`make sw-run [SW_MAP=...] [SW_TICKS=...]` (host, -m32): reads SW.GRP at run time (TABLES.DAT checked
against the generated tables, PALETTE.DAT, ART headers, the v7 map), binds the world with
`tw_world_new` (pool 4096, lists BUILD_LISTS_HEAD), `game_init`, `game_new(0, 2)`,
`game_map_start`, then `game_tick` with zero input, the state hash every 40 ticks.
`--grp WT.GRP` runs Wanton Destruction, `--loose DATA/dragon` Twin Dragon.
Measured 2026-12-05: all 76 maps (28 SW, 16 TD, 32 WT) start and run 3,000 ticks; same hashes on
a rerun; 0 domain faults except `tank.map` (2: hitscan meets alignment-48 sprites at map start, S7).
Input, the view (2.1), the level flow, sound (2.2) and saves (2.4) are connected since.

`make sw-trace`: the oracle's sets (`docs/specs/sw-oracle-fixtures.md`; reader in
`test/replay.c`, written from that spec and OF 8): the packets given to `game_tick` one per tick
as recorded packets (`game_input_t.packet`), every tick's state hash compared with `walk.hashes`; on a
mismatch the trace is rebuilt to that record and the differing fields are printed. Measured:
`game_state_hash` (`swhash.c`) is the oracle's state hash itself, member by member in
little-endian bytes (host = cart): the replay compares it with `walk.hashes` and with the
harness's own computation of the same rule, every tick.
swbullet, tdwhirl, wtwhirl and dmtank (two players, `game_new_match`, 3.14) 601 of 601 ticks
equal; negative controls (swbullet and dmtank, packets one tick late) caught at tick 21.
The harness hands the game what a cooked map pack holds (`docs/specs/sw-cook.md` 2 and 3): it
moves the marked sector groups (walls, sprites, start) and clears alignment 48 as the cook does;
the game's map start moves nothing (section 4). `--no-cook` keeps the groups as stored: the
swbullet set run so is caught at tick 0 (third negative control of `sw-trace`). `tank.map`'s two
domain faults are gone with the alignment rule.
`--census` prints a map's actor kinds, spawn triggers and sector objects after map start (section 5).
Every run ends with `sw-heap:` (the game state row in the oracle's terms, section 5.2).
`--pad-check` (in `sw-trace`) plays pad input from $bullet's start through `game_tick`: forward
along the facing, strafe +2048 to the facing - 512, turn 28 x 65536 = 39 angle units a tick (the
spec's 1,560 a second), next weapon by the original's rule, use = bits 18 and 31; `--pad-flip`
(strafe sign turned) is caught.
Levels (`swlevels.c`, sw-sim.md 4): the edition from `eng_edition` (the harness: `--loose` Twin
Dragon, `--grp WT.GRP` Wanton Destruction, a group with `SHADSW.BIN` the shareware, section 2.3)
sets GameVariant and, for Wanton Destruction, the
original's swap of the level table and episode names; episodes SW/WT 1-4 and 5-22, Twin Dragon
one from slot 5 with its 16 maps' own names, and a multiplayer episode (23-28; on WT also WDCTF,
WDDM01-03 by name); `game_stop_info` follows the original's level loop (exit slot, the serpent's
and Zilla's episode end at 4 and 20, the sumo's 11 -> 12, a death restarts). `--levels` (in
`sw-trace`, all three editions): every level names a map the data holds and every exit names the
next level; `--levels-break` (names with ".map") fails all 32.
Player fields 0-47 are taken from PLAYER/USER in `swhash.c` (`sw_player_fields`; field 31 is
`DiveTics`, 33 is `bob_z`); the sprite block's game part is USER xchange/ychange/zchange/Health.

### 2.1 The view (`b64view.c`, docs/specs/sw-view.md)

`game_view` is drawscreen's camera (interpolated with `eng_view_frac`: the world tables through
the original's dointerpolations, restored after the last view's 2D layer or by the next
game_view or game_tick, `sw_view_end`; the camera, last valid position, quake, visibility, remote,
third-person BackView, bob, recoil) plus what the original decides while drawing: the overlap
view (rooms.c `FAF_OverlapView`, sw-view.md 3.2 with the spec's recommendations: no view without
the marker across or two start sectors, no previous-frame test), the surface overrides (4.2,
GAME_SURFACE_MAIN) and flat floors (4.3, GAME_SURFACE_ALL), the flash tint (sw-sim.md 4.3, base
palette from
ENG_RES_PALETTE). `game_view_sprites` is analyzesprites and post_analyzesprites on the engine's
list per pass (mirror pass: the viewer's own sprite shown at the eye, 5.2); voxels from
`eng_tile_model` (7.1); the parental lock from ENG_RES_PLOCK (`sw_plock`, 7.2, only with the lock
on); "not drawn" (owner -1) becomes cstat bit 15 with the owner kept; sprite copies across
openings (3.5) are list entries of the frame's own view. `game_draw_2d`: the panel's sprites
(weapon, timed messages), the status bar drawn from the player's state each frame (panel.c
`PlayerDrawPanelInfo`, inv.c `PlayerDrawInventory`, the compass) in direct mode, the crosshair,
the dive meter; layers: status bar ENG_2D_HUD_BOTTOM, other status-area pieces HUD_TOP, the
weapon ENG_2D_VIEW, the crosshair ENG_2D_VIEW | ENG_2D_BLEND50 (sw-view.md 11: tile 2326 shade 10
corner-placed at the view window's centre, while `eng_crosshair()`, the front end's CROSSHAIR
row, default on from game_declare; not from outside or a camera). Per player: the far-sector list, the sprite copies, the eye, the
last valid camera, the third-person distance (the engine asks all views' cameras of a frame
before drawing them).

`make sw-view` (test/viewcheck.c): the picture fixtures of `bullet`, `shrine` and `tdtank` (26
poses at tick 0): the start camera from the player, each posed camera, overlap side, start sector,
camera, far height and far sectors in order, the override surfaces (sector, side, picture, bits),
no TV tile views and every TV screen at its ART size, the mirror table, MoveSkip2/4, voxel marking
of every listed voxel tile, the player's sprite hidden in the frame's own view and shown in a
mirror; all equal (measured 2026-12-06). The four `sw-trace` sets replayed with every player's
view drawn after every tick in the engine's order (fractions 0, 1/3, 2/3; every third frame
without a 2D layer, the next game_tick restoring the tables): the world, tile and sprite tables,
the game state row and the state hash unchanged by each frame, the oracle's hashes kept at all 601
ticks; eng_rotatesprite only from game_draw_2d, the status bar drawn. Negative controls caught:
the camera moved one unit, voxels off, and views that
write a surface's parallax bit, a camera sprite's turn or the player record. (With game_tick's
restore removed, swbullet's replay under --view fails at tick 3: measured once, not a target.)

### 2.2 Sound, music and cutscenes (`sounds.c`, `swcut.c`, docs/specs/sw-audio.md)

The sound layer is the original's sound code on b64/snd.h's Shadow Warrior part. The simulation
never reads playback (R1): `PlaySound` plays through the layer and returns -1; the FX_* stubs the
simulation still calls answer "not playing"; `_PlayerSound` sets and clears the talking state as
with no voice. Sound state lives outside the game state row: the 3D sound list's records in a
pool of 128 (`SndRecord`; the original allocated them in the game heap; the host's peak 79 on
$yamato/$dozer skill 3 fighting, sounds.c), the voice handles, the
layer's own generator for pitch and ambient intervals (the C library generator's sequence stays
the sound-off one). Voices: `voc_sample` entries through `eng_snd_voice_play` with the oracle's
mixer levels for pan and distance (3.3), pitch in 4-cent steps as 16.16 (3.4), the entry's
priority (ambient: less distance / 26); the upkeep every 8th tick re-pans, applies a per-voice
doppler shift (3.6) and restarts lost loops into min(32, voice count) slots. R2 gates: every site
that asked "still playing?" around its request (girls' lines and songs, Zilla's taunts, the prune
girl, the toilet girl, the second ripper's heart) keeps its voice in its own handle variable
through `PlaySoundGate` (the simulation reads that variable only through FX_SoundActive); the
player voice is one per player (`SndTalkVoice`), stopped by the death scream, leaving water and
landing after a long fall (`PlayerVoiceStop`); the nuke countdown's voice stops with the nuke put
away (`StopSoundNuke`); the rail gun's lock-on tone in DrawCrosshair. A record whose looping
sound lost its owner is dropped (the original ended the program). Ambient sounds and the level's
track (slot 0: one of slots 4-13's, the layer's draw) start at the first tick after a map start;
after a load the track is kept if it plays (a save rebuilds its base and loads back: no restart);
the tick that finishes a level stops the effects and plays track 3, or stops the music before a
boss cutscene. Music: the cart's CD tracks with loop/once and restart/keep (6); without the track
(a cart with no CD tracks, the shareware) the song file the game names through `eng_snd_song`
(D31: the original's MIDI path; the level's LevelSong at its start); the PC's OGG and
song-files-as-voices paths are gone. The boss meter (sumo.c BossHealthMeter) is drawn in the local
player's view by game_draw_2d; its "boss seen" flags and boss music are sound state the
simulation never reads.
`game_cutscene(anim)` (swcut.c, called by the front end: 0 after the logo, 1-3 from
`game_stop_t.cutscene`) gives `eng_cut_start` anim.c's holds (7.3), its cues as listener
sounds, the skip buttons (0: any, 1: Start or B, 2-3: none) and no brightness ramp (the cart has
no brightness option; Main 2026-12-06); 0 starts track 2 (keep), 1-3 stop effects and music;
the sumo's is refused with the parental lock on. A boss cutscene's end (`game_cutscene_end`, played
out or skipped) starts track 3.
`game_stop_info` names the cutscene (`game_stop_t.cutscene` = FinishAnim, 1-3) on the stop of a
boss's end (EXIT_NORMAL for the sumo, EPISODE_END for the serpent and Zilla); the next map start
clears FinishAnim, as EndGameSequence did after playing it.
`sw-host` runs with a host voice model (8 voices by the engine's voice rule, voices end only when
stopped or taken, every name a sample; `--no-sound` for none) and prints `sw-snd:` counts: the
four oracle sets keep all 601 hashes with sound on (2026-12-06: 27-46 voices started, 16-167
refused, 875-997 level and pitch changes per set).

### 2.3 The shareware (edition 3, docs/formats/src-sw-shareware.md)

One game build: `eng_edition() == 3` (sw-sim.md 4.1) sets GameVariant to the original's
shareware value at `game_init` (`swlevels.c`), so every `SW_SHAREWARE` test of the reference,
already ported unchanged, decides at run time. What it changes in the compiled game:

| Where | Shareware rule |
|---|---|
| `game.h` | MAX_LEVELS 4 (FindLevelInfo, InitLevel's wrap), MAX_SW_PLAYERS 4 (start points, the random respawn point, player lists); a local match has at most 4 players on every cart (SW_PLAYER_SLOTS), so the original's 4-player network check (MultiSharewareCheck) cannot fail |
| `weapon2.c`, `weapon3.c` | 14 routines return FALSE at once: the laser, rail and micro missiles' movers, the player's, Zilla's and enemies' rail, EMP, and the turrets' micro, rocket, fireball, rail and laser shots; a manned turret's kinds 2-6 fire nothing; the ring and cannon sounds left out |
| `sprite.c` | 6 pickup kinds removed at map start (rail gun and ammo, guardian head and its ammo, heart and its ammo) |
| `track.c` | the tornado and floor-morph sector objects not set up |
| `panel.c` | the rail gun's, flamethrower's and heart's panel routines return at once; selecting them shows the original's "Order the full version" message instead |
| `cheats.c` | all-weapons gives 0x207F; the level warp 1-4; `swroom` refused (CF_NOTSW) |
| `sumo.c`, `serp.c`, `zilla.c` | no boss music |
| `border.c` | the shareware's border tiles |
| `sounds.c` | PlaySong plays the cart's songs (`eng_snd_song`, D31: THEME.MID, E1L01-E1L04.MID): the original's CD path is registered-only, its MIDI path the shareware's |
| `swlevels.c` | episode 1 (slots 1-4); episode 2 listed with no levels (the original shows it disabled); the multiplayer episode slots 1-4 (the original's network levels 1-4); every boss's end ends the episode (EndGameSequence), an exit past slot 4 goes to slot 1 (InitLevel) |

Not ported (one front end, AGENTS.md; all inside `SW_PC_FRONTEND` or unported files): the order
screens and menu item, the episode-2 order text, the Sybex screen, the "no music" voice of the
music option, the shareware's demos and its map loading from the group only. `make sw-share`: the four maps of
`$B64_WORK/data/sw-shareware/SW.GRP` (the harness takes edition 3 for a group holding
`SHADSW.BIN`, the original's DetectShareware) start and run 3,000 ticks, then `--levels` and its
negative control. Measured 2026-12-06: 0 domain faults on all four, music track 0 throughout;
levels 8 maps, 0 failures.

### 2.4 Saves (`swsave.c`, docs/specs/sw-save.md)

Blood's scheme (S XOR base, free records, the engine's codec), code unit `gsave` (transient, run
by eng_code_run for one save or load). The stream is the records' in-memory bytes with every
pointer member replaced in place by a 4-byte token (engine records, sector objects and players
by index + 1, weapon pictures by list position, functions and constant data by the registry,
offsets in elements of the member's own type; a member of a record by record and member),
headed by the registry's fingerprint (saveable.c `Saveable_Fingerprint`; another refused).
Fixed parts first (globals with the timing state and the two level globals of 4, mirror table,
queues, wave and spring-board tables, MAXANIM animations, tracks, sectors, walls, the sprite
table, lists, 2D map bits, sector records, players, the sector objects the map set up, per
sprite its record slot, 1,280 record slots), then the weapon pictures, the per-wall shade and
rotation arrays, track points and interpolation lists. Record slots are reconciled at the map
start and every save, by sprite index (a record keeps its slot while its sprite has one; new
ones take the lowest free). `game_save_tables`: the sprite table (free slots keep sectnum,
statnum, filler: 4.1) and the record slots, at the offsets of the last save's count pass. A load
restores the timing state as saved (no reset), the draws since map start over the base's count,
the game settings but the sound options; the four weapon-picture functions the original left out
and text.c's StringTimer (a message's letters) are panel.c's registry (`saveable_panel_code`); a
light (light.h) is saved as the USER the original held (`sw_light_user`, its shades the light
record's) and rebuilt by `sw_light_load`. `make sw-save` (test/saves.c): every point of
the six save sets through the engine's path (base rebuilt and compared with the first map
start's byte for byte, F, coded, loaded), each later tick equal to the oracle's uninterrupted
run (the long sets with the god switch on, 10,501 ticks each); the negative controls seed,
timing and filler must differ. The sine-wave floors' phases (SectorSetup) bound their walk with
MAX_SINE_WAVE: `SIZ(SineWaveFloor)` of the pointer swmem.c made it was 0, the phases stayed -1
and $yamato's four wave sectors parted from the oracle at tick 1.
The registry (saveable.c and every file's `saveable_*` tables) is code unit gsave's read-only data
(`SAVEABLE_RODATA`, 6-byte data entries), so it costs no resident byte. It names only what the
cart links without it: 161 entries of functions and tables the cart's link drops (nothing can
point at them) and the five gspawn functions of sector.c and slidor.c (map-start code no
pointer member holds) are out; an entry would link the first and make a unit name the second.
Data entries are only what a saved member can point at (state tables, state groups, action
sets, personalities, attributes, weapon-picture states): the decision tables and the six
table pointers (sector, sprite, wall, Player, SectorObject, Track) are out.
Its words naming closure-unit functions are the one reference between units unitcheck allows
(32-bit data words of gsave: compared, never called). Each sprite's record slot is a table of
the game state row (`SwSpriteSlot`, swmem.c); the slots in use a 160-byte bitmap; the slot
owners only on gsave's stack. A record's pointer members are tables of runs (`PtrRun`: offset,
kind, count) one coder walks both ways. gsave (-Os as every game file): 16,156 bytes, 4 pages
(sw-unitcheck budget 4), declared as the game's save unit (`game_decl_t.save_unit`, swinput.c).
A second map start in one process (a save's base, a level change) first ends the running level
(b64game.c `SwLevelEnd`, TerminateLevel's memory part without the world tables: puser, sprite
and sector records, weapon pictures, tracks, lockout lists, interpolation lists;
the row's region starts over zeroed, `sw_mem_level_end`, fatal if a block is still live), runs
RunLevel's InitNetVars, a new game turns the god cheat off and starts the player records as at
boot, and every map start ends with the talking state off (whether its sounds spoke follows the
C library generator): the base is then byte for byte the first map start's whatever ran before.

## 3. Stubs (stubs.c unless named)

| # | What | Replaced by |
|---|---|---|
| 3.1 | video globals the game still names (xdim/ydim 320x200, the window, sky globals, waloff, palette tables), setview, setbrightness, makepalookup, loadtile, allocache, setgamemode, screencapture, printext256; the console and the 2D map are not drawn | game_view / game_view_sprites / game_draw_2d (b64view.c, section 2.1); the rest per S14 |
| 3.2 | menus, messages, StatScreen, CON_Message | engine/ui, eng_msg |
| 3.3 | demos (the recording in domovethings fenced, no demo buffer), PC sync check | not ported |
| 3.4 | keyboard, CONTROL_* (getinput is replaced: `swinput.c` builds the packet from game_input_t, sw-sim.md 2.2; recorded packets are used as they are) | engine/ui for the front end's keys |
| 3.5 | FX_*, MUSIC_*, CD_*, RTS_*: what the simulation still calls answers "not playing" and "no voice" (sw-audio.md R1); taunts (RTS) are online play's | the sound layer (sounds.c, section 2.2) on b64/snd.h |
| 3.6 | kopen4load and the other group-file reads | eng_res (S13) |
| 3.7 | packets, logging | engine/net, eng_log (S15) |
| 3.8 | (closed) `setspritez` is the engine's (sw-sim.md 3.2); `build_set_variant(BUILD_VARIANT_3DR)` at game_init (3.4-3.6) | - |
| 3.9 | (closed) `FindDistance2D/3D` (b64sw.c) follow `docs/specs/sw-support.md` 1 | - |
| 3.10 | `dragpoint` with three arguments (b64sw.c): the engine's with flags 0 | spec S2 |
| 3.11 | (closed) AllocMem/CallocMem/ReAllocMem/FreeMem (game.c) allocate in the game state row (`swmem.c`, section 5.2) | - |
| 3.12 | (closed) the game reads and writes `tilesiz[].x/.y`; `sw_tiles_bound` requires the bound tables to cover tiles 0..6143 (sw-sim.md 5.2) | - |
| 3.13 | (closed) `game_declare`: 40 Hz, GAME_PAD_SW, 10-byte packet; one game_tick is one game tick (sw-sim.md 1) | - |
| 3.14 | `game_new_match` (b64game.c): numplayers and the connect list as InitGame's after initmultiplayers, CommEnabled off (no network code; so auto-aim is player 0's only, as in the oracle's dmtank), Skill = -1 when monsters are off (MNU_StartNetGame), gNet: BLOODBATH/TEAMS = WangBang (TEAMS sets TeamPlay), COOP = co-op, weapons 0 = NoRespawn, weapons 3 or items 2 = SpawnMarkers, friendly_fire = HurtTeammate, frag_limit = KillLimit, time_limit_ticks x 4 = TimeLimit (120ths of a second), AutoAim and Nuke from gs | spec of the match settings for SW |
| 3.15 | (closed) aVoxelArray is gone: voxel models from `eng_tile_model`, parental-lock replacements from ENG_RES_PLOCK (`sw_plock`) | - |
| 3.16 | `unported.c`: the b64/game.h functions the engine calls that SW lacks stop with `sys_error("sw: NAME not ported")` (the engine declares them weak: without a definition a call would jump to 0): game_match_stats, game_set_mode, game_net_* | match statistics and online play (S15) |
| 3.17 | `eng_view_frac` is the interpolation fraction (sw-sim.md 1.4); the host harness answers 0 for pictures and 0, 1/3, 2/3 under `--view` | the engine's (m9-swengsim) |
| 3.18 | TV cameras draw nothing: game_view gives no tile views and the screens (tiles 3830-3837) keep their ART still, never emptied at map start (Main 2026-12-06: a camera rendered into a tile costs about 44 ms a frame on ares). A deliberate difference from the oracle, which draws the camera into its screen (sw-view.md 5.4; the tvcam pose) | none: a decision |

## 4. Port changes to the game code

- picanm read and written through `picanm_t` (`SW_PICANM_*`, TILE_XOFF and friends, sprite.c, cache.c).
- `NORM_SPRITE/WALL/SECTOR` mask with MAXSPRITES/MAXWALLS/MAXSECTORS (the tables are pointers).
- Every direct write of a wall point is followed by `build_wall_moved` (track.c, slidor.c,
  wallmove.c, sprite.c PreMapCombineFloors).
- `DoHitscanDamage` (weapon2.c) returns for hitsprite -1 (the original read sprite[-1]).
- `WallSetup` (sector.c) marks the wall across a loop wall only when there is one (the original
  set a bit in wall[-1]: on the cart the 2 bytes before the wall table, the last sector's
  `extra` for an even sector count; $bullet, 486 sectors, has such a loop wall). `lumplockbyte`
  (stubs.c) holds the 11 RTS slots ClearSoundLocks walks at every map start (it had 1: the walk
  read and could write the 10 bytes after it). Both found by AddressSanitizer on the host.
- `gotpic` cleared with `bitmap_size(numtiles)`; game.h's own declarations of updatesectorz and
  clipmoveboxtracenum removed (the engine's; on the cart int32_t is long).
- InitLevel takes the start from the bound map (`SwLoadLevel`); `_Assert`/`_ErrMsg` end in sys_error.
- `FAKETIMERHANDLER` does nothing (input is per tick).
- Input queue (`PLAYER.inputfifo`): 2 packets, the tick's and the one before (three sound changes
  compare them); the PC sync FIFO (`syncval`, 16 KB a player) and its readers in net.c fenced
  with `SW_PC_NET`.
- Player records: `SW_PLAYER_SLOTS` = 4 (= GAME_PLAYERS_MAX) for every table indexed by a player
  number (`Player`, `puser`, `KilledPlayer`, jplayer.c's goals, the range checks in sounds.c
  and weapon.c, InitNewGame, Manual/BotPlayerInsert). `MAX_SW_PLAYERS` (8) stays the game's rule:
  start points, `STAT_PLAYER0 + n`, `SearchSpawnPosition`'s RANDOM_RANGE(8).
- `Player` and `SectorObject` are pointers to records in the game state row (`swmem.c`); the
  save tables' `SAVE_DATA(Player)` and `SAVE_DATA(SectorObject)` now name the pointers, so
  swsave.c tokens players and sector objects by index before it asks the registry.
- precache (cache.c) and SwMapClosure scan the sprite pool, not MAXSPRITES (4,096, above the
  pool of 3,072: the original's loop read past the table and set gotpic bits from it).
- The death prompt names the cart's control: "Press B to restart" through `eng_msg_to` (the
  engine's message line, as Blood's messages) in place of PutStringInfo's "Press SPACE to
  restart" (DoPlayerBeginDie); the other PC key texts (bonus and statistics screens, mouse
  aiming) are in fenced PC code.
- The game's message lines (PutStringInfo, PutStringInfoLine/2: "Run mode ON", "Weapon
  Holstered", pickups, the spell names of sprite.c) go to `eng_msg_to` for the player's view, laid
  out by the front end as Blood's (G11); the original drew them as panel letters at x 160,
  left-aligned, for its own machine's player only.
- `PreMapCombineFloors` (sprite.c): on the cooked map the groups are already moved; it takes the
  markers off status 0 and deletes them as before and moves nothing (`sw-cook.md` 2.2).
- Byte order: `B_LITTLE_ENDIAN` from the compiler (MSB_VAR/LSB_VAR, SP_TAG13/14 on the cart).
- The view (section 2.1): draw.c's drawscreen, CameraView, CircleCamera, PreDraw/PostDraw,
  PreDrawStackedWater, CopySprite, FAF_DrawRooms, the 2D map's sprite list and the save picture;
  rooms.c's DrawOverlapRoom, FindCeilingView, FindFloorView, ViewSectorInScene, PicInView and
  `save`; jsector.c's JS_DrawMirrors and drawroomstotile: fenced with `SW_PC_FRONTEND`.
  analyzesprites reads the view's player (`sw_view_player`, not screenpeek), its eye
  (`sw_view_six...`, not the player record's six/siy/siz/siang), appends within the engine's
  capacity (DoShadows, DoMotionBlur, WarpCopySprite), keeps sprite copies across openings as list
  entries (`sw_view_copy_across`) and no longer clears a debug sprite's hitag; BackView keeps
  the third-person distance per player outside the record (`sw_view_camera_dist`, taken from
  `camera_dist` when the view goes outside). JAnalyzeSprites marks voxels with `JVoxelSprite`
  (model, alignment 48, flips and x offset cleared, the tile's y offset added, sw-view.md 7.1).
- dointerpolations/restoreinterpolations (interp.c, interpsh.c) back up into view arrays outside
  the game state row; stopinterpolation no longer moves `bakipos`, which nothing reads now
  (`bakipos`/`short_bakipos` in swmem.c can go, 4,608 B of the row).
- JS_InitLockouts records original pictures only while the parental lock is on (the port has no
  switch; with the lock off the records were 159 KB of heap on $yamato); a lock switched on in
  a map could not be switched back there.
- pDisplaySprites draws without changing the list (no kill or count of PANF_KILL_AFTER_SHOW
  sprites, which it skips: the simulation's status-bar pieces); pSpawnFullScreenSprite in direct
  mode (`sw_panel_direct`, game_draw_2d) draws a scratch sprite instead of spawning; DrawCompass
  draws every frame then.
- SetFadeAmt and DoPaletteFlash (`palfade.c`) keep the flash's state as the original; the PC
  palette they built (`temp_pal`, the hardware palette) is not built.
- Debt: the sources compile with `-w`; the cart needs `-fpermissive` for int*/int32_t* (long).
- No C library pulls of the game's own on the cart (IntSw1's link map, 2026-12-06): `exit()` is
  the engine's fatal (`b64sw.h`, naming file and line); break.c's qsort/bsearch and player.c's
  target sort are a stable insertion sort and glibc's bsearch probe order (the break tables hold
  equal picnums, the oracle's glibc qsort is a merge sort); `SoundDist` (sounds.c) computes the
  original's doubles with integer square roots (equal on 57 million samples against the
  doubles); swlevels.c reads the par time "m : s" without sscanf.
- Lights (LIGHTING, LIGHTING_DIFFUSE markers) have no USER (GameSwMem, 2026-12-06): a light
  record (`light.h`, about 32 B plus the wall shades, in one block) holds the three members read
  after map start (WallShade, WallCount, spal) and what SpawnUser put in the light's USER, found
  by sprite number in a sorted table (`LightRec`). The readers that saw the light's USER read it
  as before: the state hash (Health 100, no motion), KillSprite (record freed, `sp->z` anim and
  interpolations stopped), the sector-moving loops that skip sprites with a USER (spike.c
  MoveSpritesWithSpike, vator.c MoveSpritesWithSector), AddSpriteToSectorObject (the light
  gets the USER it had, `LightUser`), the close-range test on sprite 0 for a non-player target
  (ai.c, `UserOrLight`), the save (`sw_light_user`, `sw_light_load`) and sw-host's counts. On
  SW `$dozer` (404 lights) the fight-heavy peak goes from 399,704 to 292,608 B.

## 5. Sizes

Cart (-Os, all ported files, measured 2026-12-05): text 563,728, rodata 14,183, data 152,735, bss 452,000 (without
stubs). Enemy families 44 KB text + 66 KB state data; weapons 173 KB text; player and panel
105 KB; world simulation 166 KB; view/2D 45 KB. Records: USER 288, SECT_USER 28, PLAYER 21,024
(16 KB of it the PC sync FIFO), SECTOR_OBJECT 6,028 (x20). Heap, 3,000 ticks, zero input, worst
map $yamato: peak 445,055 B (834 USERs = 240 KB). Static tables: Player 189 KB, SectorObject
121 KB.

### 5.1 Code-fit inventory (proposal, no code moved; GameSW2, 2026-12-05)

-Os cart objects (n64.mk flags, -Os, plain char unsigned; stubs.c left out): text 545,732,
rodata 13,995, data 152,843, bss 451,885. Units from the relocation graph: a unit's entry points
are what resident code would call through the dispatch table (a family's Setup functions and
its ID-guarded calls: rip-heart, hatch, begin-death, NewCoolg); a function joins the unit when
only that unit reaches it. Resident data set for one actor kind only may point into a family
(D18): s_NinjaDieSliced, sg_NinjaGrabThroat, s_TrashCanPain, s_Pachinko*Operate. Save tables
(`saveable_*`) are not callers. Kept resident: EnemyDefaults, PickJump*, DoCheckSwarm,
CheckFire, NinjaJumpActionFunc, BossHealthMeter (drawn every frame) and the player's ninja
(InitAllPlayerSprites and the ninja states the player sprite runs). Per-map need: actor IDs
after map start at skill 3 (`sw-host --census`, all 76 maps), spawn triggers, bunny spawn items
(tag 3 90-92), sector objects in use, then the spawn paths: coolie -> coolg, serp -> skull and
ripper2 (pal-25 meteor -> DoTeleRipper), sumo -> skull; mp on the 19 match maps.

| Unit | text+ro B | 4 KiB frames | Maps (of 76) |
|---|---:|---:|---:|
| ai_bunny | 7,700 | 2 | 16 |
| ai_coolg + ai_coolie | 3,640 + 1,552 | 1 + 1 | 57 |
| ai_eel, ai_girlninj, ai_goro, ai_hornet | 2,556, 2,520, 1,904, 2,404 | 1 each | 32, 24, 40, 16 |
| ai_misc (girls, pachinko, trash can) | 13,780 | 4 | 21 |
| ai_ninja (enemy only) | 4,096 | 2 | 55 |
| ai_ripper, ai_ripper2 | 2,984, 3,356 | 1, 1 | 33, 51 |
| ai_serp, ai_skull, ai_sumo, ai_zilla | 3,664, 5,372, 4,656, 3,004 | 1, 2, 2, 1 | 25, 45, 15, 4 |
| ai_skel, ai_lava | 2,708, 1,740 | 1, 1 | 0, 0 (no retail map) |
| sobj (track.c SO code, morph.c, boat/tank/turret driving, SO weapons) | 43,241 | 11 | 47 |
| gstart (InitLevel, TerminateLevel and their only callees) | 40,229 | 11 | map start/end |
| mp | 6,299 | 2 | match |
| cheat, gsave, voxel | 2,535, 992, 20 | 1, 1, 1 | rare |

Families: 67,636 B (19,336 of it attack code from weapon*.c, jweapon.c, quake.c). Not units:
ai_zombie (2,896; the player's heart spawns zombies on any map), code shared by several
families (5,340; DoActorMoveCloser, InitCoolgFire, InitRipperSlash...), dead code (3,180:
InitSerpMonstSpell, DoSerpRing, InitCoolgBash, InitEnemyNuke). Voxel-only code is 20 B (the
voxel scripts are the cook's, S8). Worst single-player map: $shrine (SW and WT) 91,025 B in 26
frames (bunny coolg coolie eel hornet misc ninja ripper2 skull sobj); $yamato and $seabase 26;
median 20. Worst match map: tank 17 with monsters, 13 without. Pause: 26 + front 4 = 30 of 32.
Map start: 26 + gstart 11 = 37 does not fit 32; split gstart at SpriteSetup (23,284 B, 6 frames,
needs the families) and the rest (18,057 B, 5): 32. Resident remainder: 398,775 B text+ro
(387,359 + zombie + shared + dead; Blood's whole game is 338 KB), data 152,843, bss 451,885.
Biggest resident files: weapon2 44.5 KB, panel 38.7, player 38.6, weapon3 37.1, sprite 33.3,
weapon 28.8, draw 17.7, sector 16.4, jweapon 15.9; PC-side code to be replaced: draw, border,
text, colormap, cache, interp, net, predict (42 KB).

### 5.3 Code units (SwCart, 2026-12-06)

`swunit.h`/`units.def`, D18 as Blood's. Functions are put in a unit's section with
`UNIT_CODE(section)` (the assignment: the -Os relocation graph of the linked objects, garbage
collection included: a function joins a unit when only that unit reaches it, by call or by
address; a transient unit's functions are reached by calls only, everything whose address it
stores stays resident). Units take text and their own jump tables; string literals (shared
within a file) and all data stay resident, but the state tables of goro, eel, hornet, lava and
skel: const in their family unit (`UNIT_RODATA`; no resident code names them, only their own
actors' records and gsave's registry point at them; 7,908 B). Resident code and the transient units reach a
closure unit only through `swEntry` (`swentry.h`: ActorSpawn's Setup calls, DoDamage's heart
rips, ActorChooseDeath, SpawnItemsMatch, DoTeleRipper, the sector-object calls of copysect,
player, sector, wallmove, weapon, panel, track and morph, mp's four entries) or the state tables
of their own actors. Kept resident: zombie (the player's heart), code several families share,
the player's ninja, MultiPlayLimits (every tick), DoSOevent/DoSectorObjectSetScale/
DoSectorObjectKillMatch (every trigger loops the sector objects), SOBJ_Align* (spikes),
PlaceSectorObject. InitLevel (game.c) is `eng_code_run("gstart")` (InitLevelStart, then
SwMapClosure from the raw map), `eng_code_units` (SwUnitsMapStart), `eng_code_run("gspawn")`
(InitLevelSpawn: SpriteSetup on); game_init's one-time part (sw_tiles_bound, sw_mem_boot,
sw_levels_init, the sound samples, SortBreakInfo) is gstart's `SW_GSTART_BOOT`. Functions only
one unit calls are that unit's (PutStringTimer and the MNU_MeasureString stub mp's, LightUser
sobj's, PlayerPanelSetup and LightsFree gspawn's, InitAllPlayerSprites, SwLoadLevel,
CacheSound, SwFamilySpawns, the DemoPlaySetup stub gstart's). The PC command line's bots and cheat are fenced
(`SW_PC_FRONTEND`). cheats.c and SetVoxelSprite have no caller in the port (the link drops
them), so the cheat and voxel units of 5.1 hold nothing yet; gsave is swsave.c's stream
(transient; the pause rule counts save + gsave with front unloaded, test/units.py).

| Unit | Families / content | Pages | Maps (of 76, sw-units) |
|---|---|---:|---:|
| ai_bunny | bunny | 2 | 18 |
| ai_coolg | coolg, coolie, skull | 3 | 61 |
| ai_eel, ai_girlninj, ai_goro, ai_hornet, ai_ripper, ai_serp | one each | 1 each | 32, 24, 40, 16, 33, 25 |
| ai_misc | girls, pachinko, trash can | 3 | 21 |
| ai_ninja | enemy ninja, ripper2 | 2 | 76 (a ninja picnum on every map) |
| ai_skel | skel, lava (no retail map), their state tables | 3 | 0 |
| ai_sumo | sumo, zilla | 2 | 17 |
| sobj | sector objects | 9 | 48 |
| mp | a match | 1 | matches |
| gstart, gspawn | map start (transient, budget 8) | 2, 8 | every start |

Closure (SwMapClosure): every raw sprite's family by ActorSpawn's picnums (any skill), sprites
with tag 3 90-92 (bunny), the spawn paths (coolie -> coolg, serp -> skull, ripper2, sumo ->
skull); sobj for a sector tagged 501-600, an ST1 of hitag 1 (operational), 500-599 or
SECT_SO_CENTER, a remote-control trigger, or a wall marked WALLFX_SECTOR_OBJECT; mp when
CommPlayers > 1 or a multiplayer game type. `make sw-units` (host guard, test/guard.c, frames
from the cart ELF): all 76 maps 3,000 ticks, closure worst 21 frames ($shrine, $boat, $hidtemp,
$plax1, $airport, $yamato, $seabase, $auto, TD $WHIRL, WT $shrine/$yamato/$seabase), median 16;
map start peak 29 (closure + gspawn 8); pause worst 31 of 32 (closure + bake 3 + front 4 + save
3); the four oracle sets 601/601 with the guard; negative controls (ai_ninja, gstart, gspawn
dropped) stop naming the unit. `make sw-unitcheck`: PASS, control caught.
Resident image (size_gate, m9-gamesw fff9a70 merged, row 720,896 B): without units 1,133,640 B
(text 831,464, rodata 57,292, data 151,748, bss 89,784); with units 1,002,584 B (text 698,952,
rodata 57,164, data 153,316, bss 89,800): 281,688 B over, `make rom B64_GAME=sw` stops at
size_gate. Biggest resident data: sounds.c voc 27,544, aVoxelArray 24,576 (3.15), colormap.c
DefaultPalette 8,192, SpriteBreakInfo 2,830, PredictPlayer 1,584, user_quote 1,536, DamageData
1,536, the family state tables (s_ZillaUzi, s_NinjaUzi 1,360 each), Track 1,200, puser 1,152.

### 5.2 Game RAM, worst map

The game state row (`swmem.c`, sw-sim.md 6.2; `pools-sw.def` state 552 KiB = 352 dynamic + 200
statics, provisional): at game_init the game takes from `eng_game_state_alloc` its static tables
(`SW_STATICS`: the player records 4 x 1,584 B, the sector objects 20 x 6,028, User and SectUser,
Anim, SineWall, SineWaveFloor, the interpolation tables), 180,616 B, then one dynamic region of
352 KiB (360,448 B; Main 2026-12-06, provisional)
for AllocMem and friends. Blocks: 8-byte header, 8-byte aligned; a freed block goes to its exact
size's list (up to 1 KiB) or one first-fit list (larger, split); allocation takes its list's head,
else a large block, else the top; the region starts over when the last block is freed. Full:
`sys_error("pool sw game state: N bytes asked, L live in B blocks, U of 360448 used, peak P")`.

Measured (`sw-heap:`, 3,000 ticks of zero input, all 76 maps; `top` = the region's high water):

| Skill | SW cart (its 28 maps) | Twin Dragon's 16 maps | WT cart (its 32 maps) |
|---|---|---|---|
| 0 | $dozer 291,440 | $TANK 145,736 | $dozer 291,440 |
| 1 | $yamato 304,928 | $TANK 145,384 | $yamato 304,928 |
| 2 | $dozer 306,240 | $TANK 152,784 | $dozer 306,240 |
| 3 | $yamato 327,448 (952 USERs) | $TANK 152,024 | $yamato 334,552 (976 USERs, payload 315,407) |

The Twin Dragon cart carries all 28 slots, SW's $dozer and $yamato among them: its worst is the
SW column. No fatal at any skill.

The gap to the oracle (sw-sim.md 6.1, 8): the oracle's `heap.json` runs are at skill 2. At skill
2 the port's sprite records equal the oracle's on every map checked ($YAMATO 775 -> 867, $DOZER
858 -> 897, $BULLET 367 -> 413); $YAMATO's payload peak is 284,303 B against the oracle's cart
estimate 288,019 (an upper bound: its other blocks are counted at x86-64 size); blocks 1,467 ->
1,562 against 1,449 -> 1,541 ([INFERENCE] the 3D sound records, 20 of 72 B on $yamato at map
start, depend on the sound settings). The 445,055 B GameSW measured was skill 3 (more sprite
records, 309,071 B payload) plus JS_InitLockouts' 13,288 parental-lock records of 12 B
(159 KB, gone since JS_InitLockouts records nothing while the lock is off, section 4).

PC-only tables removed: the sync FIFO (16,384 B a player), the input FIFO cut from 256 to 2
packets, 9 player slots cut to 4 (Player 189,216 -> 6,336, now in the row), PredictPlayer and
Predict shrink with PLAYER and MOVEFIFOSIZ, the tilesiz mirrors (24,576), the demo buffer
(24,576). Cart -Os objects, stubs.c included: bss 451,885 -> 149,884, data 152,837 (2026-12-06).
Still resident and PC-side or view state: colormap.c's palettes
8,448; stubs.c's waloff 24,576. The view (2026-12-06): tsprite (45,056), walock (6,144) and
aVoxelArray (24,576) gone; the view's buffers 25,208 B (host -m32: far sectors 3,192, sprite
copies 14,080, owners 2,048, surfaces 1,280; interpolation backups 4,608). Can shrink:
SectorObject 20 x 6,028 (no map uses more than 12; xorig, yorig and the two
scale-point arrays are 4,800 B of each at 600 points); the 67 KB of family state tables (data)
as const in their units; sounds' voc table (27.5 KB data) to the cook.

## 6. Open questions for specs

S1-S17 are in the GameSW report to Main (2026-12-05); Main's specs in `docs/specs/` answer them.
