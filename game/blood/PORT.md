# game/blood: port working table

Reference: NBlood `source/blood/src` at 497385d6 (`$B64_WORK/ref/nblood-game/src`, 161 files,
97,188 lines). Licence GPL-2.0-only. Binding rules: `docs/PROVENANCE.md`, `docs/architecture.md`
(D13, D14, D16). The game is compared tick for tick with `fixtures/trace/e1m1/{walk,move,act}`.

## 1. Files

Order = port order (1 first; `-` = not ported). Units per architecture section 6: `resident`, or
the TLB code unit the file's code is to move to once the units are cut (M3 end).

| Order | Reference file | Lines | Verdict | Code-unit family | Notes |
|---:|---|---:|---|---|---|
| 1 | `common_game.h` | 1019 | port | resident | constants, helpers |
| 1 | `globals.cpp` | 116 | port | resident | clocks only |
| 1 | `globals.h` | 51 | port | resident | clocks only |
| 1 | `misc.cpp` | 200 | port | resident | view-only generator only (in globals.c); file helpers: host glue |
| 1 | `misc.h` | 32 | port | resident | view-only generator only (in globals.c); file helpers: host glue |
| 2 | `db.cpp` | 1802 | port | resident (map start part: unit gstart, section 9) | file reading -> engine map loader; dbSaveMap: editor, not ported |
| 2 | `db.h` | 379 | port | resident (map start part: unit gstart, section 9) | file reading -> engine map loader; dbSaveMap: editor, not ported |
| 3 | `gameutil.cpp` | 994 | port | resident |  |
| 3 | `gameutil.h` | 87 | port | resident |  |
| 3 | `trig.cpp` | 78 | port | resident |  |
| 3 | `trig.h` | 42 | port | resident |  |
| 4 | `callback.cpp` | 787 | port | resident |  |
| 4 | `callback.h` | 58 | port | resident |  |
| 4 | `eventq.cpp` | 681 | port | resident |  |
| 4 | `eventq.h` | 153 | port | resident |  |
| 4 | `pqueue.h` | 186 | port | resident | std::multiset queue -> stable heap in eventq.c; vanilla queue not ported |
| 5 | `seq.cpp` | 648 | port | resident |  |
| 5 | `seq.h` | 107 | port | resident |  |
| 6 | `sectorfx.cpp` | 477 | port | resident |  |
| 6 | `sectorfx.h` | 37 | port | resident |  |
| 6 | `triggers.cpp` | 2477 | port | resident | rare trigger kinds -> unit trig later |
| 6 | `triggers.h` | 82 | port | resident | rare trigger kinds -> unit trig later |
| 6 | `warp.cpp` | 338 | port | resident |  |
| 6 | `warp.h` | 34 | port | resident |  |
| 7 | `controls.h` | 119 | port | resident | input record only |
| 7 | `player.cpp` | 2618 | port | resident |  |
| 7 | `player.h` | 362 | port | resident |  |
| 8 | `actor.cpp` | 7285 | port | resident; tables resident data; rare kill/impact paths -> unit later | split: actordata.c, actor.c, actormove.c |
| 8 | `actor.h` | 281 | port | resident; tables resident data; rare kill/impact paths -> unit later | split: actordata.c, actor.c, actormove.c |
| 8 | `dude.cpp` | 1696 | port | resident data |  |
| 8 | `dude.h` | 64 | port | resident data |  |
| 9 | `ai.cpp` | 1743 | port | resident |  |
| 9 | `ai.h` | 98 | port | resident |  |
| 9 | `aibat.cpp` | 450 | port | unit ai.bat |  |
| 9 | `aibat.h` | 43 | port | unit ai.bat |  |
| 9 | `aibeast.cpp` | 581 | port | unit ai.beast |  |
| 9 | `aibeast.h` | 46 | port | unit ai.beast |  |
| 9 | `aiboneel.cpp` | 444 | port | unit ai.boneel |  |
| 9 | `aiboneel.h` | 44 | port | unit ai.boneel |  |
| 9 | `aiburn.cpp` | 246 | port | unit ai.burn |  |
| 9 | `aiburn.h` | 51 | port | unit ai.burn |  |
| 9 | `aicaleb.cpp` | 425 | port | unit ai.caleb |  |
| 9 | `aicaleb.h` | 43 | port | unit ai.caleb |  |
| 9 | `aicerber.cpp` | 499 | port | unit ai.cerber |  |
| 9 | `aicerber.h` | 44 | port | unit ai.cerber |  |
| 9 | `aicult.cpp` | 660 | port | unit ai.cult |  |
| 9 | `aicult.h` | 63 | port | unit ai.cult |  |
| 9 | `aigarg.cpp` | 732 | port | unit ai.garg |  |
| 9 | `aigarg.h` | 50 | port | unit ai.garg |  |
| 9 | `aighost.cpp` | 613 | port | unit ai.ghost |  |
| 9 | `aighost.h` | 42 | port | unit ai.ghost |  |
| 9 | `aigilbst.cpp` | 415 | port | unit ai.gilbst |  |
| 9 | `aigilbst.h` | 43 | port | unit ai.gilbst |  |
| 9 | `aihand.cpp` | 138 | port | unit ai.hand |  |
| 9 | `aihand.h` | 32 | port | unit ai.hand |  |
| 9 | `aihound.cpp` | 179 | port | unit ai.hound |  |
| 9 | `aihound.h` | 33 | port | unit ai.hound |  |
| 9 | `aiinnoc.cpp` | 119 | port | unit ai.innoc |  |
| 9 | `aiinnoc.h` | 31 | port | unit ai.innoc |  |
| 9 | `aipod.cpp` | 286 | port | unit ai.pod |  |
| 9 | `aipod.h` | 41 | port | unit ai.pod |  |
| 9 | `airat.cpp` | 135 | port | unit ai.rat |  |
| 9 | `airat.h` | 32 | port | unit ai.rat |  |
| 9 | `aispid.cpp` | 273 | port | unit ai.spid |  |
| 9 | `aispid.h` | 33 | port | unit ai.spid |  |
| 9 | `aitchern.cpp` | 370 | port | unit ai.tchern |  |
| 9 | `aitchern.h` | 34 | port | unit ai.tchern |  |
| 9 | `aizomba.cpp` | 286 | port | unit ai.zomba |  |
| 9 | `aizomba.h` | 42 | port | unit ai.zomba |  |
| 9 | `aizombf.cpp` | 230 | port | unit ai.zombf |  |
| 9 | `aizombf.h` | 35 | port | unit ai.zombf |  |
| 10 | `fx.cpp` | 390 | port | resident |  |
| 10 | `fx.h` | 104 | port | resident |  |
| 10 | `gib.cpp` | 525 | port | unit fx |  |
| 10 | `gib.h` | 77 | port | unit fx |  |
| 10 | `qav.cpp` | 167 | port | resident | simulation part from ENG_RES_QAVSIM; drawing (DrawFrame, qavDraw) reads each frame's layers with eng_res_read(ENG_RES_QAV) (D17) |
| 10 | `qav.h` | 104 | port | resident | as qav.cpp |
| 10 | `weapon.cpp` | 2760 | port | resident; per-weapon fire code -> unit later |  |
| 10 | `weapon.h` | 44 | port | resident; per-weapon fire code -> unit later |  |
| 11 | `blood.cpp` | 2872 | port | resident | StartLevel, ProcessFrame, PreloadCache; the rest is host glue |
| 11 | `blood.h` | 92 | port | resident | StartLevel, ProcessFrame, PreloadCache; the rest is host glue |
| 11 | `choke.cpp` | 124 | port | resident | the hand-choke tick (in blood.c); the hand's animation (`CChoke::Draw`, QAV 518) in viewhud.c |
| 11 | `choke.h` | 58 | port | resident | as choke.cpp |
| 11 | `endgame.cpp` | 310 | port | resident | kill and secret counters; end screen: M5 |
| 11 | `endgame.h` | 65 | port | resident | kill and secret counters; end screen: M5 |
| 11 | `levels.cpp` | 493 | port | resident | level table from the resident INI (eng_res ENG_RES_INI): per level file name, Track, EndingA/B (3,192 B), the current level's title and messages (2,092 B); levelSelectMap: game_map_t.name -> episode, level, INI |
| 11 | `levels.h` | 154 | port | resident | as levels.cpp |
| 11 | `inifile.cpp` | 579 | port: read-only lookups over the resident text, no node list (section index 128 x 4 B) | resident | Load's parsing rules; Save, Put*, Add/Remove not ported |
| 11 | `inifile.h` | 100 | port | resident | as inifile.cpp |
| 11 | `tile.cpp` | 305 | port | resident | surface kinds, precache hints; tile loading: engine |
| 11 | `tile.h` | 67 | port | resident | surface kinds, precache hints; tile loading: engine |
| 12 | `asound.cpp` | 169 | port | resident | ambient generators: one looped raw-volume voice per channel (snd.h LOOPALL, RAWVOL) |
| 12 | `asound.h` | 27 | port | resident | as asound.cpp |
| 12 | `sfx.cpp` | 551 | port | resident | voice bookkeeping (BONKLE table) on snd.h owner tags; mixing, ear phase, Doppler: engine |
| 12 | `sfx.h` | 58 | port | resident | as sfx.cpp |
| 12 | `sound.cpp` | 545 | port (sound.c: local samples by id, kill all) | resident | by-name samples, WAV/disk, music files: not ported |
| 12 | `sound.h` | 75 | port | resident | as sound.cpp |
| 12 | `view.cpp` | 4464 | port in part: view.c (camera, shake, delirium, palette and tint, game_view), viewsprite.c (sprite pass, game_view_sprites), viewhud.c (weapon layer, overlays, mini HUD, choking hand, map title, "PAUSED", the multiplayer frag and flag bars and capture-the-flag HUD (section 8), game_draw_2d); prediction, interpolation, mirrors, menus, message display, map not ported | resident |  |
| 12 | `view.h` | 291 | port in part (as view.cpp) | resident |  |
| 13 | `loadsave.cpp` | 668 | port | resident | module Save/Load pairs -> game_save/game_save_sink/game_load/game_state_hash |
| 13 | `loadsave.h` | 59 | port | resident | module Save/Load pairs -> game_save/game_save_sink/game_load/game_state_hash |
| - | `_functio.h` | 392 | not ported: host glue | - |  |
| - | `aicdud.cpp` | 2488 | not ported: modern extensions | - |  |
| - | `aicdud.h` | 37 | not ported: modern extensions | - |  |
| - | `aipatrol.cpp` | 1355 | not ported: modern extensions | - |  |
| - | `aipatrol.h` | 54 | not ported: modern extensions | - |  |
| - | `barf.cpp` | 952 | replaced: cooked level table | - |  |
| - | `barf.h` | 25 | replaced: cooked level table | - |  |
| - | `common.cpp` | 626 | not ported: host glue | - |  |
| - | `config.cpp` | 1078 | not ported: host glue | - |  |
| - | `config.h` | 123 | not ported: host glue | - |  |
| - | `controls.cpp` | 592 | replaced: engine input (game_tick input) | - |  |
| - | `credits.cpp` | 334 | not ported: host glue | - |  |
| - | `credits.h` | 27 | not ported: host glue | - |  |
| - | `demo.cpp` | 682 | not ported: host glue | - |  |
| - | `demo.h` | 111 | not ported: host glue | - |  |
| - | `fire.cpp` | 124 | not ported: renderer glue (engine) | - |  |
| - | `fire.h` | 26 | not ported: renderer glue (engine) | - |  |
| - | `function.h` | 110 | not ported: host glue | - |  |
| - | `gamedefs.h` | 71 | not ported: host glue | - |  |
| - | `gamemenu.cpp` | 3743 | not ported: menus (M5 front end is new code) | - |  |
| - | `gamemenu.h` | 528 | not ported: menus (M5 front end is new code) | - |  |
| - | `getopt.cpp` | 92 | not ported: host glue | - |  |
| - | `getopt.h` | 43 | not ported: host glue | - |  |
| - | `iob.cpp` | 74 | replaced: engine resources (eng_res) | - |  |
| - | `iob.h` | 34 | replaced: engine resources (eng_res) | - |  |
| - | `map2d.cpp` | 253 | not ported: renderer glue (engine) | - |  |
| - | `map2d.h` | 42 | not ported: renderer glue (engine) | - |  |
| - | `menu.cpp` | 2992 | not ported: menus (M5 front end is new code) | - |  |
| - | `menu.h` | 64 | not ported: menus (M5 front end is new code) | - |  |
| - | `messages.cpp` | 944 | not ported: cheats, chat, message display (engine service eng_msg) | - |  |
| - | `messages.h` | 167 | not ported: cheats, chat, message display (engine service eng_msg) | - |  |
| - | `mirrors.cpp` | 1047 | not ported: renderer glue (engine) | - |  |
| - | `mirrors.h` | 43 | not ported: renderer glue (engine) | - |  |
| - | `network.cpp` | 1345 | not ported: network | - |  |
| - | `network.h` | 163 | not ported: network | - |  |
| - | `nnextcdud.cpp` | 6742 | not ported: modern extensions | - |  |
| - | `nnextcdud.h` | 1797 | not ported: modern extensions | - |  |
| - | `nnextcitem.cpp` | 1756 | not ported: modern extensions | - |  |
| - | `nnextcitem.h` | 165 | not ported: modern extensions | - |  |
| - | `nnexts.cpp` | 7728 | not ported: modern extensions | - |  |
| - | `nnexts.h` | 913 | not ported: modern extensions | - |  |
| - | `nnextsif.cpp` | 2356 | not ported: modern extensions | - |  |
| - | `nnextsif.h` | 54 | not ported: modern extensions | - |  |
| - | `nnextslaser.cpp` | 909 | not ported: modern extensions | - |  |
| - | `nnextslaser.h` | 146 | not ported: modern extensions | - |  |
| - | `nnextstr.cpp` | 291 | not ported: modern extensions | - |  |
| - | `nnextstr.h` | 39 | not ported: modern extensions | - |  |
| - | `osdcmd.cpp` | 1247 | not ported: console | - |  |
| - | `osdcmds.h` | 50 | not ported: console | - |  |
| - | `qheap.cpp` | 221 | replaced: engine resources (eng_res) | - |  |
| - | `qheap.h` | 54 | replaced: engine resources (eng_res) | - |  |
| - | `replace.cpp` | 100 | replaced: engine resources (eng_res) | - |  |
| - | `replace.h` | 29 | replaced: engine resources (eng_res) | - |  |
| - | `resource.cpp` | 1031 | replaced: engine resources (eng_res) | - |  |
| - | `resource.h` | 132 | replaced: engine resources (eng_res) | - |  |
| - | `screen.cpp` | 394 | not ported: renderer glue (engine) | - |  |
| - | `screen.h` | 59 | not ported: renderer glue (engine) | - |  |
| - | `startwin.game.cpp` | 723 | not ported: host glue | - |  |
| - | `startwin.game.h` | 48 | not ported: host glue | - |  |
| - | `winbits.cpp` | 132 | not ported: host glue | - |  |

Port status and lines remaining: section 6.

## 2. Engine services (agreed with M1Lead by message; stand-in `b64svc.h`)

| Need | Service (b64svc.h) | State |
|---|---|---|
| game entry points | `game_init`, `game_map_start(const game_map_t *)`, `game_tick(const game_input_t *, count)`, `game_new_match`, `game_match_stats`, `game_episode_flags`, `game_state_hash`, `game_save`/`game_load`, `game_stop_info`; `game_view(player, layout, out)`, `game_draw_2d` (M7: section 8) | declared; implemented in `blood.c`, `loadsave.c`, `endgame.c`, `levels.c`, `view*.c` |
| map start | world tables bound by the loader; `game_map_t`: source version word, mark, revision, stored checksum, start, visibility, sky; the xsector/xwall/xsprite records in source layout (60/24/56 B, owner order); xsprite growth (map pack field, default 256) | host stand-in reads the source map (`test/`); cart: M1Lead.M1Link fills it from the map pack's records section (agreed) |
| memory | `eng_game_state_alloc` (per-boot tables), `eng_map_alloc` (per-map tables) | stand-in; cart: eng.h (agreed) |
| resources | `eng_res(type, id, &bytes)`: `SEQ` (source bytes), QAV simulation part (36-byte header + 12 bytes per frame), `COSINE` (512 x i32), surface kinds (`surface.dat` as it is, 1 byte per tile for its first 4,096 tiles; `tileSurf` gives none past it, as the reference's zeroed table does) | stand-in reads `BLOOD.RFF`, `surface.dat` (unpadded, the cart's size) |
| tile hints | `eng_tile_hint(tile)` at map start | no-op |
| sound | `include/b64/snd.h` (Audio, M4): owner-tagged voices; the game keeps the reference's voice bookkeeping (sprite followed, channel, effect; replace / skip-if-busy / skip-if-same rules of `sfxPlay3DSound`) in `sfx.c` and moves voices once per tick (`sfxUpdate3DSounds` in ProcessFrame); ambient generators are LOOPALL+RAWVOL voices whose volume the game sets each tick; owner tags: voices 1..256, local channels 257..288, ambient 289..352; no reverb in M4 | in use |
| view | `game_view` (camera, shake, delirium turn and pitch; `palette` = viewDrawScreen's base palette: invulnerability 4, reflective shots 1, under water by medium 1 water / 3 goo / 2 other, else 0; `tint_r/g/b/a` = UpdateDacs's tint as one rectangle: of the four terms of blood-view.md 4.4, pain (255, 0, 0) alpha min(255, 6 min(pain, 85)), pickup (255, 255, 0) 2 x pickup, blind (0, 0, 0) min(255, 2 x blind), choke (64, 0, 32) min(255, choke >> 4), the one with the largest alpha, the earlier of the table on equal alphas, all zero when none; `tilt` = gScreenTilt of viewUpdateDelirium), `game_view_sprites` (sprite pass on the renderer's copies), `game_draw_2d` (via `eng_rotatesprite`, layers ENG_2D_VIEW/HUD_*: weapon, overlays, mini HUD, choking hand, map title, "PAUSED"); `eng_res_read(ENG_RES_QAV)` for weapon and hand frames (QAV 518 in QAVSIM and QAV, cooked from m6-engine 315ca1f; absent: no hand) | in use (M1Link, play scene; palette, tint and messages drawn from m6-viewfx 4ecc79e); `blood-trace --view` |
| sample size | `eng_snd_sample_bytes(sound)`: bytes of the effect's sample, -1 when effect or sample is missing; the ambient generators are created from it at map start (`ambInit`), so it changes simulation state (sprite owners); must not depend on what is loaded | host stand-in reads `sounds.rff`; agreed with Audio |
| texel query | `build_texel_transparent` (VectorScan, gameutil.c): hit scans pass through transparent texels (index 255 in the source art) of face sprites and masked walls, so it changes simulation state; must answer for every tile a hit can land on (SEQ and fx frames included), independent of the tile cache (architecture O1) | host binds the ART (`test/host.c`); engine: 1-bit source masks of every tile in the pack, bound at map load (M1Lead.M1Link, m1-link 7f2e06e); without them every texel is opaque and `e1m1-complete.route` diverges at tick 961 |
| messages | `eng_msg(text, pal, priority)`: every single-player viewSetMessage of the reference with its pal and priority (pickups PICKUP -10, keys and locks NORMAL 0, secrets SECRET 10, INI text pal 8 INI 20; map start ""); cheats (messages.cpp), network and menu messages not ported; in a match `eng_msg_to(player, ...)` for one player's view (section 8) | engine draws the lines (m6-viewfx); host: last message kept for `--view`, the last per player for `--mp-rules` |
| level table | `eng_res(ENG_RES_INI, 0 / 1)` (blood.ini / CRYPTIC.INI text), `game_map_t.name`, `game_stop_t.next_map`, `eng_snd_music(Track, 1)` | in use (levels.c, inifile.c); host: `test/host.c`; `blood-trace --exit` |
| trace ROM | the engine's trace mode: E1M1 + `fixtures/input` script -> per-tick `game_input_t`; logs `tick N <hash>` after map start and after every tick | M1Lead.M1Link (agreed); host side `blood-trace --hashes DIR` |
| input | `game_input_t` per tick | harness feeds `fixtures/input` |
| generators | `wrand` (`build_wrandstate`) and `krand` (`randomseed`) engine-owned, hashed and saved by the engine; the view-only generator `qrand` is the game's, never saved | as stated |
| clock | the game sets `totalclock` = its frame clock at the start of each tick (pinned, D14) | `blood.c` |
| sprite lists | discipline A (`build_set_spritelists(BUILD_LISTS_TAIL)`, build-sprites.md 2-4): `InsertSprite`, `DeleteSprite`, `ChangeSpriteSect`, `ChangeSpriteStat` and the map load's insertion call `insertsprite`, `deletesprite`, `changespritesect`, `changespritestat`, `initspritelists` (the reference's own list code, which has the same effects, is not ported); the game keeps `gStatCount` and the new sprite's field values; statuses 1 (effects), 10 (sector markers) and 12 (ambient sounds) declared passive (`build_sprite_passive_status`, no blocking bits; the proof is at the declaration); status 3 (items) is not: the maps' spray cans, TNT and flag bases carry CSTAT_SPRITE_BLOCK_HITSCAN; the save load calls `build_sprites_restored` after reading the lists | `db.c`, `blood.c`, `loadsave.c` |

## 3. Conversion conventions (C++ -> C99, mechanical)

Start from a copy of the reference file with the `NOONE_EXTENSIONS` blocks removed (keep the
`#else` side), keep the order of definitions, names, comments and statement order.

| C++ shape | C99 form |
|---|---|
| file header | line 1 SPDX, line 2 `Derived from NBlood source/blood/src/<file> at 497385d6; see game/blood/LICENSE.`, then the two upstream copyright lines (see any ported file) |
| `struct X {}` / `enum X {}` / `class` records | `typedef struct X {...} X;`, `typedef enum X {...} X;` |
| `bool`, `true`, `false`, `NULL`, `nullptr` | `<stdbool.h>` through `common_game.h`; `nullptr` -> `NULL` |
| reference parameter `T &x` | `T *x`, call sites pass `&x`; `const T &` of a small record (EVENT) -> by value |
| default arguments | none: every call passes every argument; the header comment above the prototype gives the defaults |
| overloads | one name each, listed in the header where declared: `FindSectorZ`, `evPostCallback`, `evKillCauser`, `evKillCallback`, `aiSetTargetXYZ`, `actSpawnSpriteFrom`, `CheckLinkXYZ`, `sfxPlay3DSoundXYZ`, `sndStartSampleName`, `IsTargetTeammatePlayer`, `gKillMgr_AddCountSprite`, `GetSpriteExtentsBox`, `scale5` (the 5-argument `scale`), `GetWaveValueShade` (the 3-argument `GetWaveValue` of `sectorfx`), `DropVoodooQav` (the weapon QAV client of `DropVoodoo`) |
| `sprintf` of player names into messages | `PlayerSprintf` (`player.c`: `%s` only, no libc formatter on the cart) |
| `CalcGameChecksum` (network.cpp) | not ported, except its one `wrand()` draw: it runs every eighth frame even in single player and the traces contain it, so `ProcessFrame` keeps `if (!(gFrame&7)) wrand();` |
| single-instance classes | `gFX.fxSpawn(...)` -> `gFX_fxSpawn(...)`, `gKillMgr.AddKill(p)` -> `gKillMgr_AddKill(p)`, `gSecretMgr.Found(n)` -> `gSecretMgr_Found(n)`; data members stay (`gKillMgr.at0`) |
| methods of records | `pQAV->Play(a,b,c,d)` -> `qavPlay(pQAV,a,b,c,d)`; `SEQINST::Update` is private to `seq.c` |
| templates | `IsPlayerSprite` etc., `GetSpriteExtents`: `static inline` on `spritetype`; `ClipLow/ClipHigh/ClipRange`, `min`/`max` macros (arguments must have no side effects), `clamp`; `ARRAY_SIZE`, `ARRAY_SSIZE`, `LENGTH` |
| `const int k = ...;` used as an array size or `case` label | `#define` or `enum` |
| casts `int(x)`, `float(x)`; `CONSTEXPR`; `fallthrough__` | `(int)x`; `const`/`#define`; `fallthrough__` (a comment macro) |
| `static` objects with constructors, `new`/`delete` | plain static storage initialised by the module's init function |
| start-up registration `int nXClient = seqRegisterClient(F)` | fixed numbers in `seqcb.h` (one X-macro list; file-local clients carry their file name: `aibat_nBiteClient`, `aibat_BiteSeqCallback`, defined without `static`). `qavRegisterClient`: an `enum` in declaration order plus the table `qavClientCallback[]` in `weapon.c` (the numbers are traced as `weapon_callback`) |
| `LoadSave` subclasses | `<Class>_Save(void)` / `<Class>_Load(void)` using `LoadSave_Write` / `LoadSave_Read` (`loadsave.h`); `loadsave.c` calls them in the reference's order |
| bit-field records overlaid on file bytes (XSPRITE, XSECTOR, XWALL, SEQFRAME, QAV frames) | never overlaid: source bytes are decoded with shifts (`db.c`, `seq.c`, `qav.c`). In-memory records keep member names and widths; members are reordered to pack (`db.h`); the reference's `unused*` members are dropped (the one statement that copies `unused1`, in `actSpawnDude`, goes with them) |
| flag unions (`BUTTONFLAGS` ...) | kept; the whole-value member is only cleared, tested and OR-ed |
| `char` holding numbers | stays `char`; never widen or change signedness. Plain `char` is **unsigned** in the game on every target, as in the oracle (`docs/specs/oracle-fixtures.md` 1.1): the other 67 campaign runs, the 12 long sessions and the E1M1 traces are equal either way, but E4M3's sector 56 has filler 128, and `AlignSlopes` reads it through `qsector_filler` (`char`) as a wall offset: 386+128 has no next sector (the oracle: no tilt), 386-128 does (signed: the sector tilts from tick 1) |
| the oracle's compiler settings (`docs/specs/oracle-fixtures.md` 1.1) | `game/blood` objects, host and cart, get `BLOOD_CFLAGS` (`module.mk`): `-funsigned-char` (above), `-fno-strict-aliasing` (the oracle's; the reference may rely on it) and `-fwrapv` (the oracle has neither `-fwrapv` nor `-ftrapv`; wrapping makes any 32-bit signed overflow the same on x86 and MIPS instead of leaving it to each optimiser). Engine code keeps the project's flags |
| `dassert` | kept (`common_game.h`): host builds stop with the expression, file and line (`__dassert`); cart test builds trap (`__builtin_trap`, no call, no text; the engine's fatal handler gives the address, the ELF's line table the file and line); shipping builds drop it |
| `ThrowError`, `consoleSysMsg`, `viewSetSystemMessage`, `OSD_Printf`, `LOG_F` | `sys_error`, `eng_log` (integer conversions only) |
| `gSysRes.Lookup(id, "SEQ")` as an existence test | `seqLookup(id)`; QAV: `qavLoad` |
| file-scope arrays sized by `kMaxSprites`, `kMaxXSprites`, `kMaxSectors`, `kMaxXSectors`, `kMaxWalls`, `kMaxXWalls` | pool tables: `extern T *name;` in the module header, defined and allocated in `gamemem.c` (lead). Never define such an array in a module; `sizeof(table)` becomes count times element size. Exceptions sized by use (Main's decision): `baseWall` only for the walls of sectors the busy functions translate (types path..rotate with an extension record), `baseFloor`/`baseCeil`/`basePath` per extension record; reached through `baseWallAt`, `baseFloorAt`, `baseCeilAt`, `basePathAt`, fatal outside their set in host/test builds |
| `dbInsertXSprite` when the table is full | the reference stops ("Out of free XSprites"); the port's table is the file's records + the map's growth (pack field, default 576, `blood-trace` the same). The peak that matters is the one within a tick (`gXSpritePeak`, counted at every insert and delete; the oracle's manifest peaks are counted between ticks): campaign runs at growth 2047, worst 513 above the file on CPBB03 (oracle 507 between ticks), then CP07 504, DM2 490. When full it frees the extension record of the first purge-list sprite that has one, else deletes the oldest effect that has one, else the oldest gib piece that has one (D23, section 8); counted in `gXSpriteRecycled`; fatal only when none exists. At growth 512 CPBB03 ran out within tick 1815 and its run differed from there |
| sprite pool full and purge list empty (`actSpawnSprite`, `actSpawnSpriteFrom`) | the reference asserts; the port deletes the oldest effect (head of status list 1, not already posted for deletion) and uses its slot, counted in `gEffectsReused` (Main's rule); with no effect, the oldest gib piece (D23, section 8, `gGibsRecycled`) |
| `HitScan` with dx = dy = 0 (`dassert` in the reference, reachable in play) | a miss: returns -1, counted in `gHitscanZeroVector`; every engine `hitscan` call with no horizontal direction likewise (`HitscanOrMiss`) |
| an integer division by a value that is 0 in play (the reference traps: SIGFPE on x86, the oracle's run would end) | the divisor is taken as 1 (`NonZeroDivisor`, `gameutil.h`), counted in `gZeroDivisor`; a non-zero divisor is unchanged; the sites: section 7 |
| the four counters | reset at map start; test builds log each event (`eng_log`, the division's site by name); `blood-trace` prints them; `blood-trace --limits` forces all four (the division: a shotgun cultist in `thinkChase` with its target at distance 0, slope = dz over 1) |
| `kMaxSprites`, `kMaxSectors`, `kMaxWalls`, `kMaxX*` as bounds | run-time values of the loaded map (macros in `common_game.h`, `db.h`); local scratch arrays sized by them are C99 variable-length arrays |
| `kMaxSprites` as data (owner flag bit in `actSpriteOwnerToSpriteId`, `actPropagateSpriteOwner`, `actSpriteIdToOwnerId`, `actOwnerIdToSpriteId`; sound channel `kMaxSprites+index`) | `kMaxSpritesRef` (16384) |
| `clipmove_old`, `pushmove_old`, `getzrange_old` | `clipmove`, `pushmove`, `getzrange` |
| `sprite[i].xyz`, `->type`, `->flags`, `->index`, `->inittype` | unchanged (`build.h` overlays) |
| interpolation calls (`viewBackupSpriteLoc`, `viewInterpolate*`, `viewBackupView` ...) | kept as calls; named no-ops in `view.h`. Statements on `gInterpolateSprite` and the float view-adjust variables (`gViewAngleAdjust`, `gViewLookAdjust`, `gViewLookRecenter`, `gViewLook`, `gViewAngle`) are dropped |
| network, demo, menu, console calls (`net*`, `gDemo.*`, `gGameMenuMgr.*`, `OSD_*`, `ctrl*` except `ctrlJoystickRumble`) | dropped; multiplayer game-type branches of game logic stay as written |
| `VanillaMode()` | see section 4 |
| anything else that does not convert mechanically | ask the lead; do not invent |

Trap list: integer promotions are the same in C; `unsigned` arithmetic in the reference stays
`unsigned`; a shift of a negative value stays as written (both compilers shift arithmetically);
do not "fix" reference bugs (the traces contain them); sound calls draw from the view-only
generator, never from `wrand`: keep every `Random`/`Chance` call and its order exactly.

## 4. The non-vanilla choice (D14)

The oracle runs with the vanilla switch off. The port takes the non-vanilla side textually:
`VanillaMode()` is replaced by `false` and the expression or statement is simplified
(`if (!VanillaMode()) A; else B;` -> `A;`  `x = VanillaMode() ? a : b;` -> `x = b;`
`if (VanillaMode() || c)` -> `if (c)`). No `VanillaMode` identifier remains in `game/blood`;
`grep -c VanillaMode game/blood/*.c` is 0. `gVanilla`, `bVanilla`, `VanillaModeUpdate` and the
vanilla priority queue are not ported. The modern extensions are compiled out the same way
(`NOONE_EXTENSIONS` blocks removed, `gModernMap` gone). `gGameOptions.weaponsV10x` is 0.

## 5. Floating point in the simulation: every statement, and its integer form

| Reference statement | Port | Result |
|---|---|---|
| `player.cpp` `pPlayer->q16horiz = fix16_from_float(100.f*tanf(fix16_to_float(pPlayer->q16look)*fPI/1024.f));` | `pPlayer->q16horiz = trigLookHoriz(pPlayer->q16look);` (`trig.c`: the same single-precision steps in integer arithmetic) | equal: checked for all 41,680,897 look values the player can reach (-22740992..18939904) against the float expression on the host (-m32 SSE and 64-bit libm) |
| `player.cpp` `lookStepUp = 4.0*upAngle/60.0`, `lookStepDown = -4.0*downAngle/60.0` used as `F16(lookStepUp)`, `F16(lookStepDown)` | the constants 1262660 and 1516066 | equal |
| `player.cpp` `gViewAngleAdjust`, `gViewLookAdjust` (`float`) | dropped: view only | not simulation state |
| `actor.cpp` `pXThing->targetX = (int)gFrameClock+180.0;` (twice) | `(int)gFrameClock+180` | equal |
| `aipod.cpp` `if (pDudeInfo->seeDist*0.1 < nDist)` (twice) | `if (pDudeInfo->seeDist < nDist*10)` | equal for all integers (0.1 rounds up in double) |
| `triggers.cpp` `t2 = 120 / 10.0;`, `t2 = (3*120) / 10.0;` | `12`, `36` | equal |
| `sfx.cpp` `kEarDist`, pitch arithmetic | engine sound service | not simulation state |

## 6. Status

Every file with verdict `port` in section 1 is ported: 52 `.c` files and their headers in
`game/blood/`, about 31,000 lines; host (`-m32`) and cart (MIPS big endian) compile with
`-std=c99 -O2 -Wall -Wextra -Werror` plus the oracle's settings (section 3, `BLOOD_CFLAGS`) and no
warnings. The cart build optimises for size (`-Os`) except `fx`, `asound`, `eventq`, `seq` and
`actormove`, which the heaviest measured tick spends its game time in (`-O2`, `module.mk`).
Tick cuts with equal results (M7 co-op, measured on the cart): the aim scan (`UpdateAimVector`,
once per player) rejects a target more than 45 degrees off the player's direction before the
extents and `getangle` (getangle then answers at least 251 off; every cone of the table is at
most 170); an ambient generator whose outer radius exceeds the inner takes one root and one
division, at the nearest player (the volume does not rise with the distance); `ProcessMotion`
visits the sectors with a bob speed, listed at map start and after a load, not every sector.
E1M1 `walk`, `move`, `act`: 601 of 601
trace records equal to the oracle (ticks 0..600); save/load round trip checked at tick 300.
The 12 long play sessions (CP09, E1M6, E2M5, E3M1, sessions 1-3, skill 4, 9,000 ticks;
`make blood-long`): 9001 of 9001 record hashes equal in each, and every key record equal
field by field. Cryptic Passage maps run with the add-on's art, as in the oracle.
The 68 campaign runs (every map of both level lists, 3,000 ticks of autopilot, the long
sessions' settings; `make blood-camp`): 3001 of 3001 record hashes equal on every map.

Parts of ported files not ported, with reference lines (function bodies):

| Reference file | Not ported | Lines | Waits for |
|---|---|---:|---|
| `levels.cpp` | `levelOverrideINI`, `levelPlayIntroScene`, `levelPlayEndScene` (cut scenes), `CheckKeyAbend` (no caller), `levelGetAuthor`, `levelGetMusicIdx` (menus, song files); keys Author, Song, Fog, Weather and the episodes' titles and cut scenes not read; `.DEF` files of user maps (empty user INI) | 120 | M5 front end |
| `db.cpp` | `dbSaveMap` (editor), `dbReadMapCRC` (the map pack carries the CRC) | 426 | not needed |
| `endgame.cpp` | `CEndGameMgr` (constructor, `Setup`, `ProcessKeys`, `Draw`, `Finish`), `CKillMgr::Draw`, `CSecretMgr::Draw` | 122 | M5 end screen / `game_draw_2d` |
| `choke.cpp` | `CChoke::Init` by file name (2 overloads, no caller); `Init(518, ...)` runs at the first `Draw`, not at boot; `Draw` does not swap gFrameClock for totalclock around `Play` (the hand's frames have no sound or trigger) | 36 | not needed |
| `qav.cpp` | `QAV::Preload` (tile hints on weapon change: the engine takes hints at map start only) | 11 | engine rule |
| `view.cpp` | interpolation and prediction, mirrors, models, def-script voxels and the voxel weapon icon (the map's voxel pickups, view types 6 and 7, are ported: `eng_tile_model`, slab alignment 48), message display (engine: eng_msg), the visibility's light of explosions and flares in view (needs the renderer's sectors), the tilt buffer and the delirium blur (the engine rolls the projection), alpha of `viewDrawText` (two translucency levels: alpha 1..127 stat 1+32, 128..254 stat 1), crystal ball, status bar sizes other than 2, the aimed player's name (section 8) | most of the file's remaining 3,000 lines | M5 front end / later |
| `blood.cpp` | everything but `StartLevel`, `ProcessFrame`, `PrecacheDude`, `PrecacheThing`, `PreloadTiles` (527 lines ported) | 2345 | host glue: not ported |
| `sound.cpp` | samples by name, music files (MIDI songs: a level without a Track has no music), reverb | - | engine |
| `gameutil.cpp` | `CalcFrameRate`: fixed 30 | - | - |

Engine services: all of eng.h/snd.h/game.h are implemented by the engine (M1Link, Audio) and,
for the host harness, by `test/host.c`. Still missing: reverb; the end-of-level screen (the
next map starts right after the level end).

View (view.c, viewhud.c; `blood-trace --view`, 53 checks): palette, tint and tilt per tick
against blood-view.md 4.2, 4.4 and 1.5 and their worked examples (pain, pickup, blind, the two
power-up palettes, water on E1M4, goo and the other medium as harness steps, drowning,
delirium and its end, a quake's shake within 1.4's bounds, death: the horizon sweep to 90 +
120, the eye kept 128 inside its sector, no tilt, no weapon layer); every frame of the 125
weapon animations through WeaponDraw against the stored layers; the mini HUD's numbers,
gauges, keys, pack item and power-up list; the choking hand; the messages' pal and priority;
the map title; negative controls (the tint model one tick late; a perturbed run) and E1M1
drawn every tick with equal state hashes. No shipped map has a goo link (all 69 started).
Sector lighting (blood-view.md 3.1; sectorfx.c): the reference's viewDrawScreen runs
DoSectorLighting and leaves the offset in the world tables until the next frame; here
game_view applies it (SectorLightingApply: the last offset out, this frame's in, so repeated
calls do not stack, also at tick 0 and in posed scenes) and game_tick, game_state_hash,
game_save(_sink) and game_load take it out first (SectorLightingUndo, idempotent; the
applied flag is view state, not saved or hashed); game_map_start forgets it (new tables).
`blood-trace --camp MAP --view-between` calls game_view after every tick: all 68 campaign
runs 3001/3001 equal, 0 state hashes changed by the view, every frame drawn lit (e.g. DM1
3001 of 3001 frames with a shade change).
The map title (viewDrawMapTitle, font 1) fades at the classic renderer's times: level time 37
to 45. A shadow's fake-floor test (viewAddEffect kViewEffectShadow) reads the floor hit the owner's
last move kept (`gSpriteHit` florhit) instead of a GetZRange per shadow each frame (cart frame
time; a look difference: an owner in the air casts its shadow on the sector's floor).
Cart pictures: `e1m1-view.route` (title, pitchfork, flare gun, a hit, the skull key's
flash and message, TNT), `e1m4-death.route` (a hit, death, the horizon sweep),
`e1m1-weapons1.route` and `e1m1-weapons2.route` (the 12 weapons idle, firing and alt-firing,
session 2 god), `e1m1-hud.route` (the mini HUD with "288", 200 on the three armour gauges and the
skull key; the key's flash and message), `cp01-water.route` (palette 1 under water from tick 48)
and `dm1-tilt.route` (DM1's delirium mushroom, sprite 141: the rolled 3D view under an upright
weapon and HUD); each with its pilot `.plan`, host = ares. A pilot `shot` is a picture of the
next tick, so a picture before a press goes one tick before it.

Level flow (levels.c, inifile.c): a new start (not after a
level end) finds its episode and level by `game_map_t.name` (BLOOD.INI, else CRYPTIC.INI,
else a user map); a level end reports EXIT_NORMAL/EXIT_SECRET with `next_map` = the INI's
file of gNextLevel, and the next map start is the end screen's Finish (player carried as the
reference: health, weapons, ammunition, armour, weapon state); an episode's end reports
EPISODE_END. Level table 3,192 B + current level text 2,092 B + INI index 524 B (bss).

`blood-trace --exit` (336 checks) takes both INIs' tables from levels.c (levelLoadDefaults) and
checks every level of BLOOD.INI (54) and CRYPTIC.INI (14): its start (INI, episode, level, file,
title, CD track), then each exit sent through its channel: EndingN-1 >= 0 gives EXIT_NORMAL /
EXIT_SECRET to that level, which starts with the player carried; -1 (no key, or 0) gives
EPISODE_END and a new game after it, except a secret exit in the INI's last episode, which
goes on to gNextLevel as the last level end left it (levelEndLevel). Four such exits (CPBB01-04:
gNextLevel 6 of a 4-level episode, an empty map name the reference fails to load and quits on)
are reported as not checked; no object of those maps sends the secret exit (each start line
counts the map's senders of channels 4 and 5: BB1-8, DM1-3, CPBB01-04 have none). A wrong next
level on E1M1's exit is the negative control: reported FAIL, not counted. No difference from
the reference was found. `blood-trace --restart` (8 checks): a dead player's use restarts the
level (keyFlags.restart on the death tick, GAME_STOP_RESTART on the next), the restart key
(GAME_IN_RESTART) on its own tick without simulating it, and the restarted map's player is as
at its first start (health 100, pitchfork only), also after a level end carried him there.

Episode-boundary routes (`game/blood/test/*-end.route` with their `.plan`; `blood-trace --route
R --expect episode-end`: one episode end, through the normal exit, no restart): E1M7 (episode end
at tick 1118), E2M8 (1675), E3M7 (3709), E4M8 (4387), E6M8 (2403) and CP09, Cryptic Passage's
last level (13603, 982 pad events: keys 1, 2, 5 and 6 at the four switches of hall 543, the
coffin capsule's slide to the castle, both Cerberi killed in both forms for keys 3 and 4), all
`session 2 god`; play routes run up to 20,000 ticks (routec). Routes and pilots read `session
SKILL [god] [give1800] [noexit]` (game_session after game_init, as the engine's scene); the
pilot's `arm W` step waits out each weapon change.

On the cart (`test/run/trace.sh --ares`, ares at 4 MiB, host = ares tick by tick): the E1M1
walk (600 ticks), `e1m1-complete.route` (4,440), `e1m7-end.route`, `cp09-end.route` (13,650
ticks; 14,376 s of ares wall time, over trace.sh's default deadline of one second per tick, so
it runs with `ARES_TIMEOUT=30000`) and the seven picture routes above. The campaign on the cart
(CampaignScenes pass 3, game b4a6980, first 600 ticks of each map's 3,000): host = cart on 39
of 39 maps with a verdict so far, and no map has differed in any pass. Picture defects found on
the cart are the engine's (reported to M6Lead): the 3D view black with the camera 1 unit from a
portal (DM1, `dm1-tilt.route` ticks 156-166, host as well), and weapon-layer tiles missing on
their first frames on the cart only (`e1m1-weapons1.route`: the flare and shotgun fire, the tommy
gun's alt-fire, napalm).

Front end (levels.c `game_episode_*`, `game_level_*`, `game_new`): the episode list runs on
from BLOOD.INI's six episodes into CRYPTIC.INI's two (Cryptic Passage 6, Cryptic BloodBath 7;
8 = `B64_UI_EPISODES`), read from the INI text (a second INI index, 524 B, for the INI that is
not selected), not from the running game's table; `game_new` of an add-on episode selects
CRYPTIC.INI (the reference picks the add-on's INI at start-up). `blood-trace --new-game`
checks the list, a CP01 new game as CRYPTIC.INI episode 1 level 1, and BLOOD.INI back after it.

Memory (host -m32, cart sizes; E1M1 measured, CP09 projected from census counts at pool
2048, growth 256): game state row 200,704 of 262,144 B (per-boot tables, `gameMemReport`).
Map row: E1M1 world 163,520 + game 61,056; CP09 world 407,568 + game 107,904 = 515,472 of
573,440 before triangulation and render aids. Save stream 379,997 B on E1M1 at map start
(pool 2048, growth 576 as in `blood-trace`; every part at an offset fixed by the map, the event
queue last at 379,897; layout in `loadsave.c`), 682,352 B on CP09: open issue O3.

## 7. Differences from the oracle to list in `test/oracle/README.md`

Uninterrupted play: none. Every float statement has an integer form with equal results
(section 5), and the traces are equal for all 600 ticks of the three E1M1 runs and all
9,000 ticks of the 12 long play sessions.

Play the reference cannot continue (it stops; there is no oracle result to match): a hit
scan with no horizontal direction (section 3, `gHitscanZeroVector`) and the divisions by 0
below. Each divisor is taken as 1, the nearest non-zero value (the next statements run as
the reference runs them for a divisor of 1), counted in `gZeroDivisor`; no other value
changes, so every run that does not reach them is the reference's (all gates equal; the
summary lines of `blood-trace` print the count). Found: RouteCP09, CP09 tick 1124, the
player idle among cultists (SIGFPE in the cultist's `thinkChase` before the guard).

| Site (the logged name) | Divisor | 0 when |
|---|---|---|
| `aicult.c` thinkChase ("cultist thinkChase"), `aibeast.c` ("beast thinkChase"), `aicaleb.c` ("caleb thinkChase"), `aigilbst.c` ("gillbeast thinkChase"): `gDudeSlope = divscale10(dz, nDist)` | `approxDist` to the target | the target exactly above or below (same x, y); the slope is then dz << 10 |
| `actormove.c` MoveDude ("MoveDude buoyancy ceiling", "MoveDude buoyancy floor"): the buoyancy `/(bottom-top)` | the dude's height | a dude with gravity in water with yrepeat 0 or a tile 0 high |
| `actormove.c` MoveMissile ("MoveMissile"): `scale(0x100, zvel, nVel)` after a hit | the horizontal speed | a missile moving only up or down that hits something |
| `actormove.c` actProcessSprites, explosions' flicker ("flicker"), `triggers.c` earthquake marker ("earthquake"): `divscale16(data, dx²+dy²+dz²+0x40000)` | the sum | only when the 32-bit sum wraps to exactly 0 (a player very far away) |
| `asound.c` ambient generators ("ambient radii"): `scale5(nDist, data1, data2, ...)` divides by data2-data1 | the map's two radii | an ambient sprite with equal radii; the upper radius is taken as data1+1 |
| `gameutil.c` VectorScan ("VectorScan sprite height", "VectorScan sprite width"): the texel row and column of a face sprite hit; the reference asserts both > 0 first | height (nSizY·yrepeat·4), width ((nSizX·xrepeat/4)·3/4) | a hit on a sprite with yrepeat 0, or with nSizX·xrepeat < 8 |
| `gameutil.c` VectorScan ("VectorScan direction"): `/ ksqrt(dx*dx+dy*dy)` | the scan's length | the 32-bit sum wraps to 0 (e.g. dx = 65536, dy = 0; the zero vector misses before) |
| `gameutil.c` VectorScan ("VectorScan wall length"): the masked wall's texel column | the wall's length | a hit on a wall of length 0 |
| `weapon.c` WeaponProcess ("WeaponProcess modes"): `% weaponModes[n].at0` | the weapon's mode count (0 for weapon 13) | weapon 13 (given by the sessions' god/give) asked for while another weapon is up |

Reviewed and never 0 in play (not guarded): the cultist-type aim loops of `aicerber.c`,
`aigarg.c`, `aighost.c`, `aitchern.c`, `weapon.c` (`nDist == 0` skipped, `at10` tested),
`triggers.c` life leech (`nDist != 0` tested), `actor.c` actRadiusDamage (`dist != 0`
tested, so nDist > 0), `aibeast.c` stomp (`!nDist2` tested; vc a radius), ConcussSprite
(the sum is at least 0x40000 within the blast radius; masses of things that move are > 0),
`actormove.c` speed clip and impulses (`nVel > 0`, `t > 0` tested), `player.c` push and
power-up gauge (`nMass` tested; bonus times of pack items > 0), `gameutil.c` GetWallNormal
(length clipped to 1), IntersectRay (side 0 returns), GetDistToLine (vv > v8 > 0), the texel
lookups (tile sizes 0 return first), `callback.c` and the busy rates of `triggers.c`
(`ClipLow(.., 1)`), `weapon.c` voodoo (`nCount > 0`), the QAV frame rate and length
(`qav.c`, `weapon.c` `% at10`: every shipped QAV > 0, all 125 drawn by `blood-trace
--view`), `trig.c` (constant series), and the constant divisors.

Maps outside the stock set (custom maps, `CUSTOMMAPS.md` section 4): the port refuses, through
the fatal path, a map whose records the game would use as indices past its tables. These are
the sprite status and type pairs, owners, sectors, tiles and extension records; the run-time
extension fields, drop and spawn types, the callback command, the slope wall, the start sector
and pskybits; and slide, rotation, teleport and path sectors without their markers. The
reference reads or writes past its tables there, or, for a path sector, only shows a message.
The port also drops what the reference overruns: an event on a full queue (1,024), a new
sequence on a full table (1,024), a start zone past 7, a message past 31, and gib list 31 of a
gib wall. No stock map or run reaches any of them (`blood-trace --hostile` makes each one
happen).

Loading a saved game (D19, deliberate): the port restores the saved state exactly, and play
continues as if uninterrupted (`blood-trace --save 300`: the walk/move/act runs saved, loaded
and continued stay equal to the oracle to tick 600). The reference instead re-runs
`actInit(true)` in `ActorLoadSave::Load`: every dude's AI restarts (`aiInitSprite`), things
get their start health, flags and zero velocity again, and a second save/load round trip
changes world sprites (cstat bit 0x1000). The port keeps only the difficulty table that
`actInit` derives from the restored options, for every dude type, the players' too, and then,
as the reference's `LoadGame` does after its loaders, `playerSetRace` for each player (his
table from his life mode and his profile's skill, `Handicap`). Without that last step (main up
to 252a4cf) every load and every front-end save (which loads the state back over its base) left
the player on the enemies' `DudeDifficulty` table: at skill 0 a hit took 512/144 of its damage
(3.6 times), at skill 1 384/208, at 3 and 4 less than it should, at 2 the same; until the next
map start (`playerStart`). `blood-trace --skill` checks the skill on every path from the menu
with the tables and one known hit. The save holds the world tables, their sprite lists and the
engine's two generators, as the reference's `MyLoadSave` does.

The save stream's format is the port's (a save is for the build that wrote it): the extension
records are written as whole tables by slot (the reference: the records of live owners), the
event queue is the last part (the reference: before the bucket tables), and pointers are
written as NULL (the load sets them, as the reference's load does), except an extension
record's AI state, which is written as its number in `aistates.h` plus one (0 for none; the
reference writes the pointer); and the bit-field words of the extension records, the queued
events and the player's input flags are written with their fields from bit 0 up in declaration
order (as the host allocates them; the cart's compiler starts at bit 31). So the stream holds
no address and no compiler bit order: two builds or targets running the same input write the
same values in their own byte order (E1M1 m5 saves at ticks 101 and 201: 418 and 596 changed
bytes on host and ares alike), and the state hash covers the AI state's number as well as its
fields.

Free records (build-world.md "Free slots and saved games"): a saved game need not keep what
free records hold. `game_save_tables` names the stream's six such tables in stream order
(sprite, keeping sectnum and statnum; xsprite; xvel; yvel; zvel; gSpriteHit), each one array
of whole records by slot at an offset computed from the map's counts (`SaveTablesLayout`,
checked by every save against the stream); `game_save_free` says which records are free: a
sprite slot (and its velocities) with statnum MAXSTATUS, an extension record (and its hit
record) on the free list (`dbXSpriteFreeMap`, a bitmap built per call; slot 0, the list's
head, never). So `game_state_hash` hashes only what a save must keep: of a free sprite slot
its sectnum and statnum, not its velocities, and no free extension record or its hit record
(the oracle trace's hash covers only live sprites too); and a load counts the extension records
in use from the free list (`dbCountXSprites`), as a loaded free record's reference may be 0.
`blood-trace --save-dump` and `blood-camp` (`--save-tables`, ticks 600 to 2400 of every
campaign run) check the tables against the stream and the live records, the free counts
against the free sprite list and the unreferenced extension records, and that the stream
with its free records zeroed loads to the saved state hash and, played on to the next point,
to the run's; every harness tick checks the count of records in use three ways.

A new game (`game_new`, deliberate): the per-boot tables are cleared to their boot state, so a
map started after `game_new` starts as after a boot, which is what the oracle's runs record.
The reference's menu keeps what its tables hold of the last level where the new one does not
write (rest positions `baseSprite`, sequence instances, the busy list, the active sequence
list) and the last hit scan's record `gHitInfo` (in the save stream and the state hash: left
over, E1M1's map start after a game with any hit scan, the player's or an enemy's, differed from
a boot's, and a save whose base was taken before that game was refused after it; `game_new`
clears it, a level start and a restart keep it as the reference does); `blood-trace --new-game`
checks the port's map-start stream on a fresh boot, after a played game and after a level end
with a carried player. `blood-trace --reset` plays every map of both level lists at every skill
(90 ticks of walking, turning, firing and using), then starts a new game's E1M1 (skill 2): its
map-start stream equals a boot's byte for byte, its hash too at map start and for 60 ticks of
play; a save at E1M1 tick 30 (the front end's: base rebuilt, `game_load`) loads back after a
CP01 game with its base accepted and the saved hash and the next 30 ticks; the negative control
(the hit record put back over `game_new` after an E3M1 game) is caught. View-only state
(`qrand`, the delirium roll's decay, the choking hand's clock) is not reset: the save runs
`game_new` in the middle of a game too, and the picture after a save must stay the straight
run's.

Gib recycling in a match (D23, Main's rule; section 8): the only departure from the reference
in play it can continue. The oracle never recycles (16,384 sprites); the port's tables are the
map pack's, and a long BloodBath fills them with blood bits and chunks, which the reference
removes only when they are shot. `blood-trace --mp-session` stops comparing at the first tick
with a recycled gib and prints it.

## 8. Local multiplayer (M7, docs/architecture.md D23)

2-4 players on one console, one pad each: co-op, BloodBath and teams, the reference's
network game run locally. Every node of the reference ran the same simulation, so the
simulation was already N-player (connect list, per-player loops, every multiplayer branch);
what changed:

| Part | Port |
|---|---|
| input | `gInput[kMaxPlayers]` (controls.h); `game_tick(input, count)` fills player i's from `input[i]`, players past `count` get zero input; ProcessFrame gives each player its own |
| match set-up | `game_new_match` (blood.c): a new game (`game_new`), then the start-game record's options (game type, monsters, weapons, items, respawn, friendly fire, keys), the connect list (players 0..n-1; player 0 is the reference's local player `gMe`, so every simulation branch on `gMe` runs as on the oracle's player-0 machine) and every player's profile (skill = the match's, the configuration's aiming and weapon switching, "Player n"). StartLevel finds the level by the map's name in every mode (the reference: from the start record) |
| frag and time limits | not the reference's (its menu has neither): BloodBath a player's `fragCount`, teams a team's `gPlayerScores`, at the frag limit, or `gLevelTime` at the time limit, end the match after that tick: `GAME_STOP_MATCH_END`, the same map next (no rotation). Front-end settings, not saved or hashed |
| statistics | `game_match_stats` (endgame.c): frags, `fragInfo` (killer x victim), team scores, level time, co-op kills; deaths = the other players' frags of the player plus its suicides (BloodBath, teams) |
| saves | `game_save` returns 0xFFFFFFFF outside single player (the reference forbids saving in every network mode) |
| episodes | `game_episode_flags`: BloodBathOnly of the episode's INI section |
| messages | `viewSetMessageTo`/`viewSetMessageOthers` (view.c, `eng_msg_to`; one player: `eng_msg`). To the player concerned: pick-ups and their INI texts, "It's locked", "That requires a key.", "Holstering weapon", "You killed yourself!" (others read the gSuicide line), "I LIVE...AGAIN!!" (others "%s lives again!"). To every view: kills, flags, triggers' INI texts, the map-start clear. The secret lines stay single-player (the reference) |
| views | `game_view(player, layout)` sets `gView` and that player's delirium roll (`viewSetView`; the roll of each player is updated every tick); the sprite pass and the 2D layer set them again from `view->player`; the next tick sets `gView = gMe` back (the simulation's `gView` tests are the reference's). The choking hand has a clock per player |
| 2D layer | `viewRotateSprite` (viewhud.c): a full view unchanged; a half (320x100) or quarter (160x100) view gets the weapon and overlays at half scale (stat 256/512 overlays at the viewport's edges, the weapon centred) and the HUD at full scale, anchored left/right by stat 256/512 and top/bottom/centre by layer. A split view draws the fewest pictures (each 2D call costs 35-70 us on the cart, whatever its size: SplitPerf): no panels behind the numbers, no text shadow pass, no map title; one top line (BloodBath the view's frags, teams both scores with F for a carried flag) instead of the frag bar; half: health, ammunition, armour gauges without numbers, the pack item's icon, keys (co-op), up to 2 power-ups; quarter: health, ammunition, keys in one row (co-op), 1 power-up. `--mp-rules`: at most 12 calls per half view and 8 per quarter view with a full HUD (budget 15 and 10). Full view (single player, or a match drawn full): the reference's frag bar (names, frags; `viewDrawPlayerFrags`), teams the flag bar and the capture-the-flag HUD (scores in the pack digits, 2250: the reference's `kSBarNumberInv` tiles are not in the data; no blink, whose timer the reference's drawing counts down), the team palette of the status bar. Not drawn: the aimed player's name (off by default, and its hit scan writes `gHitInfo`) |
| sound | every player is a listener (`eng_snd_listeners`, the nearest takes a voice); ambient generators take the loudest over the players; the "finish him" sample for any player as the target; frag taunts for any killer |
| gibs | `actFreeOldestGib` (actormove.c): with the purge list empty and no effect to free, the oldest blood bits or chunks (head of the things list, not posted) is removed as actPostProcess frees a sprite (events, sequence, sprite, extension record); also the last resort of `RecycleXSprite` (db.c). Counted in `gGibsRecycled` |
| code unit `mp` | viewmp.c (units.def; the resident image row is full): the split views' 2D mapping (`viewMapSplit`, called by `viewRotateSprite` for a half or quarter view), the multiplayer HUD and the frag and time limits (`matchCheckEnd`). StartLevel's unit list (aiUnitsMapStart) names it whenever the game type is not single player; resident code calls in only then. The host guard (test/guard.c) stops on any entry into it while the last list did not name it, in every mode; `--mp-rules` checks it is named in a match, dropped in single player, and the guard's negative control |

`make blood-mp`: the oracle's 35 sessions (fixtures/mp, manifest/mp.json: co-op 2-4 players on
E1M1, E2M1, E3M1; BloodBath 2 and 4 on BB1-8 and CPBB01-04; teams 4 on BB1 and BB4; 3,000
ticks, level exits ignored) against their per-tick hashes and key records (`--mp-session`:
every player's 48 fields, sprites, sectors, walls); the last player's input one tick late is
caught (bb1-dm4). A gib recycle would end a comparison (printed). `--mp-rules`: set-up, one pad per
player, cameras and 2D in all three layouts (drawing 12 views leaves the state hash), messages,
saves refused, frag and time limits (BloodBath, teams; co-op none), statistics; 400 explosive
deaths of 4 players at growth 576 on BB1, DM1 and CPBB03 complete, the first gib recycled at
death 110, 83 and 83 (the table of file records + 576 fills; the reference's has 16,384). That
loop never destroys a gib; in play (the oracle's `-gibs` sessions, 20,000 ticks of TNT and
napalm, 350 and 331 deaths: 20001 of 20001 equal) records rise and fall around 300-480 and no
recycle occurs.

## 9. Transient code units (architecture section 6, gameunit.h)

Code that runs only at boot, at a map start or in a save or load is in three code units the
engine loads for one call (`eng_code_run`) and drops after it: no resident image, no frame during
play. A function is put in one with `UNIT_CODE(unit)` (section `.text.unit_<unit>` on the cart,
its jump tables and strings `.rodata.unit_<unit>*`; units.def selects them). Chosen by host
coverage (every game function instrumented, split by the harness's top-level entry) over the
trace runs, the 12 long sessions, the campaign runs, the multiplayer sessions, `--reset`,
`--new-game`, `--exit`, `--restart`, `--view`, `--units`, `--mp-rules`: only functions no
`game_tick`, `game_view`, `game_view_sprites`, `game_draw_2d` or `game_stop_info` reached, and
whose every caller (checked in the source) is in the same unit.

| Unit | Run by | Holds |
|---|---|---|
| `ginit` | `game_init` | its body: gameMemBoot, tileInit, trigInit, WeaponInit, powerupInit |
| `gstart` | `StartLevel` (`game_map_start`), twice: `kGStartLoad` (StartLevel up to dbLoadMap), then `aiUnitsMapStart` (the families' closure, resident: no unit may ask for one), then `kGStartPlay` (the rest) | dbLoadMap and its readers, dbInit, the free lists, PropagateMarkerReferences, gameMemMapStart, actInit, evInit and the bucket sort, InitSectorFX, warpInit, trInit and the base points, paths and generators, playerInit, the kill counters' set-up, ambInit, levelSelectMap, the music start, PreloadCache and every precache and tile hint |
| `gsave` | `game_save_sink` (and `game_save` through it), `game_load` | the stream's coders: every module's LoadSave pair, the world and extension tables, bit-field words, the event queue's tail |

Kept resident because a resident or other-unit caller needs them: the INI reader and level
tables (the front end's `game_level_*` queries), `game_new`/`game_new_match` (the match start runs
inside engine unit `split`), `SaveBufferSink` (`game_save` passes its address), `PQueueSort` and
`evQueueItem` (also `game_state_hash`), `game_state_hash` itself (the engine hashes between ticks,
where no load may happen), the level end (inside `game_tick`). Host guard: the harness compiles
every game file with `-finstrument-functions`; an entry into a unit's section while
`eng_code_run` is not running that unit stops the run (exit 4, test/guard.c); `blood-units` ends
with one negative control per unit (`--drop-unit`). Cart: `make blood-unitcheck` on the linked
ELF (page budgets 8, 8, 4; no reference into a unit but the dispatch table's; none between
units; its negative control checks family unit ai_garg as transient and must fail).
