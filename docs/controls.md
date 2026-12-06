# Controls

Status: M1Link, 2026-11-18. The N64 pad's mapping to the game's input
(`game_input_t`, `include/b64/game.h`), applied once per 30 Hz tick by
`b64_input_game` (`engine/in/in.c`). Proposed by GameLead; turning is
faster than the proposal (see the table).

Jump and use are split since m6-controls (user, 2026-11-30): until then A
gave both (held: jump; press: also use), so every door opened also started
a jump, B crouched and L duplicated D-pad right. The menus keep A select,
B back, START. The options menu's SWAPPED layout (`engine/ui/ui.c`)
exchanges Z and R before this table applies.

Stick values are -80..80 (right and up positive) with a dead zone: values
-7..7 count as 0. "Press" means the tick on which the button goes down;
"held" means every tick it is down.

The cart samples the pad at every vertical blank (60 Hz). Game time is
real time (`engine/core/frame.h`): when a frame took longer than a tick,
the next loop runs the ticks that came due back to back, and each tick
reads the pad as it was at its own due time, a button counted held when
any sample since the previous tick saw it down (a tap shorter than a frame
still reaches a tick).

| Pad | game_input_t |
|---|---|
| stick up / down | `forward` = y x 2048 / 80, -2048..2048 |
| stick left / right | `turn` = x x 26,214: at most 32 angle units per tick (16.16), right turns toward larger angles. (The proposal's 4 units per tick was too slow: the oracle's keyboard turn is 48 per tick, `fixtures/input/e1m1-walk.txt`.) |
| C-left / C-right (held) | `strafe` = +2048 / -2048 (positive moves left) |
| C-up / C-down (held) | `look` = +4 / -4 angle units per tick (16.16); both together: `GAME_IN_LOOKCENTER` |
| Z (held) | `GAME_IN_FIRE` |
| R (held) | `GAME_IN_ALTFIRE` |
| A (held) | `GAME_IN_JUMP` |
| B (press) | `GAME_IN_USE` |
| L (held) | `GAME_IN_CROUCH` |
| D-pad left / right (press) | `GAME_IN_PREVWEAPON` / `GAME_IN_NEXTWEAPON` |
| D-pad up / down (press) | `GAME_IN_PREVITEM` / `GAME_IN_USEITEM` |
| START (press) | `GAME_IN_PAUSE` (menu placeholder) |
| (always) | `GAME_IN_RUN` (the game ignores it in single player) |

`weapon` stays 0 (no direct weapon selection on the pad).

Play scenes (`game NAME play` routes) read the pad every tick. A play
scene with `at T pad ...` events uses those events instead, so that the
same input runs on the host and on ares (`B64_PAD_*` in
`include/b64/in.h` give the button bits).

`test/scenes/controls-e1m1.route` plays the split on E1M1 through this
table: at the cemetery gate, the first door, L held lowers the eye, A
raises it and leaves the gate shut, B opens the gate
(`engine/test/scene-controls.c` logs eye and gate,
`test/run/controls-checks.py` judges; the route names the build). The
table before the split fails it.

## Shadow Warrior (`GAME_PAD_SW`)

The table above is `GAME_PAD_BLOOD`. A game that declares `GAME_PAD_SW`
(`game_declare`, `include/b64/game.h`) gets this one
(`docs/specs/sw-sim.md` 2.4, a proposal on the original's key functions,
not yet play-checked on the cart). Shadow Warrior has no alternate fire,
so R is a shift: while R is held its combinations replace the plain
functions of those buttons (R + Z still fires); R alone does nothing.
The game runs 40 ticks a second: an engine tick (30 Hz) runs 1, 1, 2 game
ticks; both ticks of a pair get the pad's held buttons and stick, the
press actions go to the first only. Turn and movement are per game tick.

| Pad | game_input_t | |
|---|---|---|
| stick up / down | `forward` = y x 2048 / 80 | |
| stick left / right | `turn` = x x 22,938 (full deflection: the game's turn 28, 39 angle units per game tick) | |
| C-left / C-right | `strafe` = +2048 / -2048 | held |
| C-up / C-down | `GAME_IN_AIMUP` / `GAME_IN_AIMDOWN`; both: `GAME_IN_LOOKCENTER` | held |
| R + C-up / R + C-down | `GAME_IN_LOOKUP` / `GAME_IN_LOOKDOWN` | held |
| R + C-left / R + C-right | `item` = 1 (medkit) / 3 (night vision) | press |
| Z | `GAME_IN_FIRE` | held |
| A | `GAME_IN_JUMP` | held |
| B | `GAME_IN_USE` | held |
| L | `GAME_IN_CROUCH` | held |
| D-pad left / right | `GAME_IN_PREVWEAPON` / `GAME_IN_NEXTWEAPON` | press |
| D-pad up | `GAME_IN_WEAPONMODE` | press |
| D-pad down | `GAME_IN_USEITEM` | press |
| R + D-pad left / right | `GAME_IN_PREVITEM` / `GAME_IN_NEXTITEM` | press |
| R + D-pad down | `GAME_IN_HOLSTER` | press |
| R + D-pad up | `GAME_IN_SPIN180` | press |
| R + L | `GAME_IN_CRAWLLOCK` | press |
| R + A | `GAME_IN_RUNLOCK` | press |
| START | `GAME_IN_PAUSE` (the engine's pause menu) | press |

`look`, `weapon` and `GAME_IN_RUN` stay 0 (full stick already runs; the
run lock toggles the game's own running mode). The SWAPPED layout
exchanges Z and R as for Blood. `engine/test/unit.c` checks the table and
the schedule against Blood's as the control.

## Duke Nukem 3D (`GAME_PAD_DUKE`)

A game that declares `GAME_PAD_DUKE` gets this one (`docs/specs/duke-sim.md`
2.4: **provisional**, built on the original's key functions; it gets a play
check when there is a cart). R is a shift as for Shadow Warrior (R + Z
still fires; R alone does nothing). 30 game ticks a second, one per engine
tick.

| Pad | game_input_t | |
|---|---|---|
| stick up / down | `forward` = y x 2048 / 80 | |
| stick left / right | `turn` = x x 24,576 (full deflection: the game's turn 30, 60 angle units per tick) | |
| C-left / C-right | `strafe` = +2048 / -2048 | held |
| C-up / C-down | `GAME_IN_AIMUP` / `GAME_IN_AIMDOWN`; both: `GAME_IN_LOOKCENTER` | held |
| R + C-up / R + C-down | `GAME_IN_LOOKUP` / `GAME_IN_LOOKDOWN` | held |
| R + C-left / R + C-right | `GAME_IN_LOOKLEFT` / `GAME_IN_LOOKRIGHT` | held |
| Z | `GAME_IN_FIRE` | held |
| A | `GAME_IN_JUMP` | held |
| B | `GAME_IN_USE` | held |
| L | `GAME_IN_CROUCH` | held |
| D-pad left / right | `GAME_IN_PREVWEAPON` / `GAME_IN_NEXTWEAPON` | press |
| D-pad up | `GAME_IN_QUICKKICK` | press |
| D-pad down | `GAME_IN_USEITEM` | press |
| R + D-pad left / right | `GAME_IN_PREVITEM` / `GAME_IN_NEXTITEM` | press |
| R + D-pad down | `GAME_IN_HOLSTER` | press |
| R + D-pad up | `GAME_IN_SPIN180` | press |
| R + L | `item` = 4 (jetpack) | press |
| R + B | `item` = 1 (medkit) | press |
| R + A | `item` = 5 (night vision) | press |
| START | `GAME_IN_PAUSE` (the engine's pause menu) | press |

`look`, `weapon` and `GAME_IN_RUN` stay 0: full stick is already running
speed. Steroids and the holoduke are used by selecting them (R + D-pad)
and using the selected item (D-pad down). The SWAPPED layout exchanges Z
and R as for Blood. `engine/test/unit.c` checks the table against Shadow
Warrior's as the control.
