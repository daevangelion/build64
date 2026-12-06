# Shadow Warrior online play: what the game side provides (S15, D26)

Status: revision 2 (SpecSwNet2, dirty side, 2026-12-06; revision 1 SpecSwNet).
Revision 2 adds co-op and 8-player measurements, the classes of every
prediction miss, the weapon layer's split and the pickup return time.
Answers S15 for Shadow Warrior, Twin Dragon and Wanton Destruction (D28) in the shape of
`blood-net.md`, `blood-bots.md` and `blood-droppack.md`, against the
QuakeWorld design `docs/design/net-qw.md` (NQ below: server authority, the
client predicts its own movement only, snapshots). Written from the game
reference (`ref/sw-game`), the player's data and new oracle measurements.
Game internals are left out: this is the contract, not the code.

Tags as in `docs/PROVENANCE.md` 6. `[oracle net/<run>]` names a run of
section 0. `[model]` marks byte counts computed by applying NQ 4.3's frame
coding (as built, NQ 14) to measured per-tick changes: a model of the coder,
not the engine's coder. Paragraphs headed "Proposal" are interface design for
the port, not statements about the original. "Tick" is a 40 Hz game tick
(`sw-sim.md` 1) unless it says engine tick.

## 0. Evidence

Oracle patch `test/oracle/patches/sw/0050-sw-oracle-net.patch` adds four job
commands (`test/oracle/sw/USAGE.txt`): `botinput` (players driven by the
game's own computer-player code), `netpredict` (the game's own movement-only
prediction run for every player twice a tick, from the state before the tick
and from the state just before that player's move, with a hash of every
simulation table, list, player and game record, sector object and the
generator before and after), `nettrace` (per tick: positions, carrier,
prediction results, the player-record words written by the move and changed
in the tick, the weapon-layer sprites, every changed sector, wall and sprite
record, removed sprites, sound requests with the players who would hear
them) and `netso` (put a player on a sector object). `test/oracle/sw/net.py`
runs and analyses them: `capture`, `carriers`, `census`. Results:
`$B64_WORK/fixtures/sw/net/<run>.json`, `carriers.json`, `census.json`.
Patch `0051-sw-oracle-net-panel.patch` makes the net trace version 2: each
player's weapon-layer sprites counted by class (the weapon's own, other
weapon-layer sprites, status area, the rest) with the number changed per tick.
`net.py` reads both versions.

With patch 0050 applied and none of its commands used, the `dmtank` and
`swbullet` traces are byte-equal to the fixtures; with `netpredict 1` and
`nettrace` on, the `dmtank` trace is still byte-equal, also with patch 0051
`[oracle]`.

| Run (file `<run>.json`) | Map | Players, mode | Ticks | Input | Trace |
|---|---|---|---:|---|---:|
| `dmtank` | `TANK.MAP` (slot 23) | 2, WangBang | 600 | the fixture's packets (`sw-oracle-fixtures.md` 2) | 2 |
| `bots4-tank` | `TANK.MAP` | 4, WangBang | 12,000 | the game's computer players, skill 3 | 2 |
| `bots4-dmwoods`, `-dmshrin`, `-rush` | slots 24-26 | 4, WangBang | 6,000 each | the same | 1 |
| `bots4-shotgun`, `-dmdrop` | slots 27, 28 (CTF) | 4, WangBang, team play | 6,000 each | the same | 1, 2 |
| `wt-bots4-wddm02`, `wt-bots4-wdctf` | Wanton `WDDM02`, `WDCTF` | 4, WangBang | 6,000 each | the same | 1 |
| `coop4-bullet`, `coop4-yamato` | slots 1, 18 | 4, co-op, skill 2 | 6,000 each | the same | 1 |
| `inp8-tank` | `TANK.MAP` | 8, WangBang | 6,000 | controller scripts (below) | 2 |
| `wt-inp8-wddm02` | Wanton `WDDM02` | 8, WangBang | 6,000 | the same | 2 |
| `carriers.json` | 25 sector objects of slots 1, 2, 5, 7, 13, 16, 18 | 1 | 400 each | none (standing) | 1 |
| `census.json` | the multiplayer maps of the three games | | | no oracle run | |

The game's own computer players crash the oracle with 8 players (a
segmentation fault in the first `bots8-tank` attempt, not investigated; the
run is no longer in `net.py`). The 8-player runs therefore use controller
scripts `net.py` makes from a fixed seed: segments of 8-47 ticks of running,
walking, standing or backing with turns and strafes, fire held on 40% of
segments, and one-tick jump, weapon key or operate presses (operate also
respawns). They are not players: they meet by chance (5 deaths in 6,000
ticks on `TANK`, 22 on `WDDM02`). Every number below is from these files,
all analysed by the final `net.py`. Reruns of `bots4-tank`, `-dmwoods`,
`-dmshrin`, `-rush`, `-shotgun`, `-dmdrop` and both `wt-bots4-*` reproduced
every field of their revision 1 files `[oracle]`.

## 1. Game modes and match options

### 1.1 Modes `[static]`

| Menu value | Name | Rule |
|---:|---|---|
| 0 | WangBang (spawn) | deathmatch; pickups come back |
| 1 | WangBang (no spawn) | deathmatch; ammunition never comes back; a player takes each weapon once per life; other pickups come back |
| 2 | Cooperative | the map's monsters at the chosen skill; weapons stay (each player takes each once per life); ammunition and items vanish when taken; keys and repair kits stay for everyone |

Team play is an option of WangBang. **CTF is not a mode:** it is WangBang
with team play on a map with flags and capture sectors (1.5). The original's
computer players were a one-machine command-line mode (section 7).

### 1.2 Menu settings and their effects `[static]`

| Setting | Values | Effect |
|---|---|---|
| Game Type | 1.1 | |
| Level | 1-28 of the edition's level table (`sw-sim.md` 4.1); slots 23-26 deathmatch maps, 27-28 CTF | the map |
| Markers | off, on (default on) | WangBang: a taken pickup leaves a coin that changes red, yellow, green as its return nears (1.3) |
| Kill Limit | infinite, 10, 20, ..., 100 | WangBang only (greyed in co-op) |
| Time Limit | infinite, 3, 5, 10, 15, 20, 30, 45, 60 minutes | WangBang only; counted in 120ths of a second, 3 per tick |
| Monsters | No Monsters, Easy, Normal, Hard, Insane! | game skill -1, 0, 1, 2, 3; a map sprite whose skill mask is above the skill is not spawned, so -1 spawns no monsters |
| Team Play | off, on | WangBang only |
| Hurt Teammate | off, on | enabled with team play, and in co-op |
| Play with Nuke | off, on (default on) | off: every nuke pickup is a missile battery pickup instead |
| Player Color | Brown, Gray, Purple, Red, Yellow, Olive, Green, Blue | per player: the body's palette is 16 + colour; with team play the colour is the team |

### 1.3 Rules behind the settings `[static]`

- **Pickup return (WangBang).** A taken weapon, ammunition or item becomes
  invisible and is not takeable for 30 s: measured 1,200 ticks exactly for
  every return in the runs (69 weapons, 34 ammunition, 25 inventory, 7
  health, 1 armour; `item_hidden_ticks`) `[oracle net/*]`. No key was seen
  hidden (every player holds every key); flags follow 1.5. In co-op no taken
  item came back (`coop4-*`: none). Pickups flagged never-respawn vanish.
  Multiplayer-only pickups (a flag in the map sprite) exist only in
  WangBang: `census.json` counts them (2 on `$TANK`, 7 on `$BULLET`).
- **Markers.** The coin starts with the item's wait less one item update,
  turns yellow under 20 s and green under 10 s (nominal), and vanishes as
  the item returns. Wanton Destruction's CTF flags never get one.
- **Keys.** In WangBang every player holds every key from the start.
- **Limits.** After any tick in WangBang: a player's kills at or above the
  limit, or the time left at or below 0, end the level. The next level is the
  current slot plus one while the slot is 22 or below; from slots 23-28 the
  same slot again. In the port this is a level stop naming the next map
  (`sw-sim.md` 4.2).
- **Frags.** A kill of another player gives the killer +1; a suicide, a death
  by the world, or (team play) a death by a team mate gives the dead player
  -1. A team is a palette (colour).
- **Death and respawn.** A dead player respawns when its packet sets the
  space-bar bit (set with operate, `sw-sim.md` 2.1). WangBang: a deathmatch
  start is drawn 0-7 with the game generator (simulation state), drawn again
  while another player stands within 1,000 units (3D, z/16) of it; a drawn
  number with no start on the map gives start 0 unchecked. Co-op: the first
  co-op start not yet used on this map, else the player's own number. Kit
  after respawn: fists, sword, 30 shurikens, health 100, no armour, no
  inventory.
- **Dropped weapon.** A dying player drops the pickup of its current weapon
  with probability 201/1024 (the game generator), for the uzi, riot gun,
  shurikens (9 or more), sticky bombs (5 or more), missile launcher and
  grenade launcher and the rest of the dying weapon's list. This is the
  original's only death drop.
- **Starts.** Deathmatch starts are markers with match 0-7; co-op starts the
  same with their own marker kind; a map without start 0 gets one at the
  map's player start. `census.json` counts them per map (8 on every stock
  multiplayer map except Twin Dragon's `$WHIRL`, 5).

### 1.4 Players

The game's rule is 8 players (start points 0-7, the generator's draw of 8).
The port cut its per-player tables to `GAME_PLAYERS_MAX` (4, `game/sw`
`PORT.md` 4); online play needs `GAME_NET_PLAYERS_MAX` (8) in the server and
thin builds, as Blood (`blood-net.md` 5).

### 1.5 Teams and CTF `[data]` `[static]`

- CTF maps: Shadow Warrior `SHOTGUN.MAP` (2 flags, 2 capture sectors) and
  `$DMDROP.MAP` (2 flags, 1 capture sector); Wanton Destruction `WDCTF.MAP`
  (= its `SHOTGUN.MAP`, 2 flags, 2 capture sectors) `[data census]`.
- Flags and capture sectors use palettes 19 and 23: colours 3 (Red) and 7
  (Blue). CTF therefore needs every player coloured Red or Blue.
- A player cannot take a flag of its own palette. A carried flag follows its
  carrier; the carrier scores by entering a capture sector of its own
  palette with the enemy flag. The score is shown by score sprites (tiles
  1900-1999 of the team's palette, whose tile number counts up): **the score
  is world state**, networked as sprite changes, not a record.
- Shadow Warrior's flags explode 30 s after being taken (beeps at 30, 20, 10,
  5, 4, 3, 2 s), then return as a pickup; Wanton's (marker kind 1003) return
  home when the carrier dies or scores.

### 1.6 Proposal: match record

The port maps `game_match_t` as `game/sw` `PORT.md` 3.14 does (BLOODBATH or
TEAMS = WangBang, TEAMS = team play, COOP = co-op, weapons 0 = no spawn,
markers from weapons 3 or items 2, friendly_fire = Hurt Teammate,
frag_limit = Kill Limit, skill and monsters to the game skill,
time_limit_ticks at 30 Hz times 4 = 120ths). Two settings have no field:

- **Nuke:** a new `game_match_t` field (proposal: `uint32_t game_flags`,
  bit 0 = Shadow Warrior's nuke allowed; Blood ignores it), set by the
  front end and `b64-server --sw-nuke 0|1`, default on.
- **Colour per player:** NQ's reliable-up block already carries a team; the
  server passes it to the game with the slot (proposal: `game_net_player_slot`
  gains `int32_t team`, 0-7 = colour; Blood maps it to its team). Local
  split-screen takes the colour from the player menu per pad.

## 2. Prediction (NQ G1)

### 2.1 What the game already has `[static]`

The original predicts the local player's movement only, behind a global
prediction flag tested in about 80 places. It runs the movement step on a
copy of the player record and of the body's game record; it clears the fire,
operate, inventory, holster, auto-aim, centre-view, weapon and hot-key bits
of the packet first, makes the body non-blocking for the step, and puts the
generator back afterwards. Under the flag the movement code makes no sound,
spawns nothing (spawning asserts against it), operates no switch or trigger,
takes no warp (teleporter sectors, warp floors and ceilings between stacked
levels), does not drive a sector object (vehicles and turrets are not
predicted), neither finds nor climbs a ladder (the ladder test answers no and
the climbing step returns at once), skips the dive and surface transitions
and the death sequences, and the weapon layer does not run.

### 2.2 Measured

Exact = the server's x, y, z, angle and pitch (the original's own test).
"From tick start" is the online case at zero latency (the client has the
state after tick T and predicts T+1); "from move start" runs the prediction
on the server's own state just before that player's move.

| Run | Player ticks | Exact from tick start, alive, per player | Exact from move start, all ticks | Prediction changed the game state |
|---|---:|---|---|---:|
| `dmtank` | 1,200 | p0 417 of 418, p1 599 of 600 | equal to tick start | 0 |
| `bots4-tank` | 48,000 | 99.7-100% | equal to tick start | 0 |
| `bots4-dmshrin` | 24,000 | 99.78-99.93% | 0.1 points above tick start | 0 |
| `bots4-dmdrop` | 24,000 | 100% | 100% | 0 |
| `bots4-shotgun` | 24,000 | 99.95-100%; player 1 1.83% (sine-wave floor, below) | 98.4-100%; player 1 100% | 0 |
| `coop4-bullet` | 24,000 | 97.8-99.7% | 96.6-100% | 0 |
| `coop4-yamato` | 24,000 | 87.4-98.3% | 74.2-84.5% (21-31% of ticks dead) | 0 |
| `inp8-tank` | 48,000 | 99.25-100% | 98.7-100% | 0 |
| `wt-inp8-wddm02` | 48,000 | 93.3-99.8% | 90.1-99.5% | 0 |
| carriers (1 player) | 10,000 | 6,791 | 8,899 (every miss a dead player) | 0 |

`[oracle net/<run>, carriers]`. The prediction never drew the game generator
and never changed the game state, with up to 8 players. Every miss is
classified by `net.py` (`prediction.miss_causes`, `world_moved`,
`move_differs` in the run files):

- **Dead** (the dead player's camera and fall: not predicted), **health
  changed in the tick** (damage, pushes), **respawns and teleports** (jumps
  over 1,024 units: snap), **riding** a sector object (2.3) and **driving**
  one (the scripts of `wt-inp8-wddm02` worked a vehicle's controls on 573
  ticks; the original's bots on `WDDM02` on 2,916 and in `coop4-yamato` on
  638): not predicted (2.1).
- **The input differs from the prediction's** (exact from neither start):
  both `dmtank` misses are tick 296, whose packets set centre view (bit 8),
  one of the bits the original's prediction clears (2.1): pitch off by 72.
  All 26 in `inp8-tank` are one ladder climb by player 4 (ticks 5608-5633):
  the prediction neither mounts nor climbs (2.1), so it misses the turn to
  the ladder (231 angle units) and then the climb (z up to 3,376).
  All 20 in `coop4-yamato` are warps between stacked levels (its two warp
  floor and ceiling pairs, `census.json`): the prediction takes no warp
  (2.1), so it is off by the warp's height (z 21,296-22,805) for that tick.
- **The world moved before the player's move** (exact from the move's start
  only): (a) another player within 2,500 units that moves earlier in the
  tick (players move in number order; their bodies block **[INFERENCE from
  the distance]**): every such miss of the deathmatch runs (`bots4-dmshrin`
  4, `-dmwoods` 4, `-rush` 16, `-shotgun` 2, `wt-bots4-wdctf` 4, `-wddm02`
  10, `inp8-tank` 36, `wt-inp8-wddm02` 68), 502 of `coop4-bullet`'s 522 and
  150 of `coop4-yamato`'s 154; (b) a monster or missile moving within 1,200
  units (co-op): 18 in `coop4-bullet`, 4 in `coop4-yamato`; (c) a moving
  floor: all 5,890 of `bots4-shotgun` player 1 (below). 2 in `coop4-bullet`
  (z only) are not identified.

**`bots4-shotgun` player 1 is a sine-wave floor.** The player never died
and spent all 6,000 ticks in sector 70 of `SHOTGUN.MAP`, the sea by the
beach: a water sector the player sinks into, and the first sector of a
sine-wave floor (sector lotag 400; the wave runs over the sectors tagged
400, 401, ... and moves their floor heights every tick) `[data]` `[static]`.
The game moves those floors in its sector step, before the players move
`[static]`; the floor of sector 70 changed on all 6,000 ticks. From the
move's start the prediction was exact on every tick; from the tick's start
it missed on 5,890, by z only (median 25, at most 36 z units; the standing
eye height is 14,848) `[oracle net/bots4-shotgun]`. It is not a current:
the player's own move applies a current, so the prediction covers it
`[static]` (`$RUSH`, 72 current markers, 97.5-99.0% exact; `SHOTGUN.MAP`
has none). It is not a conveyor or a sector object (`SHOTGUN.MAP` has no
sector object). `census.json` now counts `sine_wave_sectors` (sector lotag
400-459): `SHOTGUN.MAP` 2, `$DMDROP` 1, the single-player `$TANK` 1;
Wanton's `TANK.MAP` and `WDDM01` 6 each; up to 7 on the levels a co-op
match plays (`$AUTO`) `[data census]`.

Rules:

- The client predicts only while `game_net_player_alive` is 1 and takes the
  server's state otherwise, as Blood.
- Proposal: the port's prediction keeps two things the original's drops:
  centre view (the pitch is the player's own) and ladders (the ladder test
  and the climb run in the prediction; the move record carries the ladder
  state, 3.1). Both are movement of the player alone.
- Warps and teleports stay unpredicted, as in the original: the client is
  off for the one tick it takes the server's state (a snap).
- Moving floors (sine-wave floors, lifts, doors) are predicted on the floor
  heights the client holds: the miss is the floor's own change in the tick
  and the server corrects it (z only, at most 36 units measured on a
  sine-wave floor). Other players, monsters and missiles are where the last
  frame put them: their misses are corrected the same way.

### 2.3 Riding sector objects (carrier state)

Sector objects (vehicles, boats, trains, turning platforms, the whirlpool) move
before the players in a tick and carry the players standing on them.
Measured with a standing player on each of 25 sector objects of seven maps
`[oracle carriers]`: 2,277 ridden ticks, 1,676 with the carrier moving;
from the tick's start 198 exact (all on a carrier that did not move); from
the move's start every alive tick exact. The misses:

| Miss (prediction minus server) | Ticks |
|---|---:|
| exactly minus the carrier's move in x, y and z that tick | 938 |
| exactly minus its x, y move, z differs (the player is put on the carrier's new floor) | 307 |
| within 16 units of minus its x, y move (the carrier's 4-unit rounding of the player's move) | 287 |
| angle only (a spinning carrier turns the player) | 396 |
| while the carrier turned | 142 |
| boarding, other | 9 |

Largest carrier move: 24 units a tick. So:

- **v1:** the client predicts on the carrier as on still ground; the server
  corrects each tick (the client lags the carrier by its lead).
- **v2 (carrier extrapolation, NQ 10.4 N2):** before its movement step the
  client moves itself by the carrier's last per-tick change: x, y, z of the
  carrier's middle point, and a turn of the carrier's angle about that point,
  applied also to the player's angle unless the carrier is marked not to
  turn its riders. The move record therefore carries a **carrier block**:
  the carrier number (-1 none), its middle point x, y, z and angle now and
  their change in the last tick, and the player's riding state (riding flag,
  the revolve origin x, y, angle and delta angle the carrier code keeps).
  10 words. No other record is needed: the carrier's sectors, walls and
  sprites arrive as table changes.

The carrier block covers sector objects only. A sine-wave floor (2.2) moves
no player in x or y and has no middle point: it is not a carrier and gets
no block. Its miss is left to the server's correction (v1 above), and a
client that wants it smaller may move the floor heights of the sectors it
stands on by their last change before predicting; those heights arrive as
sector changes every tick.

### 2.4 Reach (NQ G2)

Alive player moves per tick without jumps over 1,024 `[oracle net/bots4-*]`:
p50 36, p95 65-129, p99 98-214 units; the largest 440-767 (explosion pushes,
falls). The 8-player scripts, which run most of the time: p50 110-117, p95
209, p99 238, largest 830-926 `[oracle net/inp8-tank, net/wt-inp8-wddm02]`.
The computer players in co-op: p50 111, p95 314, p99 578, largest 881
`[oracle net/coop4-bullet]` (98% of the steps over 300 units with no health
change; not classified further). The player's collision radius and floor and
ceiling distances are the movement's own (step height 30 z steps, standing
height 58, crouch 36 `[static]`). At 40 Hz the lead in ticks is 4/3 of Blood's for the same
time, and a tick is shorter: NQ's R_p = 2,048 covers 7 ticks at 250 units a
tick plus 208 (175 ms) **[INFERENCE from the running p99 above]**; the co-op
computer players' p99 (578) would cover 3. Warps, teleporters
and stacked levels move a player anywhere: NQ 5 step 5's link rule applies to
the warp floors and ceilings (`n64-map.md` 3) and to teleporter sectors'
destinations.

## 3. Snapshot contents

### 3.1 Move record (prediction's state)

The words of the player record the movement wrote, union over the runs
`[oracle net/*: move_record_words]`: 24-32 words of the player record plus
4 of the body's game record per run (32 player words in `coop4-yamato`),
in these groups: position, previous position, velocity and its last value, friction, slide vector, angle,
pitch, pitch base and offset, jump speed and count, vertical speed, floor and
ceiling heights and distances found, the floor and ceiling sector and sprite
found, flags, movement mode (an enum the game maps from its step function),
last sector, bob height and counter, jump duration, the "hit by" sprite.
Plus the carrier block (2.3) and the ladder state (ladder sector, angle and
point, which the climbing step reads). Proposal: **move record 64 words
(256 B)**, `move_bytes` 256. Changed per tick: mean 7.4-15.3, p95 13-20,
max 17-28 words (the most in co-op) `[oracle]`.

### 3.2 HUD record

Status bar and effects the client never predicts: health, maximum health,
armour, weapons held, current weapon and its type and first type, every
ammunition count, inventory number, per item amount, percent, active and
timer, keys, kills, killer, dive (air) timers, palette fade amount, colour
and night vision, the weapon modes (rocket type, heat, nuke state, uzi,
riot-gun, rail, kung-fu modes), the Accursed Heads count, the time limit
left. Measured 15-49 changing words per run (49 in `inp8-tank`); changed
per tick mean 0.0-0.45, max 6-18 `[oracle]`. Proposal: 64 words.

**The weapon layer.** Shadow Warrior's weapon in hand is a list of panel
sprites (weapon, second uzi, clip, shells, flames, the heart's fire, the
inventory and mini-bar pieces), run by the simulation (it fires the weapon
and draws the game generator). Measured by class (patch 0051) `[oracle
net/dmtank, net/bots4-tank, net/bots4-dmdrop, net/inp8-tank,
net/wt-inp8-wddm02]`:

| Class | Per player | Changed or added per player tick |
|---|---|---|
| the weapon's own (current or held weapon, its sibling: the second uzi; the fist) | mean 1.0-1.3, max 3 | mean 0.71-0.90, max 2-3 |
| other weapon-layer sprites (shells, clips, flames, blood) | mean 0-0.8, max 3 | mean 0-0.71, max 3 |
| status area (status bar, digits, inventory, mini bar) | only the player whose screen the game draws: mean 78-93, max 78-108; every other player 0 | mean 0.0-0.03, max 2-16 |
| other | 0 | 0 |

So the large counts of revision 1 (up to 104, the probe's cap is 512, not
64) are the status bar the original builds as panel sprites for its own
screen's player only; the other players never have one. The status area is
the client's own drawing of the HUD record and is never sent.

Proposal: the HUD record carries the weapon's own panel sprites (up to 4,
3 measured: state number in the game's panel state table, x, y, flags,
shade, palette, overlay states) and the client spawns the other
weapon-layer sprites (shells, clips, flames, blood) itself from the HUD
state and the fire events, as Blood's v2 weapon prediction plans. Total
proposal: `hud_bytes` 512.

### 3.3 Global record

Kills per player (8), the kill matrix the frag screen shows (8 x 8),
colours (8), the time limit left: about 45 words; proposal `global_bytes`
224. CTF scores are world sprites (1.5).

### 3.4 Extras and tags

- **Sprite extras** `[static]`: the view reads per sprite its actor kind,
  the rotation set and frame (5 rotations; the drawn tile depends on the
  view's angle), the default palette, a flash amount it decays itself, the
  shadow floor height and flag, motion-blur count and distance, the water
  depth it sinks to. Proposal: 8 B (the limit of `sprite_extra`): state
  number 2 B, rotation count and flags 1 B, palette 1 B, flash 1 B, shadow
  floor offset 2 B, blur 1 B. The game's own skip-2 and skip-4 position
  interpolation is replaced by the engine's (NQ 7).
- **Sector extras**: the game's per-sector record that movement reads
  (current speed and angle, depth, damage, the dive pairing number, flags):
  12 B. It never changed in the runs (`sector_records_changed_ticks` 0).
- **Tags:** sector `lotag` and `hitag` change in play (1 each on `$DMDROP`
  `[oracle net/bots4-dmdrop]`): `tags` bit 0 = 1. Walls: none seen.
- **Changing table fields** `[oracle]`: wall `x`, `y` (sliding and turning
  sectors, sector objects), sector `floorz`, `ceilingz`, and the lighting:
  sector `floorshade`, wall `shade` (up to 24,880 wall shade writes in 6,000
  ticks on `$DMSHRIN`).
- **excl_sprite candidates:** `xvel`, `yvel`, `zvel` cost 4-11% of the sprite
  bytes; the game side confirms the view never reads them before they are
  excluded.
- `client_sprites`: 0.

### 3.5 Bytes per frame per client `[model]`

Visible set: sectors whose box comes within 22,000 of the player, with their
sprites; geometry to all; zero loss; the records of 3.1-3.3 as measured;
panel changes at 10 B; sound events at 70 bits.

| Run | 40 Hz: mean, p95, p99, max (B) | 40 Hz frames over 1,200 | 20 Hz: mean, p95, p99, max | 20 Hz frames over 1,200 |
|---|---|---:|---|---:|
| `dmtank` | 127, 341, 1,545, 2,094 | 19 of 1,200 | 189, 840, 1,931, 2,566 | 21 of 600 |
| `bots4-tank` | 86, 116, 184, 623 | 0 of 48,000 | 108, 137, 252, 760 | 0 |
| `bots4-dmwoods` | 137, 190, 218, 572 | 0 of 24,000 | 174, 245, 286, 657 | 0 |
| `bots4-dmshrin` | 166, 249, 372, 685 | 0 of 24,000 | 219, 350, 524, 998 | 0 |
| `bots4-rush` | 145, 376, 629, 4,190 | 61 of 24,000 | 212, 563, 912, 4,267 | 76 of 12,000 |
| `bots4-shotgun` | 105, 141, 254, 2,111 | 3 of 24,000 | 127, 180, 373, 2,230 | 3 of 12,000 |
| `bots4-dmdrop` | 110, 158, 183, 247 | 0 of 24,000 | 146, 203, 230, 340 | 0 |
| `wt-bots4-wddm02` (12 sector objects) | 313, 833, 1,205, 3,735 | 243 of 24,000 | 493, 1,193, 1,635, 4,009 | 587 of 12,000 |
| `wt-bots4-wdctf` (12 sector objects) | 511, 1,376, 2,036, 3,724 | 1,975 of 24,000 | 940, 2,183, 2,812, 4,962 | 3,557 of 12,000 |
| `inp8-tank` (8 players) | 174, 259, 338, 2,266 | 23 of 48,000 | 221, 338, 448, 2,285 | 23 of 24,000 |
| `wt-inp8-wddm02` (8 players) | 285, 660, 1,035, 2,469 | 342 of 48,000 | 421, 994, 1,483, 2,579 | 698 of 24,000 |
| `coop4-bullet` (co-op) | 360, 653, 871, 3,347 | 65 of 24,000 | 552, 957, 1,300, 3,633 | 152 of 12,000 |
| `coop4-yamato` (co-op) | 1,088, 2,424, 3,015, 5,301 | 9,512 of 24,000 | 1,823, 3,185, 3,876, 6,026 | 9,679 of 12,000 |

`[oracle net/<run>]`. On Wanton's maps with 12 moving sector objects the
objects' walls and sprites dominate: mean frames 2-4 times the Shadow Warrior
maps', and the 1,200 B frame is often full at 20 Hz (deferral, NQ 4.4, works
for seconds at a time there). In the same runs the bots died 48-105 times in
6,000 ticks (mostly to the world: frags -21 to -24 on `WDCTF`) and alive or
dead the prediction was exact on 63-73% of ticks; side effects still 0.
Share of a 40 Hz frame on the Shadow Warrior maps: header 15 B, records 39-42 B,
sprites 13-76 B, panel 7-9 B, walls 0-14 B, events about 1 B. The worst
frames (`dmtank` gibs at close range, `$RUSH` explosions) are places of new
sprites: NQ 4.4's deferral of low-priority items applies unchanged.

**8 players** cost a frame about the same as 4: `inp8-tank` mean 174 B at
40 Hz (records 49 B, sprites 91 B, panel 17 B), 23 frames over 1,200 in
48,000; on `WDDM02` 285 B, as the 4-bot run (313 B). A frame is per client,
so the server's downlink grows with the clients, not the frame.

**Co-op is the heavy case.** A co-op level carries its monsters (live
sprites, mean: `$BULLET` 868, `$YAMATO` 1,958, against 214-432 in
deathmatch) and its lighting. `coop4-bullet` fits (mean 360 B at 40 Hz,
0.3% of frames over 1,200; sprites 146 B, walls 61 B, sectors 46 B a
frame). `coop4-yamato` does not: mean 1,088 B at 40 Hz and 1,823 B at 20 Hz,
40% and 81% of frames over 1,200; sprites 553 B and walls 403 B of a 40 Hz
frame. The walls are almost all shade: 3,822,760 wall shade writes in
6,000 ticks (637 a tick) against 125,000 wall moves; sector floor and
ceiling shades another 1,052,243 `[oracle net/coop4-yamato]`. They are the
light sprites' work **[INFERENCE: the light step is the game's only
per-tick writer of wall shade `[static]`]**: a light sets its sector's floor
and ceiling shade and every wall shade of its sector (each part can be switched off per
light) to the light's own shade plus the surface's base shade kept from the
map, and diffuse lights follow a master light at an offset; flickering
lights draw the game generator every tick `[static]`. The same frames
without any sector or wall shade (the
`_noshade` variants): `coop4-yamato` 788 B at 40 Hz with 16% of frames over
1,200 (walls 127 B), 1,312 B at 20 Hz with 48% over; `coop4-bullet` 345 B
at 40 Hz (521 at 20 Hz); `bots4-rush` 125 B (from 145) `[model]`. The
sprites (553 B a frame on `$YAMATO`) stay the bulk.
Proposal (Main's call): the client applies the light
sprites to their sectors and walls itself, from the light sprites' shades
in the frame and the base shades it keeps from the map,
and the server sends no shade the client's step makes; the few other shade
writes (copied sectors, a sector object's floor, moving walls `[static]`)
are sent as now. The game side has to confirm the client can run that step
without simulation state. Even with it, co-op on `$YAMATO`-like levels needs
40 Hz frames and NQ 4.4's deferral often (16% of frames), or a PC client.

## 4. Events

- **Sounds are requests, not voices.** Shadow Warrior's sound layer computes
  each voice's level, pan and doppler from the listener (`sw-audio.md` 3),
  so the server, which has no listener, cannot make NQ 4.6's engine SND
  events. The event is the simulation's **request**: sound entry (10 bits),
  flags (follow, no pan, doppler, ambient, intermittent, first pass), the
  source as a sprite (follow) or a quantised point, and the player for a
  player voice. Each client's sound layer plays it with its own listener.
  Needs the "game events" service NQ 4.6 left out: proposal `eng_net_event`
  (reliable or transient) on the server, `game_net_event` on the client.
- **Rates** `[oracle]`: 0.02-0.29 requests per tick per match (TANK 4 bots:
  281 in 12,000 ticks; `$DMDROP` 1,747 in 6,000), at most 9 in one tick
  (`dmtank`); about half are player voices. 8 players: 0.51-0.57 a tick, at
  most 12-13 (`inp8-*`); co-op: `$BULLET` 0.44, at most 11, `$YAMATO` 1.14,
  at most 34 (16% player voices). Transient delivery: NQ's 4-tick
  age becomes 5 ticks (125 ms) at 40 Hz.
- **Requests for one player.** About 70 places in the simulation make a
  sound or message only for the local player (pickups, voices, keys, secret
  areas, the frag line). On the server they must run for every player and be
  sent to that player only (`eng_net_origin(player, ENG_NET_ONLY)` or the
  event's player field). One place uses the local player as the activator of
  a switch (the pachinko machine's win): the server uses the playing player.
- **Own movement sounds** (jump, landing, water) are made by prediction on a
  usercmd's first prediction only, wrapped `eng_net_origin(player, 0)` on the
  server (Blood's rule). The original drops every request made under the
  prediction flag; the port moves those sites to the first prediction.
- **Stops:** the sound layer stops a sprite's loops when the sprite goes;
  the simulation's own stops (fall scream on landing, voice on leaving
  water, voice at death) are events to that player.
- **Messages:** pickup, key and secret lines are per player
  (`eng_msg_to`); obituaries to all (`eng_msg`).
- Palette flashes are in the HUD record; earthquakes are sprites near the
  player.

## 5. Taunts (`sw-audio.md` 5)

- A taunt is a session message, never simulation input. The client sends
  TAUNT(n), n 1-10, in its reliable-up block; the server checks the rate (one
  per 17 ticks of that client, the original's 17 input polls) and the
  parental lock, and sends TAUNT(player, n) reliably to every other client;
  the sender plays it at once. Each client plays RTS entry n as a listener
  sound, priority 255. 2 B up, 3 B down.
- Bots send none.
- Proposal (pad, needs a play check): with R held, B steps through the ten
  taunt names on the message line; releasing R sends the one shown. R + B
  is free in `sw-sim.md` 2.4.

## 6. The 40 Hz tick against the link

- **Server** runs 40 ticks per second; usercmd ticks are game ticks.
- **Usercmds:** one per game tick (40 per second). The cart sends one CMD
  per engine tick (30 Hz), carrying the 1 or 2 new usercmds (1, 1, 2). To keep
  NQ 3.3's "three lost CMDs lose nothing", a CMD repeats the last 6 usercmds
  (16 while the client sees loss); the count field already allows 16. About
  45-60 B a CMD, 2.2-2.6 KB/s up with UDP.
- **Usercmd fields:** `buttons` must widen from 23 to 28 bits
  (`GAME_IN_AIMUP` ... `GAME_IN_WEAPONMODE`, `sw-sim.md` 2.2) and `item`
  (3 bits) is added: protocol version 3. `packet_bytes` and `packet` are
  never sent. `turn` per tick becomes the packet's turn per tick.
- **Times in ticks** scale by 4/3: usercmds accepted up to 21 ticks ahead,
  slack in ticks, transient events 5 ticks old.
- **Frames:** the cart's measured apply cost is 2.3-3.0 ms a frame (NQ 14,
  Blood). One frame per server tick is 40 a second (1 or 2 per engine tick);
  every second tick is 20. Measured `[model]`: 40 Hz mean 86-166 B, 20 Hz
  mean 108-219 B a frame (3.5), so 20 Hz costs 26-48% more bytes a frame
  but halves frames and decode. Downlink with UDP and IP: 40 Hz 4.6-7.8 KB/s,
  20 Hz 2.7-4.9 KB/s a client, both far inside the SC64 hop (17-30 USB
  frames a second of up to 4,080 B, `docs/design/net.md` 3.6) and NQ's
  1,200 B frame. With 8 players a client gets 8.1 KB/s at 40 Hz and 5.0 at
  20 Hz on `TANK`, 12.5 and 9.0 on `WDDM02`; the server sends 8 times that.
  Co-op `$BULLET`: 15.5 and 11.6 KB/s. Co-op `$YAMATO` would need 44.6 and
  37.0 KB/s: at 40 Hz 93% of what full 1,200 B frames carry (48 KB/s), at
  20 Hz 1.5 times it (24 KB/s); 3.5's lighting proposal or deferral `[model]`.
- **Proposal:** the cart asks for one frame every second tick (20 Hz) and
  interpolates; the PC client takes 40 Hz. Exception: on maps with many
  moving sector objects (Wanton `WDDM02`, `WDCTF`) 20 Hz frames overflow
  1,200 B on 5-30% of frames (3.5) `[model]`, so there the cart takes 40 Hz
  (smaller frames, same bytes a second) or the engine codes a sector
  object's walls as one move (Main's call). Prediction runs per usercmd (1 or
  2 per engine tick); replays at 40 Hz are up to 4/3 as many as Blood's for
  the same round trip.

## 7. Bots

### 7.1 The original's computer players `[static]` `[oracle]`

The original has a local bot mode (command line, one machine; not in the
menus or network play). Its input code runs every fourth tick and leaves the
packet queue slot untouched on the other three, so a bot replays the packet
its slot held 256 ticks earlier; it sets the player's angle directly instead
of through the packet; it uses the C library generator; it finds a target by
line of sight and chases through a breadth-first search over sectors toward
the target's sector; its fire rate and aim error follow the **game skill**,
which is -1 with No Monsters, where it never fires. Measured at skill 3:
`bots4-tank` 3 frags in 12,000 ticks (5 minutes); `bots4-dmdrop` no frag and
109 of 116 five-second windows with under 64 units of movement (stuck);
`bots4-dmshrin` 13 frags, 43 of 96 windows stuck.
In co-op at skill 3 they kill monsters (`coop4-bullet` 7 kills, never
stuck; `coop4-yamato` 3 kills, 41 deaths). With 8 of them the oracle
crashed (0).

**Decision proposal: do not port them.** Use Blood's server-bot design
(`blood-bots.md`: engine bot layer already merged, `engine/bot`) with Shadow
Warrior's game hooks. Nothing a bot does needs more than a usercmd.

### 7.2 Facts the clean side needs (`blood-bots.md` 6 for Shadow Warrior)

- **Body** `[static]`: standing height 58 z steps, crouch 36, swim 26, step 30;
  the game fills `game_bot_body` from its constants; run speed and jump
  heights from probes.
- **Probe:** the measured prediction (2.2) is the move hook's basis: the
  movement under the prediction flag already changes nothing (0 state
  changes in about 150,000 predictions). The probe must also pass warps and
  teleporters (the prediction skips them) and report crushing, falls and
  damage sectors.
- **Movers** `[data census]`: lifts and doors (one marker kind), turning and
  sliding sectors, spikes, sector objects (vehicles and rides: the bot rides,
  never drives), teleporters, warp floors and ceilings, locked doors, damage
  sectors, currents, climbable walls (ladder markers). Counts per map in
  `census.json`; for example `TANK.MAP` 4 lifts or doors, 2 sliders, 1 sector
  object, 3 ladders; Wanton `WDDM02` 12 sector objects; `$DMSHRIN` 11 lifts or
  doors.
- **Items** `[data census]` classes: weapon (uzi, riot gun, missile launcher,
  grenade launcher, sticky bombs, rail gun, guardian head, ripper heart),
  ammunition (shurikens and each weapon's), health (small medkit, fortune
  cookie), armour, inventory (portable medkit, smoke bomb, night vision, gas
  bomb, flash bomb, caltrops, repair kit, environment suit, nuke, heat card),
  key, flag. Respawn: 1.3. The AI hint markers of the maps (quick jump,
  scan, duck, operate: 13 on `$TANK`) may seed graph nodes.
- **Weapons** `[static]`: keys 1-10 = fists/sword, shurikens, riot gun, uzi,
  missiles (nuke mode), grenades, sticky bombs, rail gun, guardian head
  (three fire modes), ripper heart; a weapon's mode is changed by selecting
  it again (`GAME_IN_WEAPONMODE`). Damage per shot and maximum ammunition are
  in the game's damage table (riot gun 4 per pellet up to 52 shells, uzi 5-7
  up to 200, missiles 15-30 up to 50, rail 40-60 up to 20, heart 75-100 up
  to 5).
- **Spawns:** deathmatch starts 0-7 and co-op starts (1.3).
- **Respawn:** operate (the space-bar bit) while dead.
- **CTF goals:** take the enemy flag, carry it to the own capture sector,
  return own flag (Wanton: kill its carrier). Later than deathmatch, as
  Blood's co-op.

## 8. Drop packs and custom maps

- **Drop packs** (`blood-droppack.md`): the rule carries over unchanged as a
  match option, off by default. With it on, the original's 20% weapon drop
  (1.3) is replaced by the pack. Shadow Warrior's pack holds weapons,
  ammunition and inventory with its amounts and percents; never armour,
  keys, active night vision or the nuke's armed state. Picture: the pickup
  tile of the dead player's weapon, else of its best weapon.
- **Custom maps** (`net-custommaps.md`): sections 1-5 carry over (map file,
  art, download, cache, cook, slot, hostile-input rules). Shadow Warrior's
  answers to section 6 differ and are the game side's C1: map version 7 only;
  the game generator restarts at 17 after every map start, so no map CRC
  seeds it; an unknown map plays as a user map (the original's own path)
  with the file name as title and no music; deathmatch and co-op starts as
  1.3; the reader's bounds for Shadow Warrior's marker kinds (sector object
  bounds, track sprites, warp and teleporter pairs) are to be listed by the
  game side.

## 9. Layout summary (proposal)

| Field | Shadow Warrior |
|---|---|
| `move_bytes`, `hud_bytes`, `global_bytes` | 256, 512, 224 |
| `sprite_extra`, `sector_extra`, `wall_extra` | 8, 12, 0 |
| `tags` | 1 (sector tags change in play) |
| `excl_sprite` | none until the game side confirms 3.4 |
| `client_sprites` | 0 |
| `oneshot_buttons` | the 2.1 press bits: use, jump, weapon mode, items, holster, 180 turn, locks, centring |
| `strip_buttons` | none (pause is the engine's menu) |
| frame rate | cart every second tick, PC every tick (6) |

## 10. Not settled

- The bytes of 3.5 are a model; the engine's coder on the server gives the
  real figures once `game/sw` has its `game_net_*`.
- Carrier v2 (2.3) is designed from the measurement, not built.
- Why the original's computer players crash the oracle with 8 players, and
  what moves the co-op computer players over 300 units a tick (2.4), were
  not investigated; neither is needed by the port (11: the original's bots
  are not ported).
- Co-op on `$YAMATO`-like levels overflows the 1,200 B frame (3.5): the
  client-side lighting proposal is Main's call and needs the game side's
  confirmation.

Settled in revision 2: item invisible times (1,200 ticks for every class,
1.3), the weapon layer's split (3.2), auto-aim (Main, 11), co-op and
8-player traffic (3.5, 6) and every prediction miss but 2 (2.2).

## 11. Main's rulings (2026-12-06)

- **Bots (7.1):** the original's computer players are not ported. Shadow
  Warrior uses Blood's server-bot design (`blood-bots.md`, `engine/bot`) with
  the game hooks of 7.2.
- **Frame rate (6):** the cart takes one frame every second tick (20 Hz) and
  interpolates; the PC client takes 40 Hz. On maps where 20 Hz frames
  overflow 1,200 B (Wanton `WDDM02`, `WDCTF`, and any map the server measures
  over the limit), the cart takes 40 Hz. Sector-object walls are not coded as
  one move.
- **Auto-aim (10):** each online player chooses its own; the server applies
  every client's setting to that client's player.
- **Usercmd protocol version 3 (6):** accepted as written (28 button bits,
  `item` 3 bits, 6 repeated usercmds per CMD, 16 under loss).
- **Still to measure (SpecSwNet2):** co-op traffic (`coop4-bullet`,
  `coop4-yamato`), 8 players with packet input (the original's own bots crash
  the oracle at 8 players), the `bots4-shotgun` prediction finding (player 1
  predicted exactly from the tick's start on 1.83% of ticks), and the
  `dmtank` result file.
  Measured in revision 2: 3.5 and 6 (traffic), 2.2 (prediction, the
  sine-wave floor), 0 (the files). New for Main: co-op on `$YAMATO`
  overflows the 1,200 B frame (3.5, lighting proposal).
- **Client-side lighting (3.5), revision 2:** accepted. The client applies
  the light sprites to their sectors and walls from the light sprites'
  shades carried in the frame and the base shades it keeps from the map;
  the server stops sending the shades that step makes and keeps sending the
  other shade writes. The client's step is display only and uses no game
  generator. Condition: the game side confirms, before building it, that the
  step needs no simulation state beyond the light sprites in the frame; if it
  does, Main is told and the server keeps sending shades.
- **Co-op on heavy levels:** with client lighting, `$YAMATO`-like co-op still
  exceeds 1,200 B on about 16% of 40 Hz frames; the cart takes 40 Hz frames
  there and the engine's existing deferral (NQ 4.4) carries the overflow. No
  new mechanism.
- **Prediction (2.2):** the port predicts ladders and centre view; warps stay
  unpredicted and are corrected by the server.
