/* SPDX-License-Identifier: MIT */
/* Server bots (docs/specs/blood-bots.md; host only, linked into b64-server
 * and b64-host, never the cart or the PC client). graph.c: the probed walk
 * graph (3), its cache, path search and straight-line checks; brain.c:
 * senses and memory (5), goal choice and GOAP planning (4), executors, the
 * combat layer and the statistics. The server's slots and options are
 * engine/net/qws_bot.c. Bots use only their own random numbers and what
 * they perceive; nothing here writes game or world state. */
#ifndef B64_ENGINE_BOT_H
#define B64_ENGINE_BOT_H
#include <stdint.h>
#include "b64/build.h"
#include "b64/game.h"

#define BG_VERSION 18u
#define BG_NODES_MAX 32768
#define BG_PATH_MAX 512

/* The game's bot interface, weak: a host build without a game (or with a
 * game that lacks it) links; qws_bot_options refuses to start bots then. */
extern void game_bot_body(game_bot_body_t *out) __attribute__((weak));
extern int32_t game_bot_probe(const game_bot_pose_t *from, const game_input_t *cmds, int32_t ticks, game_bot_pose_t *to)
 __attribute__((weak));
extern int32_t game_bot_movers(game_bot_mover_t *out, int32_t max) __attribute__((weak));
extern void game_bot_mover_set(int32_t index, int32_t state) __attribute__((weak));
extern int32_t game_bot_items(game_bot_item_t *out, int32_t max) __attribute__((weak));
extern int32_t game_bot_spawns(game_bot_pose_t *out, int32_t max) __attribute__((weak));
extern int32_t game_bot_item_value(int32_t player, int32_t item) __attribute__((weak));
extern void game_bot_self(int32_t player, game_bot_self_t *out) __attribute__((weak));
extern void game_bot_weapon(int32_t weapon, int32_t alt, game_bot_weapon_t *out) __attribute__((weak));
extern const game_bot_action_t *game_bot_actions(int32_t *count) __attribute__((weak));
extern const game_bot_goal_t *game_bot_goals(int32_t *count) __attribute__((weak));
extern uint64_t game_bot_facts(int32_t player, const game_bot_view_t *view) __attribute__((weak));
extern void game_bot_scores(int32_t player, const game_bot_view_t *view, uint64_t facts, int32_t *scores) __attribute__((weak));
extern void game_match_stats(game_match_stats_t *out) __attribute__((weak));
extern uint64_t game_state_hash(void) __attribute__((weak));
extern int32_t game_net_player_sprite(int32_t player) __attribute__((weak));
extern int32_t game_net_player_angle(int32_t player) __attribute__((weak));
extern int32_t game_net_player_alive(int32_t player) __attribute__((weak));

/* node flags */
enum { BGN_WATER = 1, BGN_CROUCH = 2, BGN_SPAWN = 4, BGN_ITEM = 8, BGN_MOVING = 16 };
/* edge kinds: the controller that crosses it (bg_steer). CROSS: through a
 * sliding, rotating or path sector (spec 6.2, moving ground), made from
 * geometry, not a probe; the bot probes it live when it gets there and
 * operates the mover if the way is shut. SWIM: straight up out of water
 * whose surface is a linked sector elsewhere (the body comes out there).
 * LEAP: a running jump over a gap (the jump at the lip, where the floor
 * ahead drops). DIVE: down through a floor linked to water elsewhere. */
enum { BGK_RUN, BGK_JUMP, BGK_CROUCH, BGK_TELE, BGK_RIDE, BGK_CROSS, BGK_SWIM, BGK_LEAP, BGK_DIVE };
/* edge flags (spec 3.2) */
enum { BGE_JUMP = 1, BGE_CROUCH = 2, BGE_WATER = 4, BGE_DROP = 8, BGE_HAZARD = 16, BGE_MOVING = 32, BGE_TELE = 64,
       BGE_RIDE = 128 };

typedef struct {
 int32_t x, y, z;        /* feet, a settled standing pose */
 int16_t sector, mover;  /* mover: exists only with that mover in state mstate, -1 none */
 uint8_t flags, mstate;
 uint16_t nedge;
 uint32_t edge0;
 int32_t air;            /* WATER: ticks to the nearest node in air (path limit), else 0 */
} bg_node_t;
typedef struct {
 int32_t to;
 uint16_t ticks;         /* the probe's ticks */
 uint8_t kind, flags;
 int16_t mover;          /* condition: mover in state mstate, -1 none */
 uint8_t mstate, damage; /* health lost crossing (hazard cost) */
} bg_edge_t;

typedef struct {
 game_bot_body_t body;
 int32_t nodes, edges;
 bg_node_t *node;
 bg_edge_t *edge;
 int32_t movers;
 game_bot_mover_t *mover;
 /* SLIDE and ROTATE movers: one wall's point of the sector (a slide's
  * first wall; a rotating door's wall that moves farthest) in end states 0
  * and 1, `ok` when game_bot_mover_set moves it (then the mover is probed
  * in both states like a door, and a SLIDE ridden like a lift; else it is
  * crossed as moving ground) */
 struct { int32_t x[2], y[2]; int32_t ok, wall; } *slide;
 int16_t *sector_mover;  /* [numsectors]: mover index or -1 */
 /* [movers]: for a mover that comes back by itself and that only switches
  * elsewhere move, the path in ticks from its nearest switch to a way that
  * needs it moved (-1 others); late: longer than its travel and stay, so
  * those ways are not taken */
 int32_t *mover_reach;
 uint8_t *mover_late;
 /* [movers]: 1 for a mover only switches move when none of its switches
  * is in a body's USE reach at a point the starts reach without it (a
  * switch behind its own door; one hung high and shot): no bot input
  * operates it (computed at load) */
 uint8_t *mover_shut;
 int32_t items, spawns;
 game_bot_item_t *item;  /* the map's item spawns at build time */
 int32_t *item_node;     /* [items]: node standing at the item, -1 none */
 game_bot_pose_t *spawn;
 int32_t *spawn_node;
 /* calibration (units per tick, 16.16 velocity scale) */
 int32_t vmax, brake, vel_q16;
 /* the spatial grid over nodes */
 int32_t gx0, gy0, gw, gh;
 int32_t *cell0, *cell_node;
 /* per edge: the cost when nothing in the world can change it, or -2 when
  * bg_edge_cost must look (movers, water) */
 int32_t *ecost;
 int teleports;
 uint32_t build_ms, load_ms, probes, probe_ticks;
 int cached;
 uint32_t reach_classes;  /* bit per item class with an item a start reaches (at the map's start) */
} bg_graph_t;
extern bg_graph_t bg;

/* Builds (or loads from cache_dir, keyed by map name, the map file's CRC,
 * BG_VERSION and the body) the graph of the map just started. Needs a live
 * player body (a bot slot). sys_error when the world state hash differs
 * after building. */
void bg_prepare(const char *map, uint32_t map_crc, const char *cache_dir);
void bg_free(void);
/* Nearest node a body at x, y, z in `sector` can walk to straight; -1 none. */
int32_t bg_nearest(int32_t x, int32_t y, int32_t z, int16_t sector);
/* Mover m's current state: 0 or 1, -1 between. */
int bg_mover_state(int32_t m);
/* A sliding or rotating mover that game_bot_mover_set does not move (it
 * turns or slides by nothing): its sector is ground that stays, crossed
 * as it is (no switch helps). */
int bg_mover_stays(int32_t m);
/* How far mover m's floor has moved sideways from where it is in state
 * `st` (a SLIDE carrying a body; 0 for the others). */
void bg_mover_shift(int32_t m, int st, int32_t *dx, int32_t *dy);
/* Edge usable now: returns its cost in ticks, or -1. `open` set when the
 * edge needs its mover operated first. */
int32_t bg_edge_cost(const bg_edge_t *e, int *open);
/* A live probe (game_bot_probe) from a standing body at x, y, z toward
 * node `to` by controller `kind` (BGK_RUN or BGK_JUMP): 1 when it arrives.
 * At most 40 ticks of the game's movement. */
int bg_probe_live(int32_t x, int32_t y, int32_t z, int16_t sector, int32_t to, int kind);
/* The edge a -> b, NULL none. */
const bg_edge_t *bg_edge_between(int32_t a, int32_t b);
/* Where to operate mover m from (x,y) by its rank-th nearest switch (0 the
 * nearest; each place once): a point to reach (x, y, sector) and whether
 * to press USE there (else entering the sector does it); `here`: at the
 * mover itself. 0 when no bot input operates it (wait), or no switch of
 * that rank. */
typedef struct { int32_t x, y; int16_t sector; int use, here; } bg_trigger_t;
int bg_trigger_point(int32_t m, int32_t x, int32_t y, int rank, bg_trigger_t *out);
/* Straight walk from (x0,y0) to (x1,y1) in `sector` on one floor: no wall,
 * step, low ceiling, wall corner or blocking sprite (not a player) in a
 * body's width. */
int bg_clear(int32_t x0, int32_t y0, int32_t z0, int16_t sector, int32_t x1, int32_t y1, int32_t z1);
/* Input fw, st (game_input_t forward and strafe) given by a body at x, y, z
 * facing `face` heads for a drop deeper than fall_safe (a ledge over a
 * pit) within a body's stopping distance: 1, else 0. */
int bg_input_drops(int32_t x, int32_t y, int32_t z, int16_t sector, int32_t face, int32_t fw, int32_t st);
/* The usercmd that moves a body at `p` (velocity v units/tick in 16.16,
 * facing `face`, 2048 units) toward (tx,ty,tz) by edge kind `kind`;
 * `stop` brakes to stand there. */
void bg_steer(const game_bot_pose_t *p, int32_t vx, int32_t vy, int32_t face, int32_t tx, int32_t ty, int32_t tz,
              int kind, int stop, int blocked, game_input_t *out);

/* Path search state (a bucket queue over integer tick costs), one per use. */
#define BG_BUCKETS 4096
typedef struct {
 int32_t *g, *parent, *bhead, *qnode, *qnext, *qkey; uint32_t *seen, *closed; uint32_t stamp;
 int32_t qcap;
 /* edges (indexes into bg.edge) this search leaves out: a bot's ways that
  * failed it lately */
 const int32_t *blocked; int32_t nblocked;
 /* movers this search does not count on operating (they stayed shut) */
 const int32_t *blocked_movers; int32_t nblocked_movers;
 /* the way to mover sw_mover's switch (bg_search_begin_switch), -1 other
  * searches: no edge that needs sw_mover moved, nor one past a mover
  * that only a switch elsewhere moves */
 int32_t sw_mover;
 /* a search in progress (bg_search_begin / bg_search_run) */
 int32_t to, limit, cur, qn, pending; int running, found;
} bg_search_t;
void bg_search_alloc(bg_search_t *s);
void bg_search_free(bg_search_t *s);
/* A* to `to` (or Dijkstra over the graph when to < 0, up to cost `limit`,
 * 0 none) from `from`, run in steps: bg_search_run expands at most
 * *budget nodes, takes what it used from *budget, and returns 1 when the
 * search ended. */
void bg_search_begin(bg_search_t *s, int32_t from, int32_t to, int32_t limit);
void bg_search_begin_switch(bg_search_t *s, int32_t from, int32_t to, int32_t m);
int bg_search_run(bg_search_t *s, int32_t *budget);
/* The path of an ended A* (from first), count; -1 when it did not reach. */
int32_t bg_search_path(const bg_search_t *s, int32_t *path, int32_t max, int32_t *cost);
/* A* from `from` to `to`: node list into path (from first), count, -1 none. */
int32_t bg_path(bg_search_t *s, int32_t from, int32_t to, int32_t *path, int32_t max, int32_t *cost);
/* Dijkstra from `from` over the whole graph: s->g[n] (ticks, -1 unreached
 * via seen stamp), s->parent. */
void bg_flood(bg_search_t *s, int32_t from, int32_t limit);
int32_t bg_flood_cost(const bg_search_t *s, int32_t n);
/* Path from the flood's root to n, from the root first. */
int32_t bg_flood_path(const bg_search_t *s, int32_t n, int32_t *path, int32_t max);
/* --bot-check: reachability of every spawn and item from every spawn. */
int bg_check(const char *map);
#define BG_FALL_DAMAGE_MAX 10

/* brain.c */
#define BOT_MAX GAME_NET_PLAYERS_MAX
/* At each map start, after bg_prepare: `count` player slots. */
void bot_reset_map(int32_t count);
void bot_begin(int32_t slot, int32_t skill, uint32_t seed);
void bot_end(int32_t slot);
void bot_think(int32_t slot, uint32_t tick, game_input_t *out);
/* A sound of the last tick at x, y, z (Build units) with relVol `rel`. */
void bot_hear(int32_t x, int32_t y, int32_t z, int32_t rel);
/* After every game tick: pickups, stuck watch. */
void bot_after_tick(uint32_t tick);
typedef struct {
 uint32_t replans, path_replans, goals_dropped, stuck5, stuck_max_ticks, think_us_max, ticks;
 uint64_t think_us_sum;
 uint32_t pickups[9];
 uint32_t sought[9];                 /* plans started for an item, by class */
 uint32_t pack_sought;               /* pack pickups by a bot whose plan was going for that pack */
 uint32_t aim_unknown, path_unknown; /* fairness: actions toward a player never perceived */
 uint32_t belief_fixed;              /* fairness: start beliefs (an item there since the map start) seen wrong,
                                        the item taken by a player the bot never perceived */
 uint32_t belief_again;              /* plans for such a spawn again before its respawn could pass (0) */
 uint32_t us_sense, us_think, us_exec;  /* worst tick per phase */
 uint32_t perceived_mask;            /* players it ever saw or heard (identity by sight only) */
} bot_stats_t;
void bot_stats(int32_t slot, bot_stats_t *out);
/* The fairness test (spec 8.6): slot `statue` plays no input. */
void bot_set_statue(int32_t slot);
#endif
