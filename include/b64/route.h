/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (originally ac3n64 04134cc); the wire format
 * is build64's. */
#ifndef B64_ROUTE_H
#define B64_ROUTE_H
#include <stdint.h>
#include "b64/in.h"
#include "b64/game.h"
#define B64_ROUTE_OPS 64u
#define B64_ROUTE_VERSION 1u
#define B64_ROUTE_VERSION_POSES 2u
#define B64_ROUTE_VERSION_GAME 3u
#define B64_ROUTE_HEADER 64u
#define B64_ROUTE_POSES 32u
#define B64_ROUTE_POSE_BYTES 32u
#define B64_ROUTE_GAME_BLOCK 32u
#define B64_ROUTE_GAME_RUNS 128u
#define B64_ROUTE_RUN_BYTES 24u
#define B64_ROUTE_GAME_PLAY 1u
#define B64_ROUTE_GAME_FRONT 2u      /* with PLAY: the scene starts at the front end's title (engine/ui) */
#define B64_ROUTE_GAME_START 4u      /* with PLAY: a picture of the map start before game tick 1 */
#define B64_ROUTE_GAME_HASH 8u       /* with PLAY (not FRONT): the block's word at 28 is the state hash interval */
#define B64_ROUTE_GAME_EVERY 16u     /* with PLAY: one frame per tick (`render every-tick`: frame-time measurement), not the real-time loop */
#define B64_ROUTE_GAME_PAD 32u       /* with PLAY, events and no runs: the events' pad fields replace the pad (`at T pad`) */
#define B64_ROUTE_PLAY_RUNS 2720u    /* a play scene's input runs, all players' (a trace: B64_ROUTE_GAME_RUNS); within B64_ROUTE_MAX */
#define B64_ROUTE_SESSION 0x80000000u /* game block word 24: call game_session (b64/game.h) */
#define B64_ROUTE_PLAY_TICKS 20000u  /* a play scene's ticks (others: B64_SCENE_TICKS_MAX) */
#define B64_ROUTE_PLAY_EVENTS 4096u  /* a play scene's events (others: B64_ROUTE_OPS) */
#define B64_ROUTE_EVENT_SHOT 1u      /* an event's last word in a play scene: take a picture */
#define B64_ROUTE_GAME_MATCH 64u     /* a match block follows the game block (local multiplayer, D23) */
#define B64_ROUTE_GAME_PACKETS 128u  /* with runs: every run is a packet run (the game's own recorded packets) */
#define B64_ROUTE_PACKET_BYTES 10u   /* a packet run's byte count: Shadow Warrior's packet (docs/specs/sw-sim.md 2.1) */
#define B64_ROUTE_MATCH_BYTES 80u
#define B64_ROUTE_EVENT_PORT 0x300u  /* with MATCH: an event's last word, bits 8..9: the pad port */
#define B64_ROUTE_PORTS 4u
/* A cart image embeds a route of at most B64_ROUTE_EMBED bytes whole. A
 * longer one (a game scene without poses: long input runs, many events)
 * stays out of the resident image: the ROM holds the whole route at
 * B64_ROUTE_ROM_OFFSET (engine/io/module.mk), the image only its head
 * (header, game block, match block), and b64_route_open, given the head,
 * reads the rest through engine/io: once at open to check it, then during
 * the scene in pieces of B64_ROUTE_PIECE bytes, two per stream (the events;
 * each player's runs), the next piece asked for ahead of the queue
 * (b64_io_submit_first) when the scene enters a piece. A tick whose piece
 * has not landed waits for it (counted: b64_route_report). The host reads
 * its route file whole. */
#define B64_ROUTE_EMBED 4096u
#define B64_ROUTE_ROM_OFFSET 0x1F0000u
#define B64_ROUTE_PIECE 768u
/* Compiled scene (tools/routec), all words big endian:
 *   0  "B64R"         4  version (1)        8  total bytes
 *  12  ticks (1..600) 16 seed               20 event count (0..64)
 *  24  CRC-32 of bytes 32..end              28 pose count << 16 | probe
 *  32  map name, NUL padded to 32 bytes ([a-z][a-z0-9_-]*, at most 31);
 *      all zero for a scene that loads no map (the boot card)
 *  64  events, 12 bytes each, ticks strictly increasing:
 *      tick BE32, buttons BE16, stick x int8, stick y int8 (-80..80),
 *      reserved BE32 = 0. An event holds until the next one.
 *  then poses (version 2: 1..32 of them, a map, the first at tick 0),
 *      32 bytes each, ticks strictly increasing: tick BE32, x, y, z BE32,
 *      angle 16.16 BE32, horiz 16.16 BE32, sector BE16, flags BE16
 *      (1: take a picture on the pose's last tick; 2: drawn with the
 *      TEXTURES option SHARP, b64_render_sharp), reserved BE32 = 0.
 *      Version 1 has no poses.
 * Version 3 runs a game (engine/test/trace.c): a map, no poses. At 64 a
 * 32-byte game block: the game's name, NUL padded to 16 bytes
 * ([a-z][a-z0-9_-]*, at most 15), run count BE32, flags BE32 (1: a play
 * scene, 3: a front-end scene, 5: a play scene with a picture of the map
 * start, taken before game tick 1; 8 with a play scene that is not a
 * front-end one: a state hash interval given; 16 with any play scene: one
 * frame per tick, as a measurement needs, in place of the real-time loop
 * of engine/core/frame.h; 32 with a play scene that has events and no
 * runs: the events script the pad), session BE32, hash
 * interval BE32 (flag 8: the state hash is logged on every Nth tick and the
 * last, 0..20000, 0 = only on the last; without flag 8 it is 0 and the hash
 * is logged every tick). The session
 * word is 0, or B64_ROUTE_SESSION | skill << 8 | GAME_SESSION_* flags
 * (skill 0..4; not in a front-end scene): game_session(skill, flags) once
 * after game_init. A trace (flags 0) has 1..128 runs and no events; a
 * play scene has 1..20000 ticks and 0..4096 events (an event's last word
 * may be 1: a picture of the frame drawn on its tick), and 0..2720 runs:
 * with runs its game input comes from them (the pad and the events' pad
 * fields are not used); without runs, flag 32 makes the events scripted
 * input in place of the pad, and without flag 32 the events are pictures
 * only (pad fields 0) and the game reads the pad; a front-end scene has
 * no runs. Then the runs of game input, 24 bytes
 * each: ticks BE32 (1..600 in a trace, 1..20000 in a play scene),
 * forward BE16, strafe BE16, turn BE32, look BE32, buttons BE32 (GAME_IN_*),
 * weapon u8, 3 bytes 0. Game tick 1 takes the first run's input, each run
 * holds for its ticks, ticks after the last run get zero input. Then the
 * events as in version 1.
 * Game block flag 128 (PACKETS, a trace or play scene with runs, not a
 * front-end scene): every run is a packet run, the game's own per-tick
 * input packet replayed tick for tick (docs/specs/sw-sim.md 2.2 `Recorded
 * packets`): ticks BE32 as above, packet byte count u8
 * (B64_ROUTE_PACKET_BYTES, 10), the packet in its portable form (sw-sim.md
 * 2.1: vel i16 LE, svel i16 LE, angvel i8, aimvel i8, bits i32 LE), then
 * zero bytes to 24. Route ticks are game ticks, one packet each.
 * b64_route_game_input gives a packet run's tick packet_bytes and packet[]
 * and every other field 0; a tick after the last run gets packet_bytes 10
 * and a zero packet. A packet route on a game whose declared packet_bytes
 * (b64/game.h game_decl_t) is not the run's count is fatal there.
 * Game block flag 64 (MATCH, local multiplayer): an 80-byte match block
 * follows the game block, before the runs, 20 words: 0..12 the
 * game_match_t of the scene in member order (mode, players, episode,
 * level, skill, monsters, weapons, items, respawn, friendly_fire, keys,
 * frag_limit, time_limit_ticks; b64/game.h), 13 the scene's connected pads
 * (bit k: port k, 1..15, every playing player's port among them), 14..17
 * the input runs of players 0..3 (their sum is the run count; player 0's
 * runs first), 18 drop_packs (0, 1), 19 zero. A trace or play scene has 1..4 players, each
 * with at least one run when the scene runs on runs (at most 2720 runs in
 * all, also for a trace), no session; game_new_match(match) replaces
 * game_session. A front-end scene's block has players 0 and every match
 * word 0: it gives the connected pads only. An event's last word carries
 * its pad port in bits 8..9 (B64_ROUTE_EVENT_PORT; the port's pad holds
 * until that port's next event), events ordered by tick then port, no two
 * for one tick and port; a port outside the connected pads is refused.
 * b64_route_open checks the block's layout (players at most 4, pads 1..15,
 * runs by player); the values (ranges, every player's pad connected, a
 * run each, word 18 0 or 1 (0 in a front-end scene), word 19 0) are checked with the match, in code unit split
 * (engine/render/split.h SPLIT_ROUTE), when the scene starts. */
/* SAVE_CUT, SAVE_CORRUPT: front-end scenes in test builds, the power-cut
 * and corrupted-byte controls of engine/save (engine/ui). CHECK: a test
 * build's failing check on the cart, in the form of a game's checks there
 * (one conditional trap: plat/n64/sys.c sys_test_probe). 9 (NET_RETIRED):
 * the milestone-1 link scene's, retired; the number stays reserved and
 * b64_route_open refuses it. */
/* NULL_LOAD, BAD_STORE, NET_FAULT, ASSERT: the fatal screen's planted faults
 * in test builds (plat/n64/sys.c sys_test_probe): a load through a null
 * pointer, a store to an unmapped address, a load from a bad address inside
 * code unit `net` (its test-only op 0x0F, engine/net/net_link.c), a failing
 * libdragon assertf (the assert path of plat/n64/fatal.c). */
/* LEVEL_END: front-end scenes in test builds (shipping builds refuse it):
 * after game tick 100 the driver ends the level as at the episode's last
 * exit, with the game's own level statistics (engine/ui/ui.c): the
 * level-end screen of any game without playing to its exit; it continues
 * to the title. */
enum { B64_PROBE_NONE, B64_PROBE_UNLOADED, B64_PROBE_POOL, B64_PROBE_HIGHMEM, B64_PROBE_HEAP, B64_PROBE_CLOCK_WRAP,
       B64_PROBE_SAVE_CUT, B64_PROBE_SAVE_CORRUPT, B64_PROBE_CHECK, B64_PROBE_NET_RETIRED,
       B64_PROBE_NULL_LOAD, B64_PROBE_BAD_STORE, B64_PROBE_NET_FAULT, B64_PROBE_ASSERT, B64_PROBE_LEVEL_END,
       B64_PROBE_COUNT };
typedef struct {
 const uint8_t *data;
 const char *map; /* NULL is the explicit no-map/card state. */
 uint32_t ticks, seed, count, next, probe, poses;
 uint32_t pads;   /* the events that replace the pad (scripted input); 0: the scene reads the pad */
 b64_input_t input;
 const char *game; /* version 3: the game the trace runs; NULL otherwise */
 uint32_t runs, play, events; /* events: byte offset of the first event */
 uint32_t front;  /* a play scene that starts at the front end (B64_ROUTE_GAME_FRONT) */
 uint32_t shot;   /* play scenes: the event applied on this tick asks for a picture */
 uint32_t start;  /* play scenes: a picture of the map start (B64_ROUTE_GAME_START) */
 uint32_t every;  /* play scenes: one frame per tick (B64_ROUTE_GAME_EVERY) */
 uint32_t session; /* the game block's session word (0: none) */
 uint32_t hash_every; /* game scenes: log the state hash on every Nth tick; 0: on the last only */
 /* MATCH: the match block, NULL without; its players (0 in a front-end
  * scene), connected pads, each player's first run and run count; the
  * pads the events have set so far, by port (`input` is port 0's). */
 const uint8_t *match;
 uint32_t players, pad_mask, run_first[B64_ROUTE_PORTS], run_count[B64_ROUTE_PORTS];
 b64_input_t inputs[B64_ROUTE_PORTS];
} b64_route_t;
typedef struct { uint32_t tick; int32_t x, y, z, ang_q16, horiz_q16, sect; uint32_t flags; } b64_pose_t;
int b64_route_open(b64_route_t *route, const uint8_t *data, uint32_t size);
/* A route read from the ROM (B64_ROUTE_EMBED): its reads and the ticks that
 * waited for one, as a log line; nothing for a route in memory. */
void b64_route_report(void);
/* The events of scene tick `tick` applied: port 0's pad (every port's in
 * `inputs`); `shot` set when one of them asks for a picture. */
b64_input_t b64_route_tick(b64_route_t *route, uint32_t tick);
/* Whether the scene keeps running after its ticks: a play scene on the pad
 * (no pad events, no input runs) outside the test harness is the game.
 * Under the harness (`harness` nonzero) every scene ends. */
int b64_route_endless(const b64_route_t *route, int harness);
void b64_route_pose(const b64_route_t *route, uint32_t index, b64_pose_t *out);
/* Version 3: player `player`'s game input of game tick `tick` (1..ticks;
 * 0 has none); without a match block only player 0 has runs. */
void b64_route_game_input(const b64_route_t *route, uint32_t player, uint32_t tick, game_input_t *out);
/* A scene that names a map requires this hook from a linked loader module;
 * the dispatcher checks for it and fails closed, naming the map. */
void b64_scene_load(const char *map);
void b64_scene_begin(const b64_route_t *route);
/* A game trace scene (engine/test/trace.c): boot the game, load the map,
 * start it and log the state hash; then game tick `tick` (1, 2, ...: a
 * route's times and ticks count game ticks; b64_scene_tick runs one per
 * scene tick, or a real-time play scene the game's rate schedule).
 * Returns 1 when the game stopped after the tick (the map then loaded
 * again or changed). */
void b64_trace_begin(const b64_route_t *route);
int b64_trace_tick(const b64_route_t *route, uint32_t tick);
/* A front-end scene (engine/ui/ui.c): begin in loading state, then one call
 * per scene tick. */
void b64_front_begin(const b64_route_t *route);
void b64_front_tick(const b64_route_t *route, uint32_t tick);
/* Called by the common 30 Hz engine tick. */
void b64_scene_tick(void);
/* 1 from the engine tick that ran the scene's last tick on (its route's
 * ticks: game ticks in a game scene that is not a front-end one, scene
 * ticks otherwise). */
int b64_scene_ended(void);
/* Finish the explicit clock-wrap test; ordinary scenes have no clock rebase. */
void b64_scene_clock_report(void);
#endif
