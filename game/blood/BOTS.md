# game/blood: server bots, the game side (docs/specs/blood-bots.md)

Phase 1 (spec section 9 step 1): the answers to B1-B6 and the move hook
`game_bot_probe` (`bot.c`, server builds only). Ticks are 30 Hz game ticks;
`120 Hz` marks the game's own clock (`gFrameClock`, event times). Distances
are xy units; heights are z units (16 to the xy unit). Every number below
was measured with `blood-trace` (commands in section 8) or read from the
file named.

## 1. B1: the probe on the prediction path

Yes. `game_bot_probe` runs `game_net_predict` (net.c: `playerLatchInput`,
`playerProcess`, `seqProcessOne`, `actMoveDudeStep` behind `gNetPredict`,
which skips weapons, the use key, triggers, pickups, damage, sounds and
events) once per usercmd on a live player's body, then puts back what that
path writes. Beyond the move record of NET.md G3, one tick of movement
touches, and the probe restores or neutralises:

| State | Why it changes | Probe |
|---|---|---|
| the body's place in its sector list and the lists it passed through | `ChangeSpriteSect` in `playerProcess`, `MoveDude`, `CheckLink` (discipline A: a body that left and came back is at the end) | moved back, then the sprites that followed it re-appended in order (engine calls only) |
| the active sequence table | the body's sequence starts (a player before his first tick has none) or ends (non-looping) | whole table saved and restored (`seqActiveSave`, `seqActiveRestore`, seq.c, server builds) |
| `velFloor[]`, `velCeil[]` | cleared by `trProcessBusy` before the players move; between ticks they hold the last moves, at map start `trInit`'s placing of every mover (BB1 sectors 19 and 121: -4,194,304 and -9,437,184, which `MoveDude` takes as a landing at that speed: 924 and 5,148 damage) | zero during the probe (the movers stand still), restored |
| other players' bodies | they block `ClipMove` | blocking bit off during the probe on every player body in the dude list but the probe's own: the graph is the map's (see below) |
| `gView` | `CheckLink` marks `gotpic` for the viewed player (view only) | NULL during the probe |
| damage | the sites skip it under `gNetPredict` | counted instead (`BOT_PROBE_DAMAGE`, section 3) |

Not touched: the generators (`wrand`, `krand`, the view-only `qrand`), the
event queue, sounds, messages, other sprites. The probe does not run the
use key's `ActionScan` (no `gHitInfo` write).

The bodies slots leave behind. The server starts a map with every slot in
play, then takes them all out (`game_net_player_slot` off:
`actPostSprite` to free) and puts its players back in, and builds the walk
graph before the first tick. The posts are carried out by that tick's
`actPostProcess`, so while the graph is built the old bodies still stand
on the start points they began on: picnum 3870, statnum 6 (dude), clipdist
48, blocking, type `kDudePlayer1` + slot, none of them
`game_net_player_sprite`'s. That is the sprite BotEngine4 found blocking
one start on most maps. The probe now clears the blocking bit on every
player body in the dude list (the probe's own aside): live and dead bodies
of slots in play and the bodies left by slots out of play.
`--bot-probe` starts its map as the server does (4 slots out, 2 players
back in: 5 other bodies, 4 left behind, all on start points) and
approaches each body from 8 sides (512 units out, 30 ticks at a run): every
end pose equals the one with that body's blocking bit cleared by hand (BB1,
BB2: 38 approaches, 0 blocked). Control: the same body made a cultist for
the probe blocks at least one approach on every body; the old rule (only
the connected players' current bodies) leaves 6 (BB1) and 7 (BB2) of the
38 approaches blocked.

## 2. B2: movers on the BloodBath maps

Movers are the sectors of types 600-617 (`MoverKind`, test/bots.c): z-motion
(600, 602: door = ceiling moves, lift = floor moves, both = crusher or split
door), slide (614, 616), rotate (613, 615, 617), path (612, none in these
maps) and teleport (604: enter, arrive at the marker). Damage (618) and
counter (619) sectors do not move. Trigger kinds: `use` (the player's use key
on the sector's wall, `Wallpush`, or standing in it, `Push`; `ActionScan`:
the hit within 1,024 along the eye's direction), `enter` (the sector's own
`Enter`/`Exit`, or another sector's that sends to it), `switch` (a wall or
switch sprite elsewhere, used), `shoot` (a wall, switch or thing shot or
destroyed), `blast` (a wall crack, type 408, broken only by explosions),
`timed` (a timer sprite, or a sector that loops on and off by itself),
`start` (level start). A mover can have several (BB1 sector 117: 24 switch
walls). `returns`: a door that goes back by itself after its wait.

| Map | Movers by kind | Triggered by (movers with that kind) | Self-returning |
|---|---|---|---:|
| BB1 | 44: door 6, lift 18, lift+ceiling 2, floor+ceiling 8, slide 5, rotate 5 | use 17, enter 8, switch 13, blast 11, start 1, other 2 | 18 |
| BB2 | 23: door 3, lift 7, lift+ceiling 1, floor+ceiling 2, slide 4, rotate 6 | use 11, enter 1, switch 11, shoot 4, blast 2 | 16 |
| BB3 | 1: lift | use 1 | 1 |
| BB4 | 5: lift 1, slide 4 | enter 2, switch 4, shoot 4 | 5 |
| BB5 | 5: door 1, lift 4 | use 3, enter 1, switch 1 | 3 |
| BB6 | 52: door 18, lift 4, slide 8, rotate 16 (two 8-sector groups cycling 765 t once switched on; their markers' angle is 0, so they turn by 0 and no wall or sprite moves), rotate-step 4, teleport 2 | use 14, enter 2, switch 44, timed 16 | 22 |
| BB7 | 6: lift 5, z-none 1 | use 3, switch 3, shoot 1 | 4 |
| BB8 | 2: lift 2 | use 2 | 0 |
| CPBB01 | 7: door 1, lift 4, slide 2 | use 1, switch 2, blast 4 | 3 |
| CPBB02 | 35: door 17, lift 1, z-none 1, slide 12, rotate 4 | use 14, switch 21, timed 6, none 1 | 14 |
| CPBB03 | 17: door 4, lift 3, floor+ceiling 4, slide 3, rotate 3 | use 10, enter 2, switch 7 | 15 |
| CPBB04 | 0 | - | 0 |

No mover needs a key or is locked. `z-none`: a z-motion sector without a
height change (a relay). Per-sector lines (travel ticks, return wait, the
heights, each trigger's wall, sprite or sector): `blood-trace --bot-movers MAP`.

## 3. B3: hazards

What hurts a moving player, and what the probe reports (`damage`, HURT, DEAD
when the damage reaches the body's health; the probe stops there):

| Hazard | Rule (file) | Probe |
|---|---|---|
| landing | damage = `mulscale30(v, v)` - 1,600 (health << 4) for the landing speed v (`MoveDude`, actormove.c): falls up to 61,788 z are free | counted |
| leaving the map | `ClipMove` loses the sector: 1,000 | counted |
| crushing | `pushmove` fails: 500 (`playerProcess`), 1,000 in path/slide/rotate sectors (`MoveDude`) | counted (a door closed on the body, floor = ceiling) |
| damage sectors | type 618 or `damageType` > 0: `scale(4, data or 1000, 120)` per tick (33 at the default) (`actTouchFloor`, actor.c) | counted; none in BB/CPBB |
| lava floors | surface lava: 16 (1 health) per tick, burn | counted; BB4 has 3 (427 of its 10,000 probes hurt, none dead) |
| drowning | 10 s of air (1,200 at 120 Hz), then 3 a tick (`actProcessSprites`, actormove.c) | not counted (probes are short); BB2 3, CPBB02 28, CPBB04 15 underwater sectors |
| burning, saws, explosions, other players | not movement | not counted |

Damage is the health it would cost after the body's damage table, before
armour.

## 4. B4: weapons in deathmatch

Measured on BB1 (`--bot-weapons`): the target 1,024 ahead, no armour; one
pull, then the target's (T) and shooter's (S) health loss over 90 ticks; then
150 ticks held (or pressed every other tick for thrown weapons): shots,
ticks between them, damage dealt (T150). Speeds from `missileInfo` (velocity
>> 12, units per tick); splash radius = `explodeInfo` radius x 16 (the
`CheckProximity` units), damage inside it `dmg + Random(dmgRng)` plus the
impulse and burning. Hitscan range from `gVectorData.maxDist` (0 = none).

| # | Weapon | Primary | Alt |
|---:|---|---|---|
| 1 | pitchfork | hitscan 4 tines (vector 0: 17, range 1,152); T 51; refire 12 t; T150 748 | same as primary |
| 2 | flare gun | projectile 768/t; T 45 (+burn); refire 15 t; T150 75 | projectile 597/t, splash 1,920 (fireball); T 58 S 59; refire 15 t |
| 3 | shotgun | hitscan 16 pellets (vector 1: 4 each, no range limit); T 64; refire 9 t (2nd barrel), 26 t reload; T150 576 | both barrels, 32 pellets; T 192; refire 26 t |
| 4 | tommy gun | hitscan (vector 5: 12); refire 2 t; T150 900 | spread burst (vector 3: 20); T 280 a pull; refire 1-2 t; T150 1,540 |
| 5 | napalm | projectile 597/t, splash 2,400; T 447 S 135; refire 15 t; T150 1,122 S150 861 | thrown napalm ball 208/t; T 77 S 20; refire 15 t |
| 6 | TNT | thrown (hold to charge; 170/t after 10 t), splash 2,400; T 337 S 124; refire 30 t | no shot under hold or every-other-tick pressing |
| 7 | spray can | flame stream (missile 304, 273/t, short-lived); T 3 at 1,024; refire 1 t | thrown lit can (hold, release); T150 444 S 196 |
| 8 | tesla | projectile 682/t; refire 2-3 t; T150 1,083 | charged ball 682/t; T 176; refire 41 t |
| 9 | life leech | projectile 682/t; T 181; refire 2-4 t | drops a leech sentry (thing 431) that fires on its own: T 517 |
| 10 | voodoo doll | no projectile (hurts the aim target); T 49; refire 14 t | all charges at once; T 197; refire 26 t |
| 11 | proximity TNT | thrown 170/t, explodes on approach, splash 2,400; refire 24 t | dropped at the feet; S 151 |
| 12 | remote TNT | thrown 170/t; explodes on the next fire (detonator) | dropped at the feet; refire 12 t |

Noise: impulses push the target out of line (BB4's pitchfork T150 was 0, its
target knocked out of tine range); splash weapons hurt the shooter at 1,024.
The game's own preference (`weaponOrder`, player.c, the choice when ammunition
runs out): shotgun, tommy gun, flare gun, tesla, life leech, voodoo, spray
can, pitchfork (napalm and the TNT family never chosen); the switch on
pickup: `gWeaponUpgrade` (weapon.c). Ammunition: 12 types, maxima `gAmmoInfo`
(player.c).

## 5. B5: respawn in BloodBath

`actGetRespawnTime`, `actCheckRespawn` (actormove.c), `Respawn` (callback.c),
`gSingleGameOptions` (levels.c). Times are 120 Hz; /4 for ticks.

| Item class | Match option | Time |
|---|---|---|
| weapon | weapons 0: never; 1 permanent: never taken (a pickup gives the weapon only to a player without it); 2 respawn, 3 respawn with markers | 1,800 (450 t, 15 s) |
| ammunition | follows the *weapons* option (respawns when it is not 0) | 1,800 |
| health, armour, power-ups, pack items | items 0: never; 1 respawn, 2 with markers | 1,800 |
| shadow cloak, guns akimbo, reflective shots | items 1, 2 | 7,200 (1,800 t, 60 s) |
| death mask | items 1, 2 | 14,400 (3,600 t, 120 s) |

A sprite's own `respawn` field overrides: 1 never, 2 always, 3 permanent.
The respawn runs in three stages (0.625, 0.25, 0.125 of the time; the marker
pictures of options 3 and 2 show the stage); the item is back after the full
time. Things (TNT barrels) never respawn. Nothing is dropped on death but
team flags. The oracle's BloodBath sessions use weapons 2, items 1.

## 6. B6: what a usercmd cannot express

Nothing a bot needs. Two semantics to know:
- a dead player respawns by pressing use (`GAME_IN_USE`) after the death
  sequence (`ProcessInput`, player.c);
- weapon 6 while a TNT weapon is up cycles TNT, proximity, remote; 11 and 12
  select those directly. Thrown weapons are charged by holding fire and
  thrown on release; the remote charge is set off by firing again.
Use reaches 1,024 along the eye's direction (`ActionScan`), so a bot aims
with `turn` and `look` (relative per tick) before pressing it.

## 7. Proposed changes to section 6

1. `game_bot_pose_t` gains `int32_t damage` (health, after the damage table,
   before armour): section 3.2's 10-health rule needs the amount. Units:
   x, y xy; z the feet in z units; `ang` 16.16 of the 2,048-unit circle.
2. `game_bot_probe`: the body is the first live player's (any slot); -1 when
   no player is alive; other players' bodies never block; movers stand still
   (`velFloor` 0). The GROUND flag is "less than 256 z above the floor".
3. `game_bot_view_t`'s arrays: `GAME_NET_PLAYERS_MAX` (8), not
   `GAME_PLAYERS_MAX` (4): online matches have 8 players.
4. Movers: kinds DOOR, LIFT, SLIDE, ROTATE, PATH, TELEPORT, OTHER (slide and
   rotate move walls, not heights: `floorz`/`ceilingz` describe z-motion
   only; `game_bot_mover_set` sets geometry, not heights). Triggers: a list
   per mover (`{kind, wall, sprite, sector}`) instead of one wall and one
   sprite, kinds USE, ENTER (with the sector), SWITCH, SHOOT, BLAST, TIMED,
   START; plus `return_ticks` (-1 never) and the travel time.
5. `game_bot_self_t` gains: `sprite` (the body, -1 none), `look` (the current
   pitch, 16.16, so a bot can aim with a relative `look`), `weapon_ready`
   (the weapon can fire this tick), `pack[5]` amounts (medkit, diving suit,
   crystal ball, beast vision, jump boots), `burning`, `air` (ticks left
   under water). Ammunition: 12 types.
6. `game_bot_weapon_t` gains `thrown` (hold to charge, release to throw),
   `detonate` (remote: fire again) and `self_splash` (the shooter is hurt in
   the radius). Items gain classes PACK and FLAG; `respawn_ticks` in 30 Hz
   ticks.

## 8. Reproducing

`make blood-bots`: on BB1-BB8 and CPBB01-CPBB04 the probe proof (10,000
probes each: `blood-trace --bot-probe MAP`), the movers (`--bot-movers MAP`),
swimming (`--bot-swim MAP`) and the rest of the interface (`--bot-api MAP`).
`--bot-weapons MAP`
prints section 4's measurements. `-v` names the table a failed probe
changed and prints the weapon table; `-vv` also traces every hurt probe
tick by tick.

## 9. The interface (phase 3; include/b64/game.h section 6)

`bot.c`: body, probe, movers, items, self, spawns; `botbrain.c`: weapons,
item worth, facts, actions, goals, scores. Both are server builds only.
`botMapStart` (called by `game_map_start` in server builds) records the
map's item spawns and each mover's start heights and state, so indexes and
`[0]` states stay those of the map start.

- **Movers.** Kinds by sector type: z-motion (600, 602) is LIFT when the
  floor moves (alone or with the ceiling by the same amount), DOOR when the
  ceiling moves (alone, or apart from the floor), OTHER when neither; slide
  614/616, rotate 615/617, path 612 and rotate-step 613 (`StepRotateBusy`
  turns it on by its step each time, never back: no two ends, moving
  ground; BB6 18, 20, 23, 25), teleport 604 (destination: the
  marker `marker0`, the feet at its sector's floor, as `OperateTeleport`).
  `trigger` is the sector's own (USE: `Wallpush` or `Push`; ENTER: `Enter`
  or `Exit`; SHOOT; TIMED: it loops; START: level start). Switches: walls
  sending on its channel (push SWITCH, vector SHOOT, touch ENTER), sprites
  (timer TIMED, wall crack BLAST, other things SHOOT, push SWITCH, vector or
  impact SHOOT, touch, proximity or pickup ENTER), and sectors whose own
  trigger sends to it (`trig_sector`, two links deep). Heights `[1]` exist
  for z-motion only (others repeat `[0]`). `travel_ticks` = busy time x 3,
  `return_ticks` = wait time x 3 when the sector goes back by itself.
  `game_bot_mover_set` (state 0 = the map start's end, 1 = the other):
  DOOR and LIFT get the two heights only. SLIDE (spec 6.2, 4cdfa70) gets
  `HDoorBusy`'s `TranslateSector` from the end it is at to the asked one
  (busy 0 or 65536 by the game's state at each end), alone: no busy
  record, `ZTranslateSector`, link message, `SetSectorState`, sound or
  event. Walls (and the shared points of the walls next to them) come from
  the base walls, so both ends are exact; the sprites it carries
  (`cstat` 8192/16384, or standing on a `Drag` floor) move with it, and
  setting it back to the start end puts each sprite the sector held at
  the first move back where it was then. No slide on these maps has a
  floor or ceiling move or a turn (marker angles equal). ROTATE the same
  way with `RDoorBusy`'s `TranslateSector`: about `marker0`, from angle 0
  to its angle (all walls for 617, the walls marked 16384/32768 for 615).
  PATH, TELEPORT and OTHER are ignored.
  `--bot-movers` sets each door, lift, slide and rotating door to 1 and
  back, then all of them to 1 and all back (neighbouring slides and the
  two leaves of a door can share wall points), and the state hash must be
  the map start's each time; one door or lift, one slide and one rotating
  door that moves something left at 1 must change it. Each slide's and
  rotating door's end 1 is checked
  against the game: a forked copy operates the sector (unlocked,
  `trTriggerSector` on or off) and ticks it to that end; the walls
  `game_bot_mover_set` moved, the sector's walls, its sprites (not
  players) and its heights must equal what the set gave. All 38 slides
  (BB1 5, BB2 4, BB4 4, BB6 8, CPBB01 2, CPBB02 12, CPBB03 3) and all 34
  rotating doors (BB1 5, BB2 6 with movers 8 and 19 = sectors 109 and 158,
  BB6 16, CPBB02 4, CPBB03 3) pass; 17 of the rotating ones move nothing
  at either end, in the game as here (BB6's 16 turn by angle 0; CPBB02
  sector 1 marks no wall and drags only what stands on it). BB4
  sector 19 (the top hall's ride) moves 8 walls and carries 1 sprite;
  BB4's 54-56 move only sprites. Leaving a slide halfway (busy 0x8000)
  fails all four BB4 game checks.
- **Swimming.** A pose in an
  underwater sector starts swimming (posture swim, sequence 9, medium
  water, or goo when the sector's ceiling link is `kMarkerLowGoo`), and
  `playerProcess`'s swim case turns JUMP into rising and CROUCH into
  sinking; crossing the surface is `CheckLink` in `MoveDude`, which the
  prediction path runs. `--bot-swim MAP` checks every underwater sector
  (30 ticks of nothing, JUMP, CROUCH from a point a third of the way up)
  and every surface (a sector whose floor links down into water). BB2: 3
  sectors, all rise and sink; both with a surface above come out under
  JUMP held within 30 ticks; both surfaces drop a standing body into the
  water within 60 ticks, idle or crouching. CPBB02: 28 sectors, all sink,
  the 10 with room above a standing body's height rise (the other 18 are
  tunnels or closed, floor = ceiling: 279, 302); all 4 with a surface come
  out within 35 ticks (277 from its second point: from its middle the body
  stops rising near z -7,500, cause not traced); 4 surfaces, all drop in.
  CPBB04: 15 sectors, all sink, 14 of 14 with room rise, all 3
  with a surface come out within 50 ticks; surfaces 91 and 223 drop in,
  89 has no standing pose (floor 17,408, ceiling 2,048: lower than a
  standing body, 17,316; a swimmer from 88 comes up into it). No
  goo on these maps. The state hash is kept on all three. Control: the
  same run with the buttons dropped fails (BB2, CPBB04: sinks 0, rises 0,
  out 0). Coming out is a leap (`zvel` -0x6aaaa when JUMP is held at the
  link); with JUMP alone the body is back in the water at 300 ticks (BB2
  79 and 80), so an edge out of the water also needs forward movement
  onto a floor (not measured).
  `PoseMedium` read the goo marker from the wrong link (`gUpperLink`, the
  floor's) until this change; no map here has goo, so no result moved.
  One gap, fixed: the pose of the first tick above a surface has its feet
  below the surface sector's floor (as `CheckLink` leaves the body), and
  `SetPose` refused it as a start. It now accepts feet below a floor that
  links down into water. `--bot-swim` probes 10 more ticks from that pose
  for every surfacing (BB2 2, CPBB02 4, CPBB04 3: all taken); with the old
  rule BB2 fails ("refused"). Diving needs no input: a body standing on
  a surface away from its edge sinks in by itself (CROUCH takes it to
  the bottom). Near the edge it stays standing. BB2 sector 6 (12,288) is
  ringed by sector 8 (8,192). Of 40 points, 34 in sector 6 and 29 in
  sector 7 sink within 60 ticks. The rest lie within 300 of a rim wall
  (sector 8 or 9) and stay at 12,288. BotEngine3 measured 8,192, the rim's floor, at
  2112,4416, 64 from the wall. The cause near the edge was not traced.
- **Items.** Ids: weapon number; ammunition type; health: the power-up
  index (8 pouch, 9 essence, 10 life seed, 11 red potion; amount = health
  given); armour 0-4 (basic, body, fire, spirit, super; amount = the three
  kinds' sum); power-up kind = the game's power-up index - 12 (cloak 1,
  death mask 2, guns akimbo 5, reflective shots 12, delirium 16, asbestos
  27; amount = ticks); inventory = pack slot (0 medkit, 1 diving suit, 2
  crystal ball, 3 beast vision, 4 jump boots); key 1-7; flag 0-3.
  `present`: the spawn's sprite is an item of its type at its place again.
  `respawn_ticks`: `actGetRespawnTime` at map start / 4.
- **Item worth** (`game_bot_item_value`, health points): the pickup rules of
  `PickupWeapon`, `PickupAmmo`, `PickupItem`: 0 when the pickup would fail
  (full, not owned, weapon option 1, delirium); a new weapon 20 + half its
  rating; ammunition by what it adds for an owned weapon (+15 when empty);
  health what it heals; armour half of what it adds; power-ups 15-120;
  medkit 40.
- **Self.** `inv` = pack slots (the buttons: 0 MEDKIT, 1 none (the game
  turns the diving suit on), 2 CRYSTALBALL, 3 BEASTVISION, 4 JUMPBOOTS);
  `powerups` bit k = power-up kind k active (`powerupCheck`); `look` =
  `q16look`; `burning`, `air` in ticks.
- **Weapons.** Section 4's measurements; `rating` = damage a second held at
  1,024 (the pitchfork lowered to 40 for its reach). SELECT arg 0 picks the
  owned loaded weapon of best rating (not underwater-banned).
- **Facts** (bits): 0 alive, 1 dead, 2 enemy known, 3 enemy visible, 4 enemy
  within 2,048, 5 enemy down (only actions set it), 6 armed (a loaded
  weapon other than the pitchfork up), 7 best weapon up, 8 good weapon
  (rating >= 100 owned and loaded), 9 ammo low (best weapon under a
  quarter), 10 health < 50, 11 hurt, 12 armour < 50, 13 powered, 14-20 a
  known present item of worth: weapon, ammo, health, armour, power-up,
  inventory, pack; 21 has a medkit, 22 under fire, 23 safe (no enemy
  visible), 24 roamed, 25 looted, 26 stocked (24-26 only actions set).
- **Goals and scores:** respawn 10,000 when dead; frag 400 (+200 visible,
  +100 near; x3/4 without a good weapon, /2 also low on health); weapon 600
  (pack 500) without a good weapon; ammo 450; heal 700 when low (800 with a
  medkit), else 100 + 3 a missing point; armour 250; power-up 250 + its
  worth; flee 650 + 2 a point of recent damage (at most 900) when low,
  seen and hit; get pack 200 + 2 x the best known pack's worth (at most
  650); inventory 200 + 4 x the best known inventory item's worth (medkit
  360, jump boots 260, the others 240); roam 100. An item goal loses its
  path ticks (at most half).
- **Actions:** respawn, select best, find enemy (GOTO_ENEMY), attack (armed),
  attack unarmed, get weapon / ammo / health / armour / power-up /
  inventory / pack (GOTO_ITEM by class; the pack's also serves the weapon,
  ammo and heal goals; get inventory serves the inventory goal and, with
  use medkit, the heal goal), use medkit (INVENTORY 0), flee, roam. Fact 25
  (looted) is the get-pack goal's and 26 (stocked) the inventory goal's,
  each set only by its action. Every goal with a score has a plan of at
  most 8 actions (`--bot-api` checks it in three situations on every map,
  and that the inventory goal is wanted with a plan at map start wherever
  an inventory item in view is worth something).
- **Packs** (`droppack.h`, when the match drops them): every live pack
  (`kItemDropPack` in the item list, `dropPackIsLive`) after the spawns, in
  item-list order, class PACK, `amount` = `dropPackValue`, never
  respawning. Its worth to a player is `dropPackValue`'s scale counted over
  only what `dropPackTake` would give him (weapons he lacks, one life leech,
  ammunition and pack slots below full): 0 when nothing fits, as the game
  then leaves it lying. `--bot-api` kills an armed player in a match with
  packs on: one more item, a PACK of worth > 0 to the other player, 0 to a
  player who has everything, known to the other's facts with a get-pack
  score and a plan; the other player walks onto it and the list drops it;
  a second pack nobody touches leaves the list 900 ticks after the death.
