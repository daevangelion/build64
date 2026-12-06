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
| `anim.c` | 410 | not ported yet (ANM cutscenes, S9) |
| `rts.c` | 339 | not ported yet (RTS voices, S11) |
| `scrip2.c` | 953 | not ported yet (voxel and parental-lock scripts: the cook's, S8) |
| `save.c` | 1,301 | not ported yet (PC save file; game_save, S17) |
| `weapon.c` | 22,063 | split under provcheck's 256 KiB: `weapon.c`, `weapon2.c`, `weapon3.c`, `weapon_p.h` (prototypes and the externs a later part needs; generated from the reference's definitions, each part starts with the include lines and replays the earlier parts' preprocessor directives) |
| `game.c` | 5,982 | PC start-up, loader, key/title/menu/bonus/stat screens, packet loop, PC input and the 2D map fenced with `#ifdef SW_PC_FRONTEND` |
| `bunny coolg coolie eel girlninj goro hornet lava ninja ripper ripper2 serp skel skull sumo zilla zombie` (.c) | 17,715 | port; code-unit candidates (enemy families, as Blood's) |

Port glue (new): `b64sw.h` (the older engine names on b64/), `b64sw.c` (wrappers), `swlib.h` and
`compat/*.h` (stand-ins for the original's library headers), `stubs.c` (section 3), `b64game.c`
(b64/game.h), `test/host.c` + `test/report.c` (harness).

## 2. Bring-up state

`make sw-run [SW_MAP=...] [SW_TICKS=...]` (host, -m32): reads SW.GRP at run time (TABLES.DAT checked
against the generated tables, PALETTE.DAT, ART headers, the v7 map), binds the world with
`tw_world_new` (pool 4096, lists BUILD_LISTS_HEAD), `game_init`, `game_new(0, 2)`,
`game_map_start`, then `game_tick` with zero input, the state hash every 40 ticks.
`--grp WT.GRP` runs Wanton Destruction, `--loose DATA/dragon` Twin Dragon.
Measured 2026-12-05: all 76 maps (28 SW, 16 TD, 32 WT) start and run 3,000 ticks; same hashes on
a rerun; 0 domain faults except `tank.map` (2: hitscan meets alignment-48 sprites at map start, S7).
Input, the view, sound, saves and the level flow are not connected yet.

`make sw-trace`: the oracle's sets (`docs/specs/sw-oracle-fixtures.md`; reader in
`test/replay.c`, written from that spec and OF 8): the packets queued one per tick
(`sw_queue_packet`, `sw_run_tick`), every tick's state hash compared with `walk.hashes`; on a
mismatch the trace is rebuilt to that record and the differing fields are printed. Measured:
swbullet, tdwhirl, wtwhirl and dmtank (two players, `game_new_match`, 3.14) 601 of 601 ticks
equal; negative controls (swbullet and dmtank, packets one tick late) caught at tick 21.
`--census` prints a map's actor kinds, spawn triggers and sector objects after map start (section 5).
Player fields 0-47 are taken from PLAYER/USER in `test/report.c` (`sw_player_fields`; field 31 is
`DiveTics`, 33 is `bob_z`); the sprite block's game part is USER xchange/ychange/zchange/Health.

## 3. Stubs (stubs.c unless named)

| # | What | Replaced by |
|---|---|---|
| 3.1 | drawrooms, drawmasks, rotatesprite, mirrors, setviewtotile, palette and lookup building, view globals (xdim, windows, sky, tsprite, waloff) | game_view / game_view_sprites / game_draw_2d (S4-S9) |
| 3.2 | menus, messages, StatScreen, CON_Message | engine/ui, eng_msg |
| 3.3 | demos, PC sync check | not ported |
| 3.4 | keyboard, CONTROL_*, getinput | game_input_t in game_tick (S12) |
| 3.5 | FX_*, MUSIC_*, CD_*, RTS_* (FX_SoundActive answers 0) | b64/snd.h (S10, S11) |
| 3.6 | kopen4load and the other group-file reads | eng_res (S13) |
| 3.7 | packets, logging | engine/net, eng_log (S15) |
| 3.8 | `setspritez` (b64sw.c): setsprite with the sector from updatesectorz | spec S2 |
| 3.9 | (closed) `FindDistance2D/3D` (b64sw.c) follow `docs/specs/sw-support.md` 1 | - |
| 3.10 | `dragpoint` with three arguments (b64sw.c): the engine's with flags 0 | spec S2 |
| 3.11 | AllocMem/CallocMem (game.c): malloc with byte accounting | a game-state pool (S16) |
| 3.12 | tilesizx/tilesizy (b64sw.c): mirrors of tilesiz filled at game_init | rewrite to tilesiz[].x/.y |
| 3.13 | game_tick runs one 40 Hz tick per 30 Hz engine tick | S1 |
| 3.14 | `game_new_match` (b64game.c): numplayers and the connect list as InitGame's after initmultiplayers, CommEnabled off (no network code; so auto-aim is player 0's only, as in the oracle's dmtank), Skill = -1 when monsters are off (MNU_StartNetGame), gNet: BLOODBATH/TEAMS = WangBang (TEAMS sets TeamPlay), COOP = co-op, weapons 0 = NoRespawn, weapons 3 or items 2 = SpawnMarkers, friendly_fire = HurtTeammate, frag_limit = KillLimit, time_limit_ticks x 4 = TimeLimit (120ths of a second), AutoAim and Nuke from gs | spec of the match settings for SW |
| 3.15 | aVoxelArray (stubs.c) set to -1 at game_init, as LoadKVXFromScript starts: no voxels or parental-lock tiles (left at 0, JS_InitLockouts made a record per wall and sector: 159 KB of heap on $yamato) | the cook's tables (S8) |

## 4. Port changes to the game code

- picanm read and written through `picanm_t` (`SW_PICANM_*`, TILE_XOFF and friends, sprite.c, cache.c).
- `NORM_SPRITE/WALL/SECTOR` mask with MAXSPRITES/MAXWALLS/MAXSECTORS (the tables are pointers).
- Every direct write of a wall point is followed by `build_wall_moved` (track.c, slidor.c,
  wallmove.c, sprite.c PreMapCombineFloors).
- `DoHitscanDamage` (weapon2.c) returns for hitsprite -1 (the original read sprite[-1]).
- `gotpic` cleared with `bitmap_size(numtiles)`; game.h's own declarations of updatesectorz and
  clipmoveboxtracenum removed (the engine's; on the cart int32_t is long).
- InitLevel takes the start from the bound map (`SwLoadLevel`); `_Assert`/`_ErrMsg` end in sys_error.
- `FAKETIMERHANDLER` does nothing (input is per tick).
- Byte order: `B_LITTLE_ENDIAN` from the compiler (MSB_VAR/LSB_VAR, SP_TAG13/14 on the cart).
- Debt: the sources compile with `-w`; the cart needs `-fpermissive` for int*/int32_t* (long).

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

### 5.2 Game RAM, worst map

Heap (AllocMem bytes, 3,000 ticks zero input, skill 3, all 76 maps): WT $yamato peak 315,407 B
(852 USERs x 288 = 245 KB; tracks 22 KB; panel sprites 19 KB), SW $yamato 309,071. Fixed
tables (cart bss 451,885 + data 152,843). PC-only and port-only parts: PLAYER's sync FIFO
16,384 and input FIFO 3,072 (one entry is used per tick), 9 slots for 4 players: Player 189,216
-> 6,320; PredictPlayer + Predict 26,437; sw_tilesizx/y 24,576 (3.12); interpolation 14,348;
colormap.c's palettes 8,448. Without them bss is 195,180. Can shrink: SectorObject 20 x 6,028
(no map uses more than 12; xorig, yorig and the two scale-point arrays are 4,800 B of each at
600 points, sizable per SO by its walls); USER (78% of the heap); the 67 KB of family state
tables (data) as const in their units; sounds' voc table (27.5 KB data) to the cook.

## 6. Open questions for specs

S1-S17 are in the GameSW report to Main (2026-12-05); Main's specs in `docs/specs/` answer them.
