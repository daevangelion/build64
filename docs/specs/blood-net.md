# Blood online play: what the game side provides (D26)

Scope: what the engine's network layer (design `docs/design/net-qw.md`,
QuakeWorld model) can rely on from Blood's game code, and the interface the
game side will implement. Written by Main from the game side's investigation
(GameNet, branch `m8-gamenet` e50e270; measured on the host with a
prediction prototype against oracle-equal sessions). Game internals are left
out: this is the contract, not the code.

Tags: `[measured]` host measurement on oracle-equal sessions; `[game]` the
game side's answer from the port and its reference.

## 1. Prediction (net-qw.md G1)

One player's movement for one tick runs alone: given the player's move
record, the world tables and the usercmd, it has no side effect outside the
player and gives the server's position, velocity and sector whenever nothing
else touched the player in that tick. `[measured]`

| Session (3,000 ticks) | Player ticks | Exact |
|---|---:|---:|
| E1M1 | 3,000 | 82.67% |
| CP09 | 3,000 | 84.63% |
| BB1, 4 players | 12,000 | 95.70% |

Every mismatch has a cause outside the player's own movement. From the
server's own state at the start of the player's move, the predictor gave the
server's result on 557 of 557 mismatching ticks and on 1,033 of 1,033
sampled exact ticks. The rates are at zero latency: a client k ticks ahead
sees doors, lifts and other sprites k ticks late.

| Cause | Handling |
|---|---|
| Explosion pushes (13-35 units on average) | the server corrects |
| A moving sector carrying the player (CP09's sliding coffin: about 276 units a tick) | the server corrects in v1, so the client visibly lags the carrier; v2 extrapolates the carrier's last per-tick move |
| Doors, lifts and sectors that moved earlier in the tick | the server corrects |
| Other sprites that moved | the server corrects |
| Damage, death, respawn, touch, teleports | the server corrects; respawns and teleports snap |
| Triggers (sector enter and exit, touch, pushes, the use key), pickups, weapons, items, power-up timers | never predicted; the HUD record carries their results |
| Water, goo and stacked-sector crossings; conveyors and wind; landing on a moving floor | predicted, from the sector extras (4) |
| Eye-height reset when certain weapons fire | the server corrects the eye height; smoothed like the position |
| Sounds of the player's own movement (jump, landing, falling, water) | made by prediction on a usercmd's first prediction only; on the server they carry `eng_net_origin(player, 0)` |

Prediction is the server's own movement code behind a flag, not a second
copy; the existing oracle gates check it.

Weapon prediction is not in v1. A later first step (about 100-150 lines)
starts the fire animation locally on the fire press when the weapon is ready
and adopts the server's weapon state when it arrives.

## 2. Reach (G2)

- Steps per tick, measured on full ticks: 510 (E1M1), 612 (CP09), 2,479 (BB1);
  at most 538 within the movement itself. Running straight reaches 192 units
  a tick, 272 diagonally. Larger jumps are respawns and link crossings.
- The player's collision reach: 192 for `clipmove` and `pushmove`, 208 for
  `getzrange`.
- A prediction radius of 2,048 covers 6 ticks ahead at 272 a tick plus 208;
  add 272 per tick beyond that.
- A water, goo or stacked-sector link can move the player anywhere on the
  map: the "every sprite within the radius" rule must also hold around the
  far end of every link within the radius (with the link's offset).

## 3. Records (G3, G4)

All words little endian, built field by field, every bit defined.

| Record | Size | Changes per tick |
|---|---:|---|
| Move record (per player; what prediction reads and writes) | 120 B (30 words) | 12.7-13.8 words, at most 23 |
| HUD record (per player; status bar, weapon layer, effects on the view) | 164 B (41 words) | 1.2-2.3 words, at most 9 |
| Global record (team scores, co-op counters, per-slot frags and appearance) | 224 B (56 words) | |

The game clock is not in any record: it is the frame's server tick
(`game_net_client_tick`).

## 4. Extras (G8)

| Kind | Bytes | Contents |
|---|---:|---|
| Sprite | 4 | what the view reads of a sprite's extension (switch state and frame, the target used to hide some effects, a falling flag, detail level) |
| Sector | 12 | the lighting, conveyor and wind state, and the floor and ceiling velocities (prediction needs them on lifts) |
| Wall | 0 | wall panning arrives in the wall table's own fields |

- Sprite fields the client never reads: `yvel` and `zvel` (`excl_sprite`).
- Sector and wall `lotag`, `hitag` and `extra` never change in play; the
  map's values in the join base are final.

## 5. Other answers

- **Players (G5):** the game's tables hold 8 players. The split-screen limit
  stays `GAME_PLAYERS_MAX` 4; online matches use a separate
  `GAME_NET_PLAYERS_MAX` 8. A slot can be emptied and filled during a match
  (as a respawn does). Names reach the clients as a reliable game event.
- **Camera (G6):** first person only, at the player's body, also while dead.
  `game_view` already moves the camera through water and stacked-sector
  links, so the flood through linked floors and ceilings covers it.
- **List order (G9):** no thin-mode game code walks the status or sector
  lists. Prediction depends on the sector chains only through `clipmove`,
  `pushmove` and `getzrange` (net-qw.md 4.2.4's entry keys).
- **Sounds for one player (G10):** 8 call sites (locked doors, missing keys,
  suicide, frag taunt, the choke cue) are wrapped in
  `eng_net_origin(player, ENG_NET_ONLY)`. Flag sounds and the map's player
  sound trigger go to all. `eng_snd_playing` never affects simulation state.
- **Buttons (G12):** held buttons repeat on substitution; one-shot buttons
  (use, item and weapon selection, holster, centring, 180-degree turn, last
  weapon, inventory hotkeys, and the weapon number) are cleared; `turn` and
  `look` are set to 0. The server always strips pause and restart. The game
  gives the masks in `game_net_layout_t`, so the engine needs no Blood
  knowledge. Use while dead respawns the player online.
- **Limits (G13):** `turn` is unlimited; `look` is clamped by the game; the
  game does not clamp `forward` and `strafe`, so the server clamps them to
  -2048..2048. 2047 and 2048 give different results, so the client predicts
  with exactly the value it sends. A substituted tick loses its `turn`; the
  usercmd carries the client's predicted angle (`game_net_player_angle`),
  and the server adds the difference to that usercmd's `turn` once.
- **View writes (G14):** the view writes only sector lighting (sector and
  wall `shade` and `pal` of shaded sectors, and their extension values).
  `game_net_unview` takes it all out and is idempotent.
- **Thin map start (G15):** possible from `game_map_t` and the match
  settings alone, without the simulation's map start, AI, events, triggers
  or music.
- **Memory (G11, G16):** thin mode keeps about 110 KB in the `game state`
  row (trigonometry, the player table, the weapon animations, per-sprite
  velocity, hit and sound tables), so the row holds about 158 KB of 262,144
  with the engine's network part. In the `map` row it keeps the extension
  and lighting tables (about 67 KB on E1M1). The local mode's `game_init`
  can be run again after a row reset.

## 6. Interface (to add to `include/b64/game.h` and `eng.h`)

```c
typedef struct {
 uint16_t move_bytes;      /* 120 */
 uint16_t hud_bytes;       /* 164 */
 uint16_t global_bytes;    /* 224 */
 uint8_t sprite_extra;     /* 4 */
 uint8_t sector_extra;     /* 12 */
 uint8_t wall_extra;       /* 0 */
 uint8_t tags;             /* 0 */
 uint32_t excl_sprite;     /* fields the client never reads: yvel, zvel */
 uint16_t client_sprites;  /* client-only sprite slots the game uses: 0 */
 uint32_t oneshot_buttons; /* cleared on substitution */
 uint32_t strip_buttons;   /* stripped by the server: pause, restart */
} game_net_layout_t;
void game_net_layout(game_net_layout_t *out);

/* Both sides. */
uint32_t game_net_move_record(int32_t player, uint8_t *out);
uint32_t game_net_hud_record(int32_t player, uint8_t *out);
uint32_t game_net_global_record(uint8_t *out);
void game_net_sprite_extra(int32_t sprite, uint8_t *out);
void game_net_sector_extra(int32_t sector, uint8_t *out);
void game_net_wall_extra(int32_t wall, uint8_t *out);
int32_t game_net_player_sprite(int32_t player);  /* the body, also when dead */
int32_t game_net_player_angle(int32_t player);   /* 16.16 */
int32_t game_net_player_alive(int32_t player);   /* 1 alive and in control; 0 from the killing blow until the respawned body is under control; server and thin client agree (added 2026-12-04) */

/* Server. After game_map_start: active 0 for every slot without a client;
 * active 1 spawns the player as a respawn does; active 0 removes the body. */
void game_net_player_slot(int32_t player, int32_t active, const char *name);

/* Client. */
void game_set_mode(int32_t mode);  /* GAME_RUN_LOCAL: game_init's tables again; GAME_RUN_THIN: nothing */
void game_net_thin_map_start(const game_map_t *map, const game_match_t *match, int32_t player);
void game_net_set_move_record(int32_t player, const uint8_t *bytes);
void game_net_set_hud_record(int32_t player, const uint8_t *bytes);
void game_net_set_global_record(const uint8_t *bytes);
void game_net_set_sprite_extra(int32_t sprite, const uint8_t *bytes);
void game_net_set_sector_extra(int32_t sector, const uint8_t *bytes);
void game_net_set_wall_extra(int32_t wall, const uint8_t *bytes);
/* Predict one usercmd for `player`: writes the player's sprite (position,
 * angle, sector through changespritesect, picture and flags from its
 * animation), its velocity and the move record; reads the tables, the
 * records and the extras. Sounds only when `first`. */
void game_net_predict(int32_t player, const game_input_t *cmd, int32_t first);
void game_net_unview(void);
void game_net_event(const void *bytes, uint32_t n);  /* v1: player names */
void game_net_client_tick(uint32_t tick);            /* the view's clock, shake, roll */
```

Against the draft (`docs/design/net-qw-api.h.txt`): sector extras are 12 B
(the draft allowed 4); `game_net_layout_t` gains `client_sprites`,
`oneshot_buttons` and `strip_buttons`; `game_net_thin_map_start` takes the
match; `game_net_player_slot` takes the name; `game_net_client_tick` takes
the tick; `game_net_player_angle` is new.

Placement on the cart (Main, 2026-12-03): the game's implementation of
these functions (`game/blood/net.c`) is linked into the engine's `net` code
unit, not the resident image. It must stay reachable only through the
functions above: no other game file may call into it, and it may call any
resident game code and write resident game data (the prediction flags live
in the player code). Resident engine code reaches it only through the
`net` unit or `engine/code`'s dispatch.

## 7. Game-side work

About 1,550-2,100 lines: the prediction flag in the shared movement code
(250-350), the records and extras (450-600), thin mode (300-400), player
slots, names, sound origins and the angle (150-250), tests (400-500).

## 8. Requirements on the engine found by the online tests (2026-12-04)

Both faults below are tolerated by the game from `m8-gamenet-fix` on, so a
client no longer stops on them, but the engine must still meet these rules,
because the game cannot produce a correct picture or prediction without
them.

1. **The client's own body is always present.** The sprite named by the
   client's last applied move record (`game_net_player_sprite` on the
   client) is never absent from the client's sprite table. A frame whose
   move record names a new body (respawn) carries that body's sprite in
   the same frame, never deferred by the per-tick budget. The old body's
   removal goes in that frame or a later one, never an earlier one.
   Seen as: the body had sector -1 after a deferral, and the link code read
   the link table at index -1 (CPBB03, client 1, tick ~2330).
2. **Records are applied whole, from one server tick.** `game_net_set_move_record`,
   `_hud_record` and `_global_record` must never receive words from two
   different ticks. When any word of a record is resent, also resend every
   word that differs from the client's acknowledged copy, with the values
   of the frame's tick: a delta against the acknowledged frame, as
   QuakeWorld does. Seen as: the move record's animation-sequence word (27)
   and its frame word (3) came from different ticks after a loss, and the
   animation code met a frame index past its sequence's end (BB1 under 1%
   loss, tick ~1752). The HUD record's weapon animation and timer words
   (11, 12) are the same class.
