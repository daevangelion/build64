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
