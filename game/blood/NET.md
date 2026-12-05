# game/blood: online play, the game side (D26)

The game side's answers to `docs/design/net-qw.md` 10.4 (G1-G16, branch
`m8-netdesign` a10a34b) and its proposal for the game half of the interface
(`docs/design/net-qw-api.h.txt`). Interface changes go through Main and the
header owner (section 6 lists them against the draft). Measurements are from
the host harness (`-m32`, the oracle's settings); file and function names are
`game/blood/`'s.

## 1. Summary

- **G1: yes.** One player's movement for one tick runs alone, from the move
  record, the world tables and the usercmd, with no side effect, and matches
  the server exactly when nothing else touched the player in that tick. The
  prototype (`test/predict.c`, `blood-trace --predict`) matched position,
  velocity and sector on **82.67%** of E1M1's ticks, **84.63%** of CP09's and
  **95.70%** of BB1's (4 players). Every mismatch has a named cause outside
  the player's movement: explosions, moving sectors, doors and lifts that
  moved earlier in the same tick, other sprites that moved, damage, respawn.
  None is the predictor's: from the server's own state at the entry of the
  player's `MoveDude`, the predictor gives the server's result on 557 of 557
  mismatching ticks and on 1,033 of 1,033 sampled exact ticks (section 2.4).
- **Sizes.** Move record **120 B** (30 words; 12.7-13.8 words change per
  tick, at most 23). HUD record **164 B** (41 words; 1.2-2.3 change per tick,
  at most 9). Global record **224 B** (56 words). Extras: sprite 4 B, sector
  12 B, wall 0 B. Thin state in the `game state` row about **110 KB**
  (section 5), so the row holds about 158 KB in thin mode.
- **Work:** about **1,500-2,000 lines**, against the design's 2,900-5,500. The
  movement split is small (section 7).

## 2. G1: movement alone, deterministically

### 2.1 What a tick does to a player, in order (`ProcessFrame`, blood.c)

1. Input latch: `buttonFlags` copied; `keyFlags` and `useFlags` OR-ed (held
   until consumed); `newWeapon` if non-zero; sticks and turn copied.
2. `playerProcess` for every player, in connect order (player.c):
   `powerupProcess`; `pushmove` out of walls (crush damage on failure);
   `ProcessInput` (acceleration from the sticks, turn, spin, jump and
   posture, look and slope; then `WeaponProcess`, the action key's
   `ActionScan` and triggers, pack items, holstering, `CheckPickUp`); the view
   springs (`zView`, `zWeapon`), bob and sway; the effect counters; the air
   supply; the posture's sequence (`seqSpawn`).
3. `trProcessBusy` (sector movers: `TranslateSector`, `ZTranslateSector` move
   the sprites they carry, the player included), `evProcess` (timed events,
   callbacks, teleports), `seqProcess` (every animation: the player's frame
   sets `picnum`, the repeats and `cstat`, so the clip height), panning.
4. `actProcessSprites` (actormove.c): things, missiles, explosions
   (`ConcussSprite` pushes every dude in range, the player too), traps; dude
   loop 1 (burning, proximity, the player's choking and idle sound,
   `ProcessTouchObjects`); dude loop 2, in status-list order: conveyor push,
   air drag, `MoveDude` (clip move, sector change with the enter and exit
   triggers, gravity and buoyancy, `CheckLink` across water and stacked
   sectors, landing, drag); flares.
5. `aiProcessDudes` (enemy attacks: hits and their pushes land after the
   player moved, so they reach the next tick's move record), effects,
   `actPostProcess`, sounds, ambients, view state.

So the player moves (step 4, dude loop 2) after the sector movers, events,
explosions and the dudes ahead of it in the list, and before the dudes behind
it and the AI. Everything done before its `MoveDude` in the same tick can
change its result.

### 2.2 The prototype

`game/blood/test/predict.c` (test code; copies of the movement statements in
the reference's order with the side effects removed). `Predict(p, cmd)`:

- `PredictLatchInput`: step 1 for one player.
- `PredictPlayerProcess`: `playerProcess` without `powerupProcess`, without
  the crush damage, the effect counters, the dropped hand, the air supply and
  the diving suit; calls `PredictInput`.
- `PredictInput`: `ProcessInput`'s movement only: acceleration, turn, spin,
  angle, jump (no sound), posture, look, slope; in death the angle towards the
  killer, `deathTime` and the horizon. Left out: `WeaponProcess`,
  `ActionScan` and its triggers, pack items, holstering, `CheckPickUp`, the
  respawn.
- The player's own sequence (`PredictSeqSpawn`, `PredictSeqProcess`,
  `PredictSeqUpdate`: seq.c's frame decoding and `UpdateSprite` on the
  player's instance; no sound, no callback, no active list).
- Dude loop 2's step for the player: conveyor push, `actAirDrag`, and
  `PredictMoveDude`: `MoveDude` without damage, missile impact, touch, push,
  enter and exit triggers, sounds, listener update, bubble callbacks and
  splash effects. The wall bounce, `CheckLink` (water, goo, stacked
  sectors), the landing bounce and the drag stay.

It draws from no generator (`wrand`, `krand`, `qrand`) and calls no
`hitscan` or `neartag`.

Harness (`blood-trace --predict` with `--camp`, `--long` or
`--mp-session`; trace.c hooks `LongTick`): before each tick the state is saved
(`game_save_sink`); for each player `Predict` runs on it and the state is
loaded back (the state hash must be the saved one, else the run stops). Then
the full tick runs with probes (guard.c's `-finstrument-functions` hooks
call `host_probe_enter`/`_exit`) on 30 game functions, which snapshot every
player's position, velocity, sector, angle, health, posture and a hash of the
move record around each call. The predicted result is compared with the full
tick's; a mismatch is put down to the first stage where the two runs part
(input phase, between the input phase and the player's `MoveDude`,
`MoveDude`, after it) and to the innermost probed function that changed the
player there; in `MoveDude` with no such call, to what changed near the
player since the tick's start (sector heights, slopes and wall points within
3,072 units; blocking sprites within 2,048; the sector's floor velocity or
busy state). The oracle's per-tick hashes still pass with the prototype on
(3001 of 3001 on all three sessions): the save, the prediction and the load
leave the run untouched.

### 2.3 Results

Sessions: E1M1 and CP09 campaign runs (`--camp`: 3,000 ticks of the
oracle's autopilot, skill 4, god mode, gifts every 1,800 ticks) and BB1
BloodBath with 4 players (`--mp-session bb1-dm4`: 3,000 ticks, 12,000 player
ticks). "Exact" = x, y, z, the three velocities and the sector equal.

| Session | Player ticks | Exact | Exact and move record equal | Move record equal |
|---|---:|---:|---:|---:|
| E1M1 camp | 3,000 | 2,480 (82.67%) | 2,470 | 2,522 (84.07%) |
| CP09 camp | 3,000 | 2,539 (84.63%) | 2,477 | 2,630 (87.67%) |
| BB1 dm4 | 12,000 (11,630 alive) | 11,484 (95.70%) | 11,460 | 11,510 (95.92%) |

The angle is equal on every exact tick. Mismatches by cause (stage: probed
cause; position error of the prediction, xy mean and max, z max, in map
units):

| Cause | E1M1 | CP09 | BB1 | xy mean / max | z max |
|---|---:|---:|---:|---|---:|
| between: explosion push (`ConcussSprite`) | 419 | 301 | 43 | 13-35 / 463 | 10,374 |
| between: moving sector carries the player (`TranslateSector`) | - | 144 | - | 276 / 498 | 0 |
| MoveDude: doors, lifts, sectors near the player moved earlier in the tick | 100 | 16 | 356 | 3-14 / 317 | 65,536 |
| MoveDude: a blocking sprite near the player moved (dudes, players) | 1 | - | 50 | 41 / 267 | 7,676 |
| MoveDude: the sector's floor velocity changed this tick | - | - | 3 | 0 | 0 |
| between: damage (`actDamageSprite`: death posture and sequence) | - | - | 44 | 12 / 46 | 2,735 |
| input phase: damage | - | - | 7 | 15 / 69 | 2,803 |
| input phase: respawn (`playerStart`) | - | - | 9 | 16,243 / 32,295 | 83,028 |
| between: touch (`ProcessTouchObjects`: a dude on the player) | - | - | 3 | 0 | 6,384 |
| between: animation (`seqProcess`, after a death) | - | - | 1 | 33 | 0 |
| position exact, move record word 11 (`zView`): `SpawnShellEject`, `SpawnBulletEject` | 8 | 55 | 2 | 0 | 0 |
| position exact, move record word 3, 24 or 25 (height, hit, ceilhit): doors, lifts, blockers | 2 | 7 | 22 | 0 | 0 |
| unexplained | 0 | 0 | 0 | | |

The shell and cartridge ejection (`SpawnShellEject`, `SpawnBulletEject`,
weapon.c, QAV callbacks of the shotgun and the tommy gun) set the player's
`zView` to its rest height: a reference quirk that makes the eye jump when
those guns fire.

### 2.4 Evidence that the predictor itself is exact

For every tick whose mismatch first shows in `MoveDude` (557 over the three
sessions), and as a control for the exact moves of every 16th tick (1,033),
the tick is run again from its start (`RerunTick`: `game_tick` without the
session's gifts), the state is saved at the entry of the player's own
`MoveDude` (its call number in the tick, found by the probes), that state is
loaded, `PredictMoveDude` runs on it, and its result is compared with the
server's `MoveDude` exit (position, velocity, sector, move record). Equal in
557 of 557 and 1,033 of 1,033; the rerun reproduced the entry state every
time. So with the server's world, `PredictMoveDude` is the server's
`MoveDude`, and those mismatches come from the world being one tick older.

### 2.5 What prediction does with each kind

| Kind | Proposal | Why |
|---|---|---|
| Explosion push | let the server correct | needs the explosion sprite's extension data and the order of the tick's explosions; corrections are 13-35 units on average |
| Moving sector carrying the player (CP09's sliding coffin, trains) | server corrects in v1; v2: extrapolate the carrying sector's last per-tick displacement in prediction | a sustained error of the carrier's speed times the ticks predicted ahead (276 units a tick here): the client sees itself lag the platform |
| Doors, lifts and sectors that moved earlier in the tick | let the server correct | the client's geometry is the newest frame's, at least one tick old (net-qw.md 6.2's known inexactness); errors are small (mean 3-14) except a lift reversing under the player |
| Other sprites that moved (monsters, other players) | let the server correct | as in QuakeWorld |
| Damage, death, respawn, touch | let the server correct; respawn and teleports snap (net-qw.md 6.4) | server rules |
| Triggers: sector enter and exit, teleports, touch triggers, pushes, the action key | never predicted (`game_net_predict` leaves them out) | a teleport arrives as a snap |
| Pickups, weapons, pack items, powerup timers | never predicted; the HUD record carries the result | |
| Water, goo, stacked sectors (`CheckLink`) | predicted (in `MoveDude`, which the recheck shows exact); no mismatch in the sessions is put down to a link | posture, medium and the jump out of water are movement |
| Conveyors and wind (`panVel`, `windVel` with `busy`) | predicted from the sector extras (busy, state) | static fields from the map's records, the busy state from the extras |
| Landing on a moving floor (`velFloor`) | predicted from the sector extras | `MoveDude` reads `velFloor`, `velCeil` |
| Eye reset by shell ejection | let the server correct `zView`; smooth it like the position | weapon prediction (G7) could replicate it |
| Sounds of the player's own movement (jump 700, fall scream 719, landing 701 and `playerLandingSound`, water 720 and 721) | made by `game_net_predict` when `first`, marked on the server with `eng_net_origin(player, 0)` | six call sites |

Limits of the measurement: the prediction ran against the world of the tick
before (zero latency). A client predicting k ticks ahead of the newest frame
sees doors, lifts and other sprites k ticks late, so the mismatch rate rises
with latency for those kinds; the explosion, damage and respawn kinds do not
depend on it. The autopilot inputs set no look, spin or centring buttons, so
those paths ran only at rest; they are plain arithmetic on the move record.

## 3. Answers G2-G16

**G2: reach.**
- Running straight at full stick: acceleration `mulscale8(0x4000, 2048)` =
  131,072 per tick; air drag 128/65,536 and ground drag `gDudeDrag` 0x2a00
  per tick give a terminal velocity of about 789,000, a step of 192 units a
  tick (`ClipMove` takes velocity >> 12); diagonally (forward and strafe) 272.
- Measured largest steps (full ticks): 510 (E1M1), 612 (CP09), 2,479 (BB1);
  largest `MoveDude` step 538, 573, 355 (explosion pushes and falls).
  Larger jumps are respawns (32,295) and link crossings (7,082 on E1M1).
- Clip distance: player `clipdist` 48 (`gPlayerTemplate`, dude.c), so
  `clipmove` and `pushmove` use 192; `getzrange` uses 192 + 16 = 208.
- R_p = 2,048 covers 6 ticks of prediction ahead at 272 a tick plus 208 of
  reach; for more ticks ahead, 272 a tick more.
- `CheckLink` moves the player into the linked sector of a water, goo or
  stacked-sector link, which can be anywhere on the map. The "every sprite
  within R_p" rule must also hold around the other end of every link within
  R_p (the link's offset added), not only through the flood.

**G3: the move record (120 B, 30 words, little endian, every bit defined).**

| Word | Contents |
|---:|---|
| 0-2 | `xvel`, `yvel`, `zvel` of the player's sprite (game arrays, not table fields) |
| 3 | posture 2 bits, lifeMode 2, isRunning, isUnderwater, cantJump, fallScream, `input.keyFlags.lookCenter` (latched), jump boots active, xsprite `medium` 2 bits, seq playing, seq frame 8 bits, xsprite `height` low 8 |
| 4-10 | bobPhase, bobAmp, bobHeight, bobWidth, swayAmp, swayHeight, swayWidth |
| 11-14 | zView, zViewVel, zWeapon, zWeaponVel |
| 15-18 | q16look, q16horiz, q16slopehoriz, slope |
| 19-21 | q16ang, angold, spin |
| 22 | deathTime |
| 23 | xsprite `height` |
| 24-26 | `gSpriteHit` hit, ceilhit, florhit |
| 27-28 | the player's sequence: nSeq; timeCount and callback |
| 29 | fraggerId (the dead player faces the killer) |

The sprite's own fields (x, y, z, ang, sectnum, cstat, picnum, repeats,
clipdist, flags) are table fields and come with the sprite. Not in the
record: `restTime` (idle sounds only). Measured changes per tick: mean 13.8,
12.7, 13.0 words; 95th percentile 17-18; at most 23.

Other state movement reads, and whether it changes in play:

| State | Changes in play | Carried by |
|---|---|---|
| sector extension: `busy`, `state` (conveyor push and wind scale with them) | yes | sector extras |
| `velFloor[]`, `velCeil[]` (moving floors; landing, and whether `MoveDude` runs at all) | yes, while a sector moves | sector extras |
| sector extension: `panVel`, `panAngle`, `panAlways`, `windVel`, `windAng`, `windAlways`, `Underwater`, `Depth`, sector `type` | no (map records) | thin map start |
| `gUpperLink[]`, `gLowerLink[]` (warp.c) | no | thin map start (`warpInit`'s link part) |
| link marker sprites: `type`, `owner` (the other end), `x`, `y`, `z`, `sectnum` | no after map start | thin map start: the client's own copies (`warpInitThin`, read through `warpMarker`); the client never reads the marker sprites, which the visible set need not hold |
| `pPosture` (posture table), player `clipdist` | only with lifeMode | `gPostureDefaults`; lifeMode in the record |
| xsprite `health` (the dead branch) | yes | HUD record |
| the killer's sprite position (dead, facing it) | yes | sprite table |
| wall and sprite extension fields | not read by movement | |

**G4: the HUD record (164 B, 41 words).** health (xsprite, 20 bits);
`burnTime` (flames over the view); armor[3]; ammoCount[12] (6 words of two
16-bit counts); one word of curWeapon, weaponAmmo, weaponQav, weaponState;
weaponTimer; throwPower (throw gauge); pwUpTime of the 14 power-ups the view
and the HUD read (12, 13, 14, 17, 18, 19, 23, 24, 25, 26, 28, 29, 30, 39);
pack: curAmount of the 5 items, their active bits, packItemId; packItemTime;
one word of keys (8 bits), hand (choking), flashEffect, teamId, nWaterPal;
painEffect, pickupEffect, blindEffect, chokeEffect, flickerEffect,
quakeEffect, tiltEffect, visibility. Measured changes per tick: mean 2.0
(E1M1), 2.3 (CP09), 1.2 (BB1); 95th percentile 3-5; at most 9.

What the view reads besides it: the move record (camera, bob, sway, slope,
horizon, eye and weapon heights, underwater, medium), the clock (game_view's
`clock`, the weapon's idle frame `totalclock % length`, the lighting wave,
the power-up blink, the delirium roll: from the client's tick, section 6
`game_net_client_tick`), `gVisibility` (map), the map title (`gLevelTime`,
the level table), the messages (engine's `eng_msg`). Palette and tint are
computed from these as in local play; shake draws from the view generator
`qrand` on the client; the death view is the record's `deathTime` and
`q16horiz` on the body's position.

**G5: player slots.**
- Today every player of the connect list (players 0..n-1, `SetPlayers`,
  blood.c) has a body from map start; a slot with no client would be a body
  that stands still and can be killed for frags.
- The reference removes a player in `netPlayerQuit` (network.cpp, not
  ported): kill the sequence, post the body for deletion, unlink it from the
  connect list, decrement `gNetPlayers` (and `numplayers`). Adding one
  mid-match is
  `playerStart(nPlayer, 0)` as a respawn does (start zone by game type).
- So `game_net_player_slot(player, active, name)` can do both, keeping
  `numplayers` as the slot count (input bound) and `gNetPlayers` as the
  active count (the reference's meaning: frag bar rows in viewmp.c, the
  `0x8000/(gNetPlayers-1)` chance in callback.c). One reference bug to fix
  for online play: `LifeLeechOperate` (triggers.c) tests `nPlayer <
  gNetPlayers`, wrong once slots have gaps; it should test the slot's
  activity. The server calls it with `active` 0 right after
  `game_map_start` for every slot without a client.
- Maximum: the game's tables are sized for 8 (`kMaxPlayers`: gPlayer,
  gPlayerTemp, the player dude types, the BloodBath start zones, the frag
  matrix); `GAME_PLAYERS_MAX` (4) is the split-screen limit and only
  `game_new_match` clamps to it. Online maximum 8 needs a separate
  `GAME_NET_PLAYERS_MAX 8` (engine header) and that clamp raised for online
  matches; nothing else in the game changes.
- Names: `gProfile[i].name` ("Player n" from `game_new_match`), read by the
  obituaries and frag messages (`PlayerSprintf`) and the frag bar. Colours:
  `teamId` (teams: palette 11+teamId on the body, the status bar's palette);
  in BloodBath the bodies are not recoloured. Names reach the server with the
  slot (`game_net_player_slot`'s `name`) and the clients as a reliable game
  event (`eng_net_event`, slot + 15 characters; `game_net_event` writes
  `gProfile`).

**G6: camera.** First person only (view mode 3; no third-person view is
ported). The camera is the player's body (`gPlayer[p].pSprite`) at `zView`,
also while dead (the body stays until the respawn on the use key; the camera
turns to the killer). `game_view` passes the camera through `CheckLinkXYZ`,
so with the eye above a water surface and the body below (or the reverse) the
camera's sector is the linked one: the flood through linked floors and
ceilings (net-qw.md 5 step 2) covers it. No separate camera sector is needed.

**G7: weapon prediction.** Possible, not in v1. The weapon is a state
machine in `WeaponProcess` (weapon.c, 2,751 lines) driven by `weaponState`,
`weaponTimer`, `weaponQav`, ammunition and power-ups (all in the HUD record)
and the usercmd; its effects come from QAV frame callbacks (`FireShotgun`,
`FireTommy` ...: hit scans, missiles, ammunition, shell ejection). With the
same prediction flag as movement, `WeaponProcess` could run with the
callbacks and sounds left out, reconciled from the HUD record per usercmd as
movement is. Cheaper first step: start the fire QAV locally on the fire press
when the weapon is ready, adopt the server's weapon words when they arrive.
Estimate 100-150 lines for the first step, 400-600 for full animation
prediction. Risk: per-weapon branches (13 weapons, akimbo, alt fire) where the
callbacks change the state (ammunition, throw power).

**G8: extras and excluded fields.**
- Sprite extras E_s = 4 B. What `game_view_sprites` (viewsprite.c) reads
  besides the table: `xsprite.state` (switch toggles' frame), `xsprite.data1`
  (combo switch frame), `xsprite.target` (a flare on the viewer is hidden; the
  hand choking a player is hidden), `xsprite.aiState == &hand13A3B4`,
  `gSpriteHit[].florhit` non-zero (falling things' frame, shadows), and
  `qsprite_filler` (detail level). The implementation found three more
  (`xsprite.burnTime` > 0: a burning sprite's shade; `respawnPending`: the
  respawn marker's picture; `data2` non-zero: the circular saw's blood);
  the final layout is in section 9.
  `set_sprite_extra` unpacks them into the same tables (`xsprite[extra]`,
  `gSpriteHit[extra]`) so the view code is unchanged.
- Sector extras E_sec = 12 B: `busy` (17 bits) and `state` (the lighting
  wave reads `busy`; conveyors and wind read both); `velFloor`; `velCeil`.
  Unpacked into `xsector[extra]`, `velFloor[]`, `velCeil[]`. Over the draft's
  limit of 4 (section 6).
- Wall extras E_w = 0: the view's wall panning is done by the simulation's
  `DoSectorPanning` into the wall table fields (sent as display fields).
- `excl_sprite`: `yvel` and `zvel` (`inittype`): never read by thin-mode
  code. `xvel` (`index`), `owner`, `lotag` (`type`), `hitag` (`flags`),
  `extra`, `yoffset` are read.
- Tags: none needed; sector and wall `lotag`, `hitag` and `extra` never
  change in play (the map's are in B0).

**G9: list order.** No thin-mode code walks the status or sector lists: the
view files (view.c, viewhud.c, viewsprite.c, viewmp.c, sectorfx.c) have no
list walk; `game_view_sprites` works on the renderer's copies. Prediction
depends on the sector chains only through the engine's `clipmove`,
`pushmove` and `getzrange` (the entry keys of 4.2.4).

**G10: sounds for one player.**
- Non-3D calls (`sndStartSample`, sound.c), by call site: to one player:
  "It's locked" and "That requires a key." (3062, 3063; player.c
  `ProcessInput`, 5 sites), the suicide sound (`playerFrag`), the frag taunt
  (the killer), the choke "finish him" sample (callback.c, the target); to
  all: the flag stolen, dropped and returned sounds (player.c, callback.c, 12
  sites) and the map's player-sound trigger (triggers.c). The weapon QAVs'
  sounds are 3D at the player; the choking hand's QAV is view-side.
- Proposal: `eng_net_origin(player, ENG_NET_ONLY)` around the 8 one-player
  sites. No `eng_snd_play_to` needed.
- `eng_snd_playing`: read only by sound bookkeeping (asound.c ambient
  voices, sound.c channels), never by simulation state (no hashed or saved
  value depends on it).

**G11: thin state.** In the `game state` row (sizes at pool 2048, from
`gameMemReport`): costable 8,192 (movement and view trigonometry), gPlayer
13,504 (8 players; the view reads other players' fields), weaponQAVTable
4,032 (the weapon layer), xvel/yvel/zvel 24,576, gSpriteHit 24,576, siSprite
32,768 and qsprite_filler 2,048 (indexed by sprite or extension index, so the
same movement and view code runs on the client): **109,696 B**. In the `map`
row, the per-map tables thin mode keeps (xsprite, xsector, xwall, velFloor,
velCeil, gUpperLink, gLowerLink, shadeList, panList, qsector_filler): about
67 KB on E1M1 by the table sizes of `gameMemReport` (xsprite 57,568 B of it,
56 B a record); the rest of local play's per-map tables (event buckets, rest
positions, busy and rx lists, the sequence instances of walls and sectors)
is not allocated. With the engine's net part (43-48 KB) the state row holds
about 158 KB of 262,144 B.
A smaller thin state (about 30 KB) is possible by giving prediction its own
one-player storage, at the cost of a second copy of the movement code; not
proposed, because the one shared source is what keeps the prediction exact.
SEQ: the client needs only the local player's posture sequences (dude
`seqStartID` + 0, 8, 9, 10, and the death ones for the dead view); other
sprites' pictures come in the sprite fields. The SEQ resources stay in
`game resources` as today.

**G12: buttons.**
- Held (repeat on substitution): JUMP, CROUCH, FIRE, ALTFIRE, RUN, LOOKUP,
  LOOKDOWN, the sticks.
- One-shot (latched by OR in `ProcessFrame`, cleared when consumed; clear on
  substitution): USE, PREVITEM, NEXTITEM, USEITEM, PREVWEAPON, NEXTWEAPON,
  HOLSTER, LOOKCENTER, SPIN180, LASTWEAPON, BEASTVISION, CRYSTALBALL,
  JUMPBOOTS, MEDKIT, and `weapon`. `turn` and `look` are deltas: set them to
  0 on substitution (see G13 for the lost angle).
- Strip always (the server): PAUSE (`gPaused` would pause every player) and
  RESTART (`levelRestart` for everyone).
- USE when dead online: once the death sequence ended, the body becomes
  blood chunks and `playerStart(p, 0)` respawns the player (`ProcessInput`'s
  dead branch; the single-player restart is not taken outside single
  player).
- Proposal: the masks in `game_net_layout_t` (`oneshot_buttons`,
  `strip_buttons`), so the engine needs no Blood knowledge.

**G13: limits.**
- `turn`: no limit; `q16ang = (q16ang + turn) & 0x7ffffff`.
- `look`: no per-tick limit; `q16look + (look << 3)` clamped to the look
  range (-347..289 in 16.16).
- `forward`, `strafe`: no clamp in the game; the acceleration is linear in
  them (`mulscale8(accel, forward)`), so the server must clamp to
  -2048..2048 (a larger value is a speed hack). 2048 and 2047 differ (one
  step in 2,048 of acceleration), so the client must predict with the value
  it sends: clamp to 2047 on the client before predicting.
- A substituted tick loses that tick's `turn`: the server's angle then
  differs from the client's for good, and the reconciliation snaps the
  client's view by the lost turn. Proposal: the CMD carries, per usercmd, the
  client's predicted `q16ang` before it (`game_net_player_angle` on the
  client); when the server's differs (after a substitution), the server adds
  the difference to that usercmd's `turn` once. One game function.

**G14: view writes.** Only the sector lighting (`DoSectorLighting`,
sectorfx.c): sector floor and ceiling `shade` and `pal`, wall `shade` and
`pal` of the shaded sectors, and the extension's `shade`, `floorpal`,
`ceilpal`. `SectorLightingUndo` takes all of it out and is idempotent:
`game_net_unview` is that call. `game_view_sprites` writes only the
renderer's copies; the view writes no sprite.

**G15: thin map start.** Yes, from `game_map_t` and the match: the
extension records (dbLoadMap's decoding of the map's records, db.c, without
inserting sprites: the tables are B0's), `InitSectorFX`'s lists, the link
tables (`warpInit`'s link part only: no deletion of start markers, which come
from the server as removes, and no writes to the marker sprites; the client
keeps copies of the markers as `warpInit` leaves them, `owner` and `z`
included, section 9), `gVisibility`, the level's
title (`levelSelectMap`), tile keeps. Not run: `actInit`, `evInit`,
`trInit`, `ambInit`, `playerInit`, the AI units, the music. The match
settings (game type for the HUD, the frag bar, keys and teams) are needed
too, hence the `match` argument (section 6).

**G16: the row.**
- `game_init` (unit `ginit`, blood.c `b64_unit_ginit`) allocates the whole
  row content: `gameMemBoot` (gamemem.c, the `BOOT_TABLES` list, 239,968 B
  at pool 2048 on the host), then fills it (`trigInit`'s costable,
  `WeaponInit`'s QAVs).
- Repeating it after a reset is safe: `game_set_mode(GAME_RUN_LOCAL)` =
  `eng_code_run("ginit", ...)` again.
- Pointers into the row outside it, all rebuilt by `ginit`: the 22 table
  pointers (globals in the resident image's `.bss`), `weaponQAV[]` (pointers
  into weaponQAVTable), `gMe` and `gView` (into gPlayer). Pointers out of the
  row into the map row (`gPlayer[].pSprite`, `pXSprite`) are rebuilt by every
  map start. None in code-unit tables (units hold code only). View state
  outside the row (the choking hand's QAV, the delirium roll, `qrand`) holds
  no pointer into it.

## 4. Records (the bytes on the wire)

All three records are words in little endian, built member-wise
(`MoveRecord`, `HudRecord` in `test/predict.c` are the prototypes of the
move and HUD records). Global record (56 words, 224 B): team scores (2), the
kill and secret counters for co-op statistics (5), a flags word (flags
dropped, slots active, connection problems), and per slot (8 slots, 6 words
each): fragCount; an appearance word (alive, teamId, hasFlag, curWeapon,
posture, lifeMode, flashEffect, shadow cloak, death mask, doppelganger,
reflective shots: what `game_view_sprites` reads of other players);
fragInfo[8] as 16-bit counts (`game_match_stats`). The clock (`gFrameClock`,
`gLevelTime`) is not in it: both are the frame's server tick times 4 and the
tick.

## 5. Thin mode in the game

`game_net_set_*` write the records and extras into the tables the local game
already reads (gPlayer, `xsprite[extra]`, `gSpriteHit`, `siSprite`,
`xsector`, `velFloor`), so `game_view`, `game_view_sprites`,
`game_draw_2d` and `game_net_predict` are the local code unchanged. What
thin mode adds: the thin map start, the record and extra coders, the client
tick (clock and view state), the prediction entry and its guards.

## 6. Interface proposal (game.h and eng.h)

```c
typedef struct {
 uint16_t move_bytes;      /* 120 */
 uint16_t hud_bytes;       /* 164 */
 uint16_t global_bytes;    /* 224 */
 uint8_t sprite_extra;     /* E_s 4 */
 uint8_t sector_extra;     /* E_sec 12 (draft limit 4) */
 uint8_t wall_extra;       /* E_w 0 */
 uint8_t tags;             /* 0 */
 uint32_t excl_sprite;     /* yvel, zvel */
 uint16_t client_sprites;  /* C: client-only slots the game uses; 0 */
 uint32_t oneshot_buttons; /* cleared on substitution (G12) */
 uint32_t strip_buttons;   /* GAME_IN_PAUSE | GAME_IN_RESTART */
} game_net_layout_t;
void game_net_layout(game_net_layout_t *out);

/* Both sides. */
uint32_t game_net_move_record(int32_t player, uint8_t *out);
uint32_t game_net_hud_record(int32_t player, uint8_t *out);
uint32_t game_net_global_record(uint8_t *out);
void game_net_sprite_extra(int32_t sprite, uint8_t *out);
void game_net_sector_extra(int32_t sector, uint8_t *out);
void game_net_wall_extra(int32_t wall, uint8_t *out);      /* E_w 0: nothing */
int32_t game_net_player_sprite(int32_t player);           /* gPlayer[p].nSprite; the body, also dead */
int32_t game_net_player_angle(int32_t player);            /* q16ang (G13) */

/* Server. After game_map_start, active 0 for every slot without a client;
 * active 1 spawns the player as a respawn does (playerStart), name into its
 * profile; active 0 removes the body and unlinks the slot. */
void game_net_player_slot(int32_t player, int32_t active, const char *name);

/* Client. */
void game_set_mode(int32_t mode);  /* LOCAL: game_init's tables again; THIN: nothing */
void game_net_thin_map_start(const game_map_t *map, const game_match_t *match, int32_t player);
void game_net_set_move_record(int32_t player, const uint8_t *bytes);
void game_net_set_hud_record(int32_t player, const uint8_t *bytes);
void game_net_set_global_record(const uint8_t *bytes);
void game_net_set_sprite_extra(int32_t sprite, const uint8_t *bytes);
void game_net_set_sector_extra(int32_t sector, const uint8_t *bytes);
void game_net_set_wall_extra(int32_t wall, const uint8_t *bytes);
void game_net_predict(int32_t player, const game_input_t *cmd, int32_t first);
void game_net_unview(void);                                /* SectorLightingUndo */
void game_net_event(const void *bytes, uint32_t n);        /* names (G5) */
void game_net_client_tick(uint32_t tick);
```

Semantics and the changes against the draft:

1. **`game_net_layout_t`**: E_sec 12 (draft: at most 4), for `velFloor` and
   `velCeil`, which prediction needs on lifts; three new fields:
   `client_sprites` (Blood v1 makes no local sprites, so C = 0; the game's
   sprite-indexed tables are sized by the pool, and P + 256 would overflow
   them on pool-2048 maps), `oneshot_buttons`, `strip_buttons` (G12).
2. **`game_net_thin_map_start`** takes the match settings (G15).
3. **`game_set_mode(GAME_RUN_THIN)`** allocates nothing, as drafted; the thin
   map start allocates the thin state (section 3 G11, about 110 KB, not the
   draft's 20-60 KB) at every map, because thin mode resets the row at every
   map load.
4. **`game_net_player_slot`** takes the player's name; the server calls it
   with 0 for empty slots after `game_map_start`; `gNetPlayers` follows the
   active count (G5).
5. **`game_net_predict`**: as drafted. Writes the player's sprite (x, y, z,
   ang, sectnum through `changespritesect`, and its sequence's picnum, shade,
   pal, repeats, cstat and flags), `xvel`/`yvel`/`zvel`, the player's
   `xsprite` height and medium, `gSpriteHit`, the player's sequence instance
   and the move-record fields of gPlayer. Reads the tables, the move record,
   the HUD record's health and the extras. Sounds only with `first` (six
   sites, section 2.5). It is the server's code behind a flag (section 7),
   not a second implementation.
6. **`game_net_client_tick(tick)`** takes the client's tick: the view's clock
   (`gFrameClock` = 4 x tick, `gLevelTime` = tick, and `totalclock` = 4 x
   (tick - 1), where `game_tick` left it for the view after that tick: the
   weapon's idle frame and the lighting wave read it), the delirium roll and
   the shake (`viewUpdateDelirium`, `viewUpdateShake`) per tick. No local
   sprites in v1.
7. **New `game_net_player_angle`** for the angle check of G13 (optional).
8. **`game_net_event`** carries the player names; nothing else in v1.
9. **Sound origins** (eng.h, as drafted): `eng_net_origin(player,
   ENG_NET_ONLY)` at 8 sites (G10), `eng_net_origin(player, 0)` at the 6
   predicted movement sounds.
10. Unchanged: `game_net_move_record`, `_hud_record`, `_global_record`, the
   sprite and sector extras, `game_net_player_sprite`, `game_net_unview`.

## 7. Work estimate

| Item | Lines | Notes |
|---|---:|---|
| prediction flag in player.c and actormove.c: guards at the side-effect sites (playerProcess 8, ProcessInput 15, MoveDude 25), the player's own sequence step, `game_net_predict` | 250-350 | the prototype's copies show the split; the guards keep one source for server and client |
| records and extras: layout, move, HUD and global records out and in, sprite and sector extras | 450-600 | |
| thin mode: `game_set_mode`, thin map start (record decoding from db.c, sector effect lists, links, title, keeps), client tick, `game_net_unview` | 300-400 | |
| player slots, names event, `gNetPlayers`, the LifeLeech test, sound origins (14 sites), angle | 150-250 | |
| tests: the prototype as a gate (prediction exact on uninterfered ticks, the recheck) on the three sessions; a thin-client host test (records and extras applied to a thin client give the local game's `game_view`, `game_view_sprites` and HUD calls) | 400-500 | `test/predict.c` exists (1,500 lines) |
| **total** | **1,550-2,100** | |

Risks:

1. **Server exactness.** The guards go into the server's own movement code;
   any slip changes the simulation. The oracle gates (`blood-trace`,
   `blood-long`, `blood-camp`, `blood-mp`) catch it; the prediction gate
   catches the client side.
2. **Moving platforms** (CP09's coffin slide: 144 ticks, 276 units a tick):
   the client lags the platform by its speed times the ticks predicted ahead
   until v2 extrapolates the carrier.
3. **Latency.** The rates above are at zero latency; doors, lifts and other
   sprites get worse with each tick of prediction ahead.
4. **Lost turns** on substitution snap the view (G13) unless the angle check
   goes in.
5. **Eye jumps** when the shotgun or tommy gun fires (`zView` reset):
   corrected by the server one round trip later; smooth `zView` like the
   position.
6. **Link crossings** put the player far away in one tick: the visible set
   must cover the far end of links near the player (G2).
7. **Slot gaps** expose reference code that assumes players 0..n-1 (one
   found: `LifeLeechOperate`).
8. **RAM**: thin state about 110 KB plus the net part; fits, with about
   100 KB of the row left.

## 8. Reproducing

```
make BUILD_DIR=$B64_WORK/builds/GameNet blood-host
T=$B64_WORK/builds/GameNet/blood-host/blood-trace
F="--fixtures $B64_WORK/fixtures --data $B64_WORK/data/blood"
$T $F --camp e1m1 --predict
$T $F --camp cp09 --predict
$T $F --mp-session bb1-dm4 --predict      # -v prints every mismatch
```

Each takes 2-6 minutes (a save and a load per player per tick, a rerun of
the tick for each recheck).

The implementation's checks (section 9): `make blood-net`.

## 9. Implementation (branch m8-gamenet-impl)

`net.c` implements `include/b64/game.h`'s online section as specified in
`docs/specs/blood-net.md` 1-6. Shared code changed behind the flag
`gNetPredict` (player.c, actormove.c, seq.c, callback.c), with local play
bit-identical (the oracle gates):

- **Prediction** = `ToGINPUT`, `playerLatchInput`, `playerProcess`, the
  player's own sequence step (`seqProcessOne`), `actMoveDudeStep` (dude
  loop 2's body, factored out). Guards skip damage, triggers, items,
  weapons, respawn, callbacks, effects; the six movement sounds go through
  `playerMoveSound` (only when `first`; `eng_net_origin(p, 0)` on the
  server); the eight others through `ENG_NET_ONLY`.
- **Thin map start** (gstart unit op `kGStartThin`): the map, its extension
  records (`dbLoadMapThin`), the level, the lighting list
  (`InitSectorFXThin`), the links (`warpInitThin`), the precache; the thin
  tables (ginit op `kGInitThin`): 117,888 B at pool 2,048. It writes no
  world table: records go to the indices the server's map start assigns
  (free-list order), which the join's `extra` fields name. The lighting list
  is built from the records' `reference`, not from `sector[].extra` (still
  the file's at that point).
- **Bodies**: the move record's word 29 is fragger + 1 | (body sprite + 1)
  << 16, the global record's slot word 0 fragCount | (body + 1) << 16; the
  client binds `gPlayer[p].pSprite`/`pXSprite` from them.
- **HUD word 40**: nextWeapon, `weaponMode[curWeapon]`, qavLoop,
  qavCallback (the prototype left it unset).
- **Sprite extra** (4 B): target + 1 (bits 0-13), state 14, hand choking 15,
  florhit non-zero 16, burning 17, respawnPending 18-19, data2 non-zero 20,
  qsprite_filler (at most 15) 21-24, data1 clipped to 0..127 25-31. Sets
  write only what the bits contradict, so the server's own bytes change
  nothing.
- **Slots**: `numplayers` is the slot count, `gNetPlayers` and the connect
  list the active slots; emptying kills the sequence and posts the body,
  filling resets the player, clears the others' frags against the slot and
  starts it as a respawn. `LifeLeechOperate` tests `playerSlotActive`.
  `game_new_match` clamps to `GAME_NET_PLAYERS_MAX` (8); split-screen stays
  at 4 in the shell.
- **Engine requirement**: with more than 4 players the game sends messages
  to players 4-7 (`viewSetMessageTo`, `viewSetMessageOthers`: obituaries,
  frags, key and lock messages); `eng_msg_to` (engine/ui/msg.c) rejects
  `player >= GAME_PLAYERS_MAX` today and needs `GAME_NET_PLAYERS_MAX` on the
  server. The host harness's `eng_msg_to` is sized 8.
- **Links on the client** (`warp.c`): every read of a link marker (the
  `CheckLink` pair, `GetZRange`, `GetZRangeAtXYZ`, `VectorScan`, `MoveDude`,
  the AI's `CanMove`, the swim check) goes through
  `warpMarker`: the sprite in local play, in thin mode the copy the thin
  map start made of it (game state row, 44 B a marker, 4,048 B on CP09's 92
  links: the map row has no room, local play's map start leaves 2,940 B of
  it on CP09; `--net-reset` checks that the thin start takes no more of the
  map row than local play's map start; `extra` from the record's
  `reference`, as `dbLoadMapThin` leaves the map's `extra` in the table). The
  visible set may leave a marker out of the client's table (never sent, or
  removed), and a crossing reads both ends.
- **Absent body** (`viewBodyPresent`): the client's table can lack the
  player's body while the move record names it (the engine removes the own
  body, or the record names a body not placed yet). `game_net_predict` then
  does nothing and `game_view` gives that player's last camera (and frame:
  sway, sector for the 2D layer); `game_draw_2d` reads the camera's sector in
  place of the body's. Seen on CPBB03 (exact-4-oracle, client 1, tick 2330,
  `qw-pred ... sect=1`): with the body's `sectnum` -1, `CheckLinkXYZ` read
  `gUpperLink[-1]`, before the table (0 in the host harness: sprite 0 taken
  as a link marker, its owner -1), and stopped at its `nLower` assertion.
  CPBB03 has no links; the server's and the client's link tables are equal
  (`--net-links`).
- **Engine request (own body)**: the sprite the client's last applied move
  record names (`game_net_player_sprite` on the client, the engine's `own`)
  should never be absent from the client's table: a frame whose move record
  names a new body carries that body's place in the same frame (not
  deferred by the budget), and the old body's remove is sent only in or
  after that frame. The game survives either case (above), but the view
  freezes and prediction stops while it lasts.
- **Bodies the client has not got**: the global record names every
  player's body, and the client's table may lack it (out of the visible
  set, deferred by the budget) or hold an older occupant there (an update
  not applied yet). An absent slot keeps its last occupant's fields, its
  `extra` too, and the server may have given that record index to another
  sprite since. A thin client therefore binds a body's extension record
  only when the body is present, never binds another player's body to the
  own body's record, binds the own body first, and sets the record's
  `reference` for the own body only (seq.c's `UpdateSprite` reads it, for
  the own body's sequence, the only one a thin client runs); the global
  record's alive-to-health sync writes only a bound record. Seen on BB1
  (`net-qw.py loss lat50-loss1`, harness client 2 = slot 0, tick 15720):
  sprite 1296 held record 393 as an effect until tick 14205, the own body
  took 393 at 14341, player 3 respawned into 1296 (record 749) at 15710;
  the global record named 1296 before the client had it, so 393's
  `reference` became 1296, and once 1296 arrived with 749 (in a frame
  without a global record) the own prediction stopped at `UpdateSprite`'s
  `pSprite->extra == nXSprite`. A dead player's binding would also have
  zeroed the own health. (On a release cart, where `dassert` is off, the
  own body's frames go to the other sprite.) The engine's apply order is not
  at fault: records naming bodies the client lacks are expected.
  `blood-trace --qw-cmdlog FILE` runs a server cmdlog again (state hashes
  equal on all 20,300 ticks of that run) and finds every body placed in a
  slot whose earlier occupant held another body's record index (that run:
  ticks 6353 and 15710); each gets a thin client given the slot as the
  client kept it, then the body: the old binding stops at the same assertion
  on both, the new passes. `--net-bodies` (BB1 and CPBB03 at tick 100):
  the same with the next player's slot holding the own record index,
  absent and present, the player dead.
- **Records of mixed ticks**: the engine sends and resends record words one
  by one (a lost word goes again with its current value), so the client's
  record can hold words of different server ticks for a frame or more. Two
  pairs span words and fault when mixed: the sequence (move word 27) and
  its frame (word 3), and the weapon QAV (HUD word 11) and its timer (word
  12). `seqSetInstance` keeps the frame in the sequence and
  `game_net_set_hud_record` keeps the timer in the QAV (0..its duration);
  neither changes a record of one tick (`--net-records` round trips
  unchanged). Seen on BB1 (`net-qw.py loss lat50-loss1`, client 2, tick
  1752, `qw-pred word=3`): `seqStep`'s frame assertion in a replayed
  prediction.
- **Engine request (record snapshots)**: apply a record on the client only
  as one server tick's words: when any word of a record is resent, resend
  every word that differs from the client's acknowledged copy, with the
  values of the frame's tick (the whole record against the last
  acknowledged one, as QuakeWorld deltas from the acknowledged frame), so
  that `game_net_set_*_record` never sees words of two ticks.
- **`game_net_player_alive(player)`** (declared in `b64svc.h` until
  `b64/game.h` has it): 1 alive and in control, 0 dead, from the killing
  blow (health 0) until the respawn's new body has its health (it moves
  from that tick). On the server the player's state (an active slot, a body,
  health > 0); on a thin client the alive bit of the last applied global
  record (slot word 1, bit 0, which the server encodes from this function),
  so one word carries it. `--net-alive` (BB1, CPBB03 matches): 9 and 4
  deaths and as many respawns; a thin client given each tick's global
  record agrees with the server on every tick (a decode from the body word
  instead is caught).

Results (`make blood-net`; E1M1 and CP09 3,000 ticks, BB1 4 players x 3,000):

| Check | E1M1 | CP09 | BB1 |
|---|---|---|---|
| `game_net_predict` = prototype, per player tick | 3000/3000 | 3000/3000 | 12000/12000 |
| exact (position, velocity, sector) | 82.67% | 84.63% | 95.70% |
| sounds / origins with `first` 0 | 0 / 0 | 0 / 0 | 0 / 0 |
| record and extra round trips, every tick | 2,508,671, 0 differ | 6,598,260, 0 differ | 2,525,671, 0 differ |
| thin client = full game (view, sprites, 2D), every 250 ticks | 12/12 | 12/12 | 48/48 |
| move / HUD / global words changed per tick (mean) | 13.6 / 2.0 / 0.05 | 12.5 / 2.3 / 0.15 | 12.8 / 1.2 / 0.16 |

The round trip asserts get, set, get equal and the state hash unchanged by
the set; a changed byte is caught (negative control). Slots (BB1): slot 2
emptied and filled, slot 0 emptied and filled, slot 5 filled in a 4-player
match, each followed by play; all pass.

## 10. N1: `game_view` outside a drawn frame

Yes, for the simulation: `game_view` changes no simulation state, and
`game_net_unview` puts the tables back exactly. What it does change:

1. **Lighting** (`SectorLightingApply`): sector and wall shades and palettes
   in the world tables and `xsector.shade`, until `game_net_unview`. A second
   `game_view` undoes and reapplies it, so it is idempotent within a tick.
   Call `game_net_unview` before applying a snapshot.
2. **`gView` and `gViewFrame`**: `game_view_sprites` and `game_draw_2d` read
   the last `game_view`'s player and frame. An extra call must not fall
   between a drawn view's `game_view` and its `game_view_sprites` /
   `game_draw_2d`.
3. **Shake**: with `flickerEffect` or `quakeEffect` active, the camera's
   shake draws from the view generator `qrand`, so a second call gives a
   different camera and moves the drawn frame's shake on. Picture only;
   nothing simulated or sent reads `qrand`.

Measured (`--net-thin`, every sample): after the drawn view and
`game_net_unview`, a second `game_view` then `game_net_unview` leaves the
sector and wall tables equal to the server's on 72 of 72 samples; the
second camera equals the first on 58 and differs on 14, all 14 with the
view shaking. So the engine may call `game_view` for the eye height before a
frame's drawn `game_view` (or after its 2D layer), followed by
`game_net_unview`; while the view shakes its z carries the shake.
