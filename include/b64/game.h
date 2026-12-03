/* SPDX-License-Identifier: MIT */
#ifndef B64_GAME_H
#define B64_GAME_H
#include <stdint.h>
#include "b64/build.h"
/* What the engine calls in the game (docs/architecture.md section 8). The
 * game tree defines every function below; the engine reaches them only from
 * a scene that asks for a game (engine/test/trace.c), so a build without a
 * game links and fails closed, naming the missing game, when such a scene
 * runs. With b64/build.h and b64/eng.h this is the whole interface. */

/* Players of a local match (docs/architecture.md D23): one pad each. */
#define GAME_PLAYERS_MAX 4

/* One tick's player input (30 Hz). */
typedef struct {
 int16_t forward;  /* -2048..2048, forward positive */
 int16_t strafe;   /* -2048..2048, positive = to the player's left */
 int32_t turn;     /* angle change this tick, 16.16 angle units */
 int32_t look;     /* look up/down request this tick, 16.16 */
 uint32_t buttons; /* GAME_IN_* held this tick */
 uint8_t weapon;   /* 0 = no request, else the weapon number */
} game_input_t;
#define GAME_IN_JUMP        (1u << 0)
#define GAME_IN_CROUCH      (1u << 1)
#define GAME_IN_FIRE        (1u << 2)
#define GAME_IN_ALTFIRE     (1u << 3)
#define GAME_IN_USE         (1u << 4)
#define GAME_IN_RUN         (1u << 5)
#define GAME_IN_LOOKUP      (1u << 6)
#define GAME_IN_LOOKDOWN    (1u << 7)
#define GAME_IN_LOOKCENTER  (1u << 8)
#define GAME_IN_NEXTWEAPON  (1u << 9)
#define GAME_IN_PREVWEAPON  (1u << 10)
#define GAME_IN_HOLSTER     (1u << 11)
#define GAME_IN_NEXTITEM    (1u << 12)
#define GAME_IN_PREVITEM    (1u << 13)
#define GAME_IN_USEITEM     (1u << 14)
#define GAME_IN_SPIN180     (1u << 15)
#define GAME_IN_BEASTVISION (1u << 16)
#define GAME_IN_CRYSTALBALL (1u << 17)
#define GAME_IN_JUMPBOOTS   (1u << 18)
#define GAME_IN_MEDKIT      (1u << 19)
#define GAME_IN_PAUSE       (1u << 20)
#define GAME_IN_RESTART     (1u << 21)
#define GAME_IN_LASTWEAPON  (1u << 22)

/* The loaded map as the game sees it, filled by the engine from the map
 * pack's core header and its game records section (docs/formats/n64-map.md
 * sections 1 and 5). The world tables themselves are bound through
 * b64/build.h before game_map_start. The record arrays are the source
 * file's bit layout (60, 24 and 56 bytes per record); the k-th record
 * belongs to the k-th owner (sector, wall, sprite in index order) whose
 * `extra` is > 0. They live in map storage until the next map load. */
typedef struct {
 uint32_t version;   /* source map version word: 0x0603 or 0x0700 */
 uint32_t mark;      /* the source header's mark word */
 int32_t revision;   /* the source header's revision */
 uint32_t crc;       /* CRC-32 stored at the end of the source file */
 int32_t startx, starty, startz;
 int16_t startang, startsect;
 int32_t visibility;
 int16_t pskybits;
 uint8_t parallaxtype;
 const uint8_t *xsector, *xwall, *xsprite;
 uint32_t xsector_count, xwall_count, xsprite_count;
 uint32_t xsprite_growth; /* extension records the game may add beyond the file's */
 char name[16];           /* the pack's name of the map, lower case, NUL-terminated (e.g. "e1m1") */
} game_map_t;

/* Why the game stopped the level (game_stop_info), polled after every
 * game_tick. RESTART: the engine loads the same map again; EXIT_NORMAL and
 * EXIT_SECRET: the map `next_map` names (NUL-terminated, any letter case,
 * e.g. "E1M2"); EPISODE_END: the scene's first map for now. Then
 * game_map_start, which clears the stop. MATCH_END (a match's frag or time
 * limit, BloodBath and teams): the front end shows the match-end screen
 * (game_match_stats), then on START calls game_new_match with the same
 * settings and loads the match's map again (no rotation, D23); a scene
 * loads `next_map` (the same map). */
enum { GAME_STOP_NONE, GAME_STOP_EXIT_NORMAL, GAME_STOP_EXIT_SECRET, GAME_STOP_RESTART, GAME_STOP_EPISODE_END,
       GAME_STOP_MATCH_END };
typedef struct { int32_t reason, next_episode, next_level; char next_map[16]; } game_stop_t;

/* Once at boot, after the pools exist and the resident resources of
 * eng_res are loaded. */
void game_init(void);
/* A scripted session's settings (the oracle's long sessions,
 * docs/specs/oracle-fixtures.md sections 12 and 14): once after game_init,
 * before the first game_map_start. `skill` 0..4. GOD: god mode and the
 * gifts (every weapon, every ammunition type at its maximum, all armours)
 * right after each game_map_start, before game tick 1; GIVE1800: the gifts
 * again before ticks 1801, 3601, ... counted from that map start (with GOD
 * only); NOEXIT: a level exit is counted and the map continues
 * (game_stop_info reports GAME_STOP_NONE for it). A scene without a session
 * never calls it. */
#define GAME_SESSION_GOD      (1u << 0)
#define GAME_SESSION_GIVE1800 (1u << 1)
#define GAME_SESSION_NOEXIT   (1u << 2)
void game_session(int32_t skill, uint32_t flags);
/* A local match (D23). `players` 1..GAME_PLAYERS_MAX, player i on pad i.
 * monsters 0 none, 1 normal, 2 respawn; weapons 0 no respawn, 1 permanent,
 * 2 respawn, 3 markers; items 0 no respawn, 1 respawn, 2 markers; respawn
 * 0 random places, 1 near weapons, 2 away from enemies; friendly_fire 0/1;
 * keys 0 lost on death, 1 kept, 2 shared; frag_limit 0 none (BloodBath,
 * teams); time_limit_ticks 0 none (30 Hz ticks). */
enum { GAME_MODE_SP, GAME_MODE_COOP, GAME_MODE_BLOODBATH, GAME_MODE_TEAMS };
typedef struct {
 int32_t mode, players, episode, level, skill;
 int32_t monsters, weapons, items, respawn, friendly_fire, keys;
 int32_t frag_limit, time_limit_ticks;
} game_match_t;
/* Once after game_init, before the match's first game_map_start, in place
 * of game_new (the front end) or game_session (a scene; a scene never
 * gives both). The front end then loads game_level_map(episode, level);
 * a scene loads its route's map. Either way game_map_start finds the level
 * by the map's name, in every mode. Also starts a new match (scores reset)
 * after GAME_STOP_MATCH_END. */
void game_new_match(const game_match_t *match);
/* After b64_map_load has bound the map's world tables. */
void game_map_start(const game_map_t *map);
/* One 30 Hz simulation tick: input[i] is player i's input, `count` the
 * match's players (1 in single player). A pad that is not connected gives
 * a zero input. */
void game_tick(const game_input_t *input, int32_t count);
/* Portable (member-wise, byte-order free) hash of the whole game state and
 * the world tables: equal on host and cart for equal state. */
uint64_t game_state_hash(void);
/* Bytes needed; more than `capacity` means nothing usable was written. In
 * a match the game refuses with 0xFFFFFFFF (the front end offers saving
 * only in single player). */
uint32_t game_save(uint8_t *buffer, uint32_t capacity);
/* 0 = loaded. */
int game_load(const uint8_t *buffer, uint32_t bytes);
void game_stop_info(game_stop_t *out);

/* The camera of a drawn frame (docs/specs/blood-view.md 1.2). */
typedef struct {
 int32_t x, y, z;         /* the eye */
 int32_t ang_q16;         /* Build angle, 16.16 */
 int32_t horiz_q16;       /* 16.16; 100 puts the horizon in the middle */
 int32_t sect;
 int32_t visibility;      /* the frame's global visibility */
 int32_t clock;           /* 1/120 s, for tile animation */
 int32_t tilt;            /* roll of the 3D view in angle units (blood-view.md 1.5) */
 int32_t palette;         /* base palette (4.2): 0 normal, 1 water, 2 beast, 3 goo, 4 = 0 */
 uint8_t tint_r, tint_g, tint_b, tint_a; /* full-screen tint over 3D and 2D (4.4), a = 0 none */
 int32_t player;          /* the view's player (0 in single player) */
 int32_t layout;          /* GAME_LAYOUT_* of the view's viewport */
} game_view_t;
/* Viewports (D23): FULL 320x240 (single player); HALF 320x120, two
 * players top (0) and bottom (1); QUARTER 160x120, players 0..3 left to
 * right, top to bottom. The view's 3D picture: HALF is the full view's
 * middle rows (same horizontal field, horizon at the viewport's middle for
 * horiz 100); QUARTER is the full view at half scale. */
enum { GAME_LAYOUT_FULL, GAME_LAYOUT_HALF, GAME_LAYOUT_QUARTER };
/* Once per view per drawn frame, after that frame's game_ticks: player
 * `player`'s camera for a viewport of `layout`; `out->player` and
 * `out->layout` are set to them. Then that view's game_view_sprites and
 * game_draw_2d, before the next view's game_view. */
void game_view(int32_t player, int32_t layout, game_view_t *out);
/* After the renderer collected the frame's sprites as copies (tsprite,
 * `owner` = the source sprite's index), before it draws them: the game may
 * change the copies (picnum, cstat including 0x8000 = not drawn, shade,
 * pal, repeats, position, offsets) and append copies up to `capacity`.
 * Returns the new count (0..capacity). Called once per view, also for the
 * views through linked surfaces; `view->player` and `view->layout` are the
 * drawn view's. */
int32_t game_view_sprites(spritetype *tsprite, int32_t count, int32_t capacity, const game_view_t *view);
/* After the 3D view of the frame, in the same frame: the 2D layer through
 * eng_rotatesprite (weapon, crosshair, status bar, messages), in the view's
 * own 2D space (b64/eng.h eng_rotatesprite). */
void game_draw_2d(const game_view_t *view);

/* Front end and saves (M5, engine/ui and engine/save). */
typedef struct {
 int32_t kills, total_kills;
 int32_t secrets, total_secrets, super_secrets;
 int32_t time_ticks, par_ticks;
} game_level_stats_t;
/* Streams the save through `sink` in pieces; returns the total bytes. */
uint32_t game_save_sink(void (*sink)(const uint8_t *bytes, uint32_t count, void *ctx), void *ctx);
void game_new(int32_t episode, int32_t skill);
int32_t game_episode_count(void);
const char *game_episode_title(int32_t episode);
/* GAME_EP_*: BLOODBATH_ONLY, an episode of BloodBath maps (offered for
 * BloodBath and teams only, not in single player or co-op). */
#define GAME_EP_BLOODBATH_ONLY 1u
int32_t game_episode_flags(int32_t episode);
const char *game_episode_first_map(int32_t episode);
int32_t game_level_count(int32_t episode);
const char *game_level_map(int32_t episode, int32_t level);
const char *game_level_title(int32_t episode, int32_t level);
int32_t game_skill_count(void);
const char *game_skill_name(int32_t skill);
void game_level_stats(game_level_stats_t *out);
/* The match so far (match-end screen, front end): frags per player,
 * frag_info[killer][victim], team scores (teams), the match's ticks, kills
 * of monsters (co-op), deaths per player. Entries past `players` are 0. */
typedef struct {
 int32_t players, mode;
 int32_t frags[8];
 int32_t frag_info[8][8];
 int32_t team_score[2];
 int32_t time_ticks;
 int32_t kills, deaths[8];
} game_match_stats_t;
void game_match_stats(game_match_stats_t *out);
#endif
