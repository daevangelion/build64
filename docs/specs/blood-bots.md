# Blood bots: server-side players with goal planning

Scope: computer players for online matches (D26), designed with the user on
2026-12-04. Written by Main. This is the contract between the engine's bot
layer (clean, MIT) and the game side (GPL), plus the requirements and
acceptance for both. Game internals are left out.

## 1. Decisions (user, 2026-12-04)

- **Server only.** Bots run inside `b64-server` (the headless host build,
  the only authority). The N64 cart and the PC client never contain bot code
  or bot data. To clients a bot is an ordinary player: the protocol does not
  change.
- **Deathmatch (BloodBath) first.** Goals and actions are tables, so co-op
  (monsters as targets, keys, switches, exits) can be added later without
  restructuring.
- **Fair senses.** A bot knows only what it sees, what it hears, and what it
  remembers (section 5). It never reads positions it could not perceive.
- **Skill levels 1-5**, chosen per bot by the server.
- **Navigation: a probed walk graph** built at map load with the game's own
  player movement (section 3). No hand-placed data.
- **Decisions: utility scores choose a goal, GOAP plans it** (section 4).

## 2. Where things live

| Part | Side | Location |
|---|---|---|
| Walk-graph builder, cache, path search, path smoothing, stuck detection | engine | `engine/bot/` |
| Senses: line of sight, view cone, hearing, memory | engine | `engine/bot/` |
| GOAP planner (facts, actions, A* over plans), goal arbitration | engine | `engine/bot/` |
| Per-tick steering, aim, target leading, strafing, dodging | engine | `engine/bot/` |
| Bot slots in the server (`qws_vclient.c` or its successor), `--bots` options | engine | `engine/net/`, `plat/host/` |
| The move hook, movers, items, the bot's own state, weapon table | game | `game/blood/` |
| Facts, action table, goal table, utility scores | game | `game/blood/` |

`engine/bot/` and the game's bot file are linked into the server build only.
A cart or PC client build that references them fails to link.

## 3. Navigation

1. **Sampling.** At map load, before the server's clock starts, the builder
   places standing points over every floor (a grid per sector, plus points
   near each opening, item and spawn).
2. **Probing.** From each point it runs short input sequences (walk, run,
   step, jump, run-jump, crouch, swim up/down, drop) through
   `game_bot_probe` (section 6). An edge is kept only when the probe arrives
   alive, standing, within one body radius of another node, having lost at
   most 10 health (any loss is recorded as a hazard cost). Each edge stores the input
   sequence that crossed it, its ticks, and its flags (jump, crouch, water,
   drop, hazard).
3. **Movers.** Doors and lifts (`game_bot_movers`) are probed in both end
   states (`game_bot_mover_set`). Edges that exist in only one state carry a
   condition: open by touch, by use at a given wall or sprite, or ride from
   one height to the other.
4. **Restore.** After building, every mover is back in its start state, and
   the world state hash equals the hash before building. The builder checks
   this and refuses to start the match if it differs.
5. **Cache.** The graph is stored per map on the build host, keyed by the map
   file's hash and the builder's version. A cached graph loads in under 1 s.
6. **Paths.** Paths come from A* on the graph, with cost = ticks plus the
   hazard and condition costs. They are smoothed by straight-line checks
   against walls. A bot that makes under 64 units of progress along its path
   for 1 s re-plans from its nearest node. After 3 re-plans it drops the goal.

## 4. Brain

- **Goal choice** about every 0.5 s (per skill, section 5). The game scores
  each goal from the bot's facts: frag a known enemy, get a better weapon,
  get ammo for owned weapons, heal, get armour, get a power-up, flee and
  break line of sight, roam the item routes. The highest score wins. A small
  bonus keeps the current goal, so the bot does not flip between goals.
- **Planning.** GOAP plans the chosen goal over the game's action table
  (section 6.4). A plan is a list of actions whose effects satisfy the goal,
  found by A* over fact sets, at most 8 actions long. The bot re-plans when a
  fact the plan relies on changes: it took damage, an enemy was seen or lost,
  or an item was taken.
- **Executors** (engine) run the plan's actions each tick:
  - GOTO: follow a path to a node, item or last-known enemy position;
  - PICKUP: arrive at the item;
  - SELECT: switch weapon;
  - ATTACK: face, lead and fire;
  - FLEE: path away and break line of sight;
  - ROAM: patrol item spawns;
  - USE: press use at a wall or sprite.
- **Combat layer** (every tick, under any action). While an enemy is visible
  and the weapon is in range, the bot:
  - aims with skill-limited error and turn rate;
  - leads projectile weapons by the target's velocity and the weapon's speed;
  - strafes, and dodges when it hears or sees incoming fire;
  - avoids firing splash weapons at close range.
- **Output** is one `game_input_t` per tick per bot, delivered as that slot's
  usercmd, exactly as a human client's.

## 5. Senses and skill

- **Sight:** the target is inside the view cone and line of sight
  (`eng` world queries) reaches its eye or centre. Checked for each enemy at
  most every 2 ticks.
- **Hearing:** the server's sound events (gunfire, pickups, pain, doors).
  The bot hears an event within its hearing range, scaled by the event's
  loudness. It learns the position, not the source's identity unless seen.
- **Memory:** last-seen and last-heard positions with a time stamp. They
  decay after 10 s, or when the bot sees the spot is empty.
- **Item knowledge:** a bot knows where every item spawn is (static map
  data, as a player who knows the map). It knows an item is present only if
  it saw it, or saw or heard it taken and the respawn time has passed. At
  skill 3 and above it also believes that an item spawn it has not seen since
  the map started still holds its item, as a player who knows the rules
  would; seeing the spot corrects the belief (Main, 2026-12-05).

| Skill | Reaction (ms) | Aim error (deg, 1 sigma) | Turn rate (deg/s) | View cone (deg) | Hearing (units) | Goal choice (ms) | Leads | Strafes | Avoids own splash |
|---:|---:|---:|---:|---:|---:|---:|---|---|---|
| 1 | 600 | 9 | 180 | 90 | 4096 | 1000 | no | no | no |
| 2 | 450 | 6 | 270 | 100 | 6144 | 800 | no | yes | no |
| 3 | 330 | 4 | 360 | 110 | 8192 | 600 | yes | yes | yes |
| 4 | 230 | 2.5 | 540 | 120 | 10240 | 500 | yes | yes | yes |
| 5 | 150 | 1.5 | 720 | 130 | 12288 | 400 | yes | yes | yes |

The values are starting points. The engine may tune them, but must keep the
ordering, and section 8's skill test decides whether they are right.

Bots use their own random numbers, seeded per bot from the server's seed
option, and never the game's. A bot-only match with the same seed, map,
skills and options gives the same world state hashes on two runs.

## 6. Interface (to add to `include/b64/game.h`, server builds only)

The names and layouts below are the contract. They fold in the game side's
answers to the questions B1-B6 (GameBots, `m8-gamebots` 50ab466; details and
per-map lists in `game/blood/BOTS.md`, which clean agents do not read; the
facts a clean agent needs are below). Bot arrays are sized for online play,
`GAME_NET_PLAYERS_MAX` (8).

### 6.1 Body and the move hook

```c
typedef struct {
 int32_t x, y, z;          /* Build units; z of the feet */
 int32_t xvel, yvel, zvel; /* the player's velocity, game units */
 int32_t ang;              /* 16.16 angle units, as game_input_t.turn */
 int16_t sector;
 uint16_t flags;           /* GAME_BOT_POSE_* */
 int32_t damage;           /* health lost during the probe (0 on input) */
} game_bot_pose_t;
#define GAME_BOT_POSE_GROUND  (1u << 0)
#define GAME_BOT_POSE_WATER   (1u << 1)
#define GAME_BOT_POSE_CROUCH  (1u << 2)
#define GAME_BOT_POSE_HURT    (1u << 3)  /* damage > 0 */
#define GAME_BOT_POSE_DEAD    (1u << 4)
#define GAME_BOT_POSE_BLOCKED (1u << 5)  /* moved under 1/8 of the asked distance */

typedef struct {
 int32_t radius, height_stand, height_crouch, eye_stand, eye_crouch;
 int32_t step_up;        /* largest floor rise walked over */
 int32_t jump_up;        /* largest floor rise reachable by a standing jump */
 int32_t run_speed;      /* units per tick at full forward + run */
 int32_t fall_safe;      /* largest drop without damage */
 int32_t use_reach;      /* how far USE reaches along the eye's direction */
 int32_t air_ticks;      /* time under water before drowning damage */
} game_bot_body_t;
void game_bot_body(game_bot_body_t *out);

/* Runs `ticks` usercmds of one player's movement from `from`, with the same
 * code as play, and writes the end pose. It changes nothing else: no world
 * table, sprite, sound, event, random number or other player. The world
 * state hash is the same before and after. During a probe other players
 * never block, movers stand still, and damage is counted, not dealt; fire,
 * use, weapon and item inputs are ignored. Callable on the server after the
 * map start (a player body must exist) and between ticks. Returns 0; -1 if
 * `from` is not a valid standing pose (outside the sector, inside a wall)
 * or no player is alive. Measured: 7-9 us fixed plus 8-15 us per tick on
 * the build host. */
int32_t game_bot_probe(const game_bot_pose_t *from, const game_input_t *cmds,
                       int32_t ticks, game_bot_pose_t *to);
```

Hazards the probe reports through `damage`: falls (damage starts after a
drop of about 61,788 z units), crushing (500 or 1,000), leaving the map
(1,000), lava (BB4). Drowning is not modelled by the probe: the engine
limits underwater path segments to `air_ticks`.

### 6.2 Movers

```c
enum { GAME_BOT_MOVER_DOOR, GAME_BOT_MOVER_LIFT, GAME_BOT_MOVER_SLIDE,
       GAME_BOT_MOVER_ROTATE, GAME_BOT_MOVER_PATH, GAME_BOT_MOVER_TELEPORT,
       GAME_BOT_MOVER_OTHER };
enum { GAME_BOT_TRIG_NONE, GAME_BOT_TRIG_ENTER, GAME_BOT_TRIG_USE,
       GAME_BOT_TRIG_SWITCH, GAME_BOT_TRIG_SHOOT, GAME_BOT_TRIG_BLAST,
       GAME_BOT_TRIG_TIMED, GAME_BOT_TRIG_START };
#define GAME_BOT_MOVER_TRIGGERS 32
typedef struct {
 int16_t sector;
 uint8_t kind;          /* GAME_BOT_MOVER_* */
 uint8_t trigger;       /* GAME_BOT_TRIG_* of the sector itself */
 int16_t ntrig;         /* switches that operate it */
 int16_t trig_wall[GAME_BOT_MOVER_TRIGGERS];   /* wall to use or shoot, or -1 */
 int16_t trig_sprite[GAME_BOT_MOVER_TRIGGERS]; /* sprite to use or shoot, or -1 */
 int16_t trig_sector[GAME_BOT_MOVER_TRIGGERS]; /* sector to enter, or to use (USE = at its walls), or -1 */
 uint8_t trig_kind[GAME_BOT_MOVER_TRIGGERS];   /* GAME_BOT_TRIG_* per switch */
 int32_t floorz[2], ceilingz[2]; /* DOOR, LIFT: the two end states; [0] = at map start */
 int32_t travel_ticks;
 int32_t return_ticks;  /* ticks before it returns by itself, 0 = stays */
 int32_t dest_x, dest_y, dest_z; /* TELEPORT: where a player arrives */
 int16_t dest_sector;
} game_bot_mover_t;
int32_t game_bot_movers(game_bot_mover_t *out, int32_t max); /* count, all if out is NULL */
/* Puts DOOR, LIFT, SLIDE or ROTATE mover `index` into end state 0 or 1 at
 * once (DOOR, LIFT: heights; SLIDE, ROTATE: the sector's walls and sprites
 * moved or turned to that end; no sound, event or trigger). Builder use
 * only. Ignored for PATH, TELEPORT and OTHER; ROTATE sectors that turn
 * continuously instead of between two ends are reported as PATH. */
void game_bot_mover_set(int32_t index, int32_t state);
```

Movers are Blood's moving sector types. Counts on the BloodBath maps: BB1
44, BB2 23, BB3 1, BB4 5, BB5 5, BB6 52 (two teleports; its two timed
"carousel" groups, sectors 80-87 and 140-147, are rotate sectors whose
marker turns them by 0, so nothing moves and `game_bot_mover_set` leaves
them as they are; its four rotate-step sectors 18, 20, 23 and 25 turn
continuously and are reported as PATH), BB7 6, BB8 2, CPBB01 7, CPBB02 35,
CPBB03 17, CPBB04 0. One
sector can have many switches (BB1 sector 117 has 24). The builder (section
3) probes DOOR, LIFT, SLIDE and ROTATE in both states (a SLIDE platform that
carries players becomes a ride edge, e.g. BB4's only way into its top hall;
a rotating door is probed open and closed, e.g. BB2 movers 8 and 19), links
TELEPORT entries to their destination, and treats PATH sectors as moving
ground: edges across them carry a high cost and are re-checked when the bot
gets there.

### 6.3 Items, self, weapons

```c
enum { GAME_BOT_ITEM_WEAPON, GAME_BOT_ITEM_AMMO, GAME_BOT_ITEM_HEALTH,
       GAME_BOT_ITEM_ARMOR, GAME_BOT_ITEM_POWERUP, GAME_BOT_ITEM_INVENTORY,
       GAME_BOT_ITEM_KEY, GAME_BOT_ITEM_FLAG, GAME_BOT_ITEM_PACK };
typedef struct {
 int16_t sprite, sector;
 int32_t x, y, z;
 uint8_t cls;         /* GAME_BOT_ITEM_* */
 uint8_t id;          /* weapon number, ammo type, armour kind, power-up or item kind, key number */
 int16_t amount;      /* PACK: the game's value of its contents */
 int32_t respawn_ticks; /* 30 Hz ticks; 0 = does not respawn */
 uint8_t present;     /* 1 if the item is in the world now */
} game_bot_item_t;
int32_t game_bot_items(game_bot_item_t *out, int32_t max); /* every item spawn of the map, then live packs */
/* The map's player start points for the match's mode (BloodBath and teams:
 * the deathmatch starts; co-op: the co-op starts), pose at the feet with
 * ang set. Returns the count; all of them if out is NULL. */
int32_t game_bot_spawns(game_bot_pose_t *out, int32_t max);
/* What item `item` (an index into game_bot_items) is worth to `player` now:
 * 0 = no use (ammo for a weapon it lacks, armour it is full of, a weapon it
 * cannot take), else a worth on the game's scale. A GOTO_ITEM executor goes
 * to the known present item of its class with the best worth per path tick. */
int32_t game_bot_item_value(int32_t player, int32_t item);

#define GAME_BOT_AMMO_TYPES 16
#define GAME_BOT_INV_KINDS 8
typedef struct {
 int32_t alive, health, health_max;
 int32_t armor[3];        /* per armour kind */
 int32_t weapon;          /* current weapon number */
 int32_t weapon_ready;    /* 1 when the current weapon can fire now */
 uint32_t weapons_owned;  /* bit per weapon number */
 int32_t ammo[GAME_BOT_AMMO_TYPES]; /* per ammo type */
 int32_t inv[GAME_BOT_INV_KINDS];   /* carried item amounts (medkit, ...) */
 uint32_t powerups;       /* bit per power-up kind active */
 uint32_t keys;           /* bit per key */
 int32_t burning;         /* ticks of burning left, 0 = not burning */
 int32_t air;             /* ticks of air left under water */
 int32_t look;            /* current look up/down, game units */
 int16_t sprite;          /* the player's body sprite */
} game_bot_self_t;
void game_bot_self(int32_t player, game_bot_self_t *out);

typedef struct {
 uint8_t valid, ammo_type, hitscan, alt;
 uint8_t thrown;          /* arcs under gravity (TNT, spray can bottle) */
 uint8_t detonate;        /* needs a second input to explode (remote) */
 uint8_t self_splash;     /* its splash hurts the shooter */
 int32_t range;           /* useful range, units */
 int32_t speed;           /* projectile units per tick, 0 if hitscan */
 int32_t splash;          /* splash radius, 0 if none */
 int32_t refire_ticks;
 int32_t damage;          /* typical damage per shot against an unarmoured player */
 int32_t rating;          /* the game's preference, higher is better */
} game_bot_weapon_t;
void game_bot_weapon(int32_t weapon, int32_t alt, game_bot_weapon_t *out);
```

Respawn in BloodBath: weapons and ammo 15 s (ammo follows the *weapons*
option), health, armour and items 15 s, the strong power-ups 60 s, the death
mask 120 s; TNT barrels never. A dead player respawns by pressing USE.
Weapon 6 cycles TNT, proximity and remote; weapons 11 and 12 select the last
two directly. Nothing a bot does needs more than a usercmd.

### 6.4 Facts, actions, goals

Facts are up to 64 bits per bot. The game names them and computes them from
the bot's state and what the bot knows (`game_bot_view_t`, filled by the
engine from section 5: known enemies, known present items, recent damage).

```c
typedef struct {
 int32_t enemies;              /* known enemies, nearest first */
 int16_t enemy_player[GAME_NET_PLAYERS_MAX];
 int32_t enemy_dist[GAME_NET_PLAYERS_MAX];
 uint8_t enemy_visible[GAME_NET_PLAYERS_MAX];
 int32_t items;                /* known present items, by path cost */
 int16_t item_index[64];       /* indexes into game_bot_items */
 int32_t item_cost[64];        /* path ticks */
 int32_t damage_recent;        /* damage taken in the last 2 s */
} game_bot_view_t;

typedef struct {
 const char *name;
 uint64_t pre_set, pre_clear;   /* facts that must be set / clear */
 uint64_t eff_set, eff_clear;   /* facts the action makes set / clear */
 int32_t cost;                  /* base cost; GOTO adds path ticks */
 uint8_t exec;                  /* GAME_BOT_EXEC_GOTO_ITEM, _PICKUP, _SELECT, _ATTACK, _FLEE, _ROAM, _USE, _RESPAWN, _INVENTORY */
 int32_t arg;                   /* GOTO_ITEM, PICKUP: item class; SELECT: weapon number, 0 = best owned
                                   loaded weapon by game_bot_weapon rating; INVENTORY: index into
                                   game_bot_self_t.inv */
} game_bot_action_t;
const game_bot_action_t *game_bot_actions(int32_t *count);

typedef struct { const char *name; uint64_t want_set, want_clear; } game_bot_goal_t;
const game_bot_goal_t *game_bot_goals(int32_t *count);

uint64_t game_bot_facts(int32_t player, const game_bot_view_t *view);
/* One score per goal (0 = not wanted); higher wins. */
void game_bot_scores(int32_t player, const game_bot_view_t *view, uint64_t facts,
                     int32_t *scores);
```

### 6.5 Answered (2026-12-04)

B1-B6 are answered above (6.1-6.3). Proof of the move hook: 10,000 random
probes on each of the 12 BloodBath maps (about 155,000 ticks per map), with
fire, use, weapon and item inputs mixed in: the state hash, random number
generators, sound and message requests and events unchanged every time, the
same probe twice always equal; a probe without the restore is caught 20 of
20 times on every map.

## 7. Server use

- `b64-server --bots N [--bot-skill S | --bot-skills S1,S2,...] [--bot-seed X]`.
  Bots take free slots, with names (`BOT-<name>`). When a human joins a full
  server, the newest bot leaves, and a bot comes back when a slot frees.
- `tools/net/hw-run.sh` and the PC rehearsal use real bots instead of pad
  replays. The pad replays stay as test clients for the suite.
- Server log per bot at match end: frags, deaths, pickups by class,
  re-plans, stuck events, average and worst bot time per tick.

## 8. Acceptance (host, every BloodBath map in the packs)

1. **Graph:** built on every BB and CPBB map, with the state hash unchanged
   after building. Every item and player spawn is reachable from every
   player spawn, or listed with the reason (for example, needs a jump the
   body cannot make).
2. **Matches:** 4 bots, 10 minutes per map, at skills 1, 3 and 5:
   - no bot stuck (under 64 units of progress) for over 5 s;
   - pickups of every item class that has at least one item reachable on the
     graph (items listed unreachable under item 1, with a reason such as a
     door only an explosion opens or a climb above `jump_up`, do not count);
   - frags by every bot over the 3 skill runs;
   - re-plans and stuck counts reported.
3. **Skill:** one skill-5 bot against three skill-1 bots, 10 matches per map,
   with different seeds. The skill-5 bot has the most frags in at least 8 of
   10 on every map.
4. **Determinism:** two runs with the same seed give equal world state
   hashes at every 30th tick.
5. **Cost** on the build host, measured as the bot thread's CPU time (the
   shared host's load inflates wall time; Main, 2026-12-05): bots' average
   time at most 0.3 ms per bot per tick, and the worst tick (including a
   plan) at most 3 ms. Wall time is reported beside it. Graph build at most
   60 s per map uncached, 1 s cached.
6. **Fairness:** a test where an enemy stands behind a wall, never seen or
   heard, finds that no bot paths toward it or aims at it.
   Section 5's map-start item belief is checked too: a bot that finds a
   believed spawn empty (the item taken by a player it never perceived)
   plans for it again only after its respawn time, and takes no action
   toward that player. That case arises by chance, so it must arise and pass
   on most maps of the run, not on every map; the other fairness checks
   apply on every map (Main, 2026-12-05).
7. **Hardware:** a real match on the user's M64 + SC64 against 3 bots on BB1.

## 9. Delivery (approved by the user 2026-12-04)

Order of the online features: bots, then drop-on-death, then the master
server list, then custom maps.

1. **Game answers.** A game agent answers B1-B6 in `game/blood/` and proves
   `game_bot_probe` on the host. Its proof is 10,000 random probes on every
   BloodBath map with the world state hash unchanged. Main folds the answers
   into section 6.
2. **Header.** A clean agent commits section 6 to `include/b64/game.h`
   behind the server build.
3. **Both sides in parallel:**
   - the game agent implements `game_bot_*`;
   - a clean agent implements `engine/bot/` and the server's bot slots,
     testing against the real game functions as they land.
   Both work on host builds only.
4. **Acceptance.** Section 8 items 1-6 on the host, then item 7 with the
   user.
