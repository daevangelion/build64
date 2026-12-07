/* SPDX-License-Identifier: MIT */
#ifndef B64_GAME_H
#define B64_GAME_H
#include <stdint.h>
#include "b64/build.h"
/* B64_SW and B64_TILE_VIEWS come from the build (engine/test/module.mk):
 * an object compiled without them would silently drop or keep the
 * Shadow Warrior paths. */
#if !defined(B64_SW) || !defined(B64_TILE_VIEWS)
#error "B64_SW and B64_TILE_VIEWS are set by engine/test/module.mk (COMMON)"
#endif
#if B64_TILE_VIEWS && !B64_SW
#error "B64_TILE_VIEWS needs B64_SW (the tile views use the game view's surface overrides)"
#endif
/* What the engine calls in the game (docs/architecture.md section 8). The
 * game tree defines every function below; the engine reaches them only from
 * a scene that asks for a game (engine/test/trace.c), so a build without a
 * game links and fails closed, naming the missing game, when such a scene
 * runs. With b64/build.h and b64/eng.h this is the whole interface. */

/* Players of a local match (docs/architecture.md D23): one pad each. */
#define GAME_PLAYERS_MAX 4

/* What the game declares, once at boot, before game_init; the engine never
 * asks again (docs/specs/sw-sim.md 1.1). tick_hz 30 or 40 (anything else is
 * fatal at boot): engine ticks stay 30 Hz and run floor(n x tick_hz / 30)
 * game ticks by engine tick n (1, 1, 2 at 40 Hz). pad_layout GAME_PAD_*
 * selects the pad table (docs/controls.md). packet_bytes: bytes of the
 * game's own per-tick input packet (game_input_t.packet), 0 none, at most
 * GAME_PACKET_MAX. A game tree that does not define game_declare is
 * declared as Blood: 30, GAME_PAD_BLOOD, 0. Duke Nukem 3D declares 30,
 * GAME_PAD_DUKE, 10 (docs/specs/duke-sim.md 1.1). */
enum { GAME_PAD_BLOOD, GAME_PAD_SW, GAME_PAD_DUKE };
#define GAME_PACKET_MAX 16
typedef struct {
 uint32_t tick_hz;      /* game ticks per second: 30 Blood and Duke Nukem 3D, 40 Shadow Warrior */
 uint32_t pad_layout;   /* GAME_PAD_* */
 uint32_t packet_bytes; /* bytes of the game's own per-tick input packet, 0 none */
 /* Tile numbers the game indexes in gotpic, picanm, tilesiz: 0 = the tile
  * set's count (Blood; Duke Nukem 3D, whose set holds the five run-time
  * tiles 5,120-5,124 as empty entries: duke-sim.md 3.3); Shadow Warrior
  * 6144 (sw-sim.md 5.2). The engine binds max(this, the set's count); the
  * extra entries are 0 x 0, no animation. At most 32256. A tile whose
  * picture is empty (cooked empty, or past the set) draws nothing at any
  * size the game writes into tilesiz. */
 uint32_t tile_numbers;
 /* The game's own save unit (docs/architecture.md 6): a game unit the game
  * runs (eng_code_run) only from its save services, beside the engine's
  * `save`; NULL none (Blood). A string in resident rodata. Each map
  * start's pause guard counts it with `save` in single player, as
  * tools/cook/codefit.py does; an engine or unknown unit is fatal there,
  * and so is running it in a match or online or naming it in a closure. */
 const char *save_unit;
 /* The CROSSHAIR option's default (docs/specs/sw-view.md 11; the front
  * end's row, b64/eng.h eng_crosshair): 0 off (Blood), 1 on (Shadow
  * Warrior). A settings record written before the option takes it. */
 uint32_t crosshair;
 /* The game's play units (docs/architecture.md 6): the game units its
  * closure (eng_code_units) names at every map start, whatever the map and
  * the mode, the online client's thin start included: space-separated
  * names in resident rodata, NULL none (Blood, Shadow Warrior; Duke Nukem
  * 3D "view"). The engine checks that each is loaded when a map start
  * ends (fatal otherwise); b64-host --units lists them and
  * tools/cook/codefit.py counts their pages in the online client's rows. */
 const char *play_units;
} game_decl_t;
void game_declare(game_decl_t *out);

/* One game tick's player input. Of two game ticks run in one engine tick
 * both get the engine tick's held buttons and analog values; the press
 * actions of the pad table (docs/controls.md) go to the first only. */
typedef struct {
 int16_t forward;  /* -2048..2048, forward positive */
 int16_t strafe;   /* -2048..2048, positive = to the player's left */
 int32_t turn;     /* angle change this tick, 16.16 angle units */
 int32_t look;     /* look up/down request this tick, 16.16 */
 uint32_t buttons; /* GAME_IN_* held this tick */
 uint8_t weapon;   /* 0 = no request, else the weapon number */
 uint8_t item;     /* inventory hot key request: 0 none, else 1 + the game's item number */
 /* 0, or game_decl_t.packet_bytes: packet[] is the game's own packet for
  * this tick (a replayed recording), used unchanged; the game then ignores
  * every other field. Never non-zero for a game that declares 0. */
 uint8_t packet_bytes;
 uint8_t packet[GAME_PACKET_MAX];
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
#define GAME_IN_AIMUP       (1u << 23)
#define GAME_IN_AIMDOWN     (1u << 24)
#define GAME_IN_CRAWLLOCK   (1u << 25)
#define GAME_IN_RUNLOCK     (1u << 26)
#define GAME_IN_WEAPONMODE  (1u << 27)  /* the current weapon's number again */
#define GAME_IN_LOOKLEFT    (1u << 28)  /* Duke Nukem 3D (duke-sim.md 2.3) */
#define GAME_IN_LOOKRIGHT   (1u << 29)
#define GAME_IN_QUICKKICK   (1u << 30)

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
/* cutscene (Shadow Warrior builds only, B64_SW): the animation the level
 * end plays (docs/specs/sw-audio.md 7.1): 0 none, 1 serpent, 2 sumo, 3
 * Zilla. On a stop of EXIT_NORMAL, EXIT_SECRET or EPISODE_END that names
 * one, the front end fades the last game picture to black (32 steps of
 * 5/120 s), calls game_cutscene(cutscene), plays it when the game started
 * it, then shows the statistics screen. */
typedef struct {
 int32_t reason, next_episode, next_level; char next_map[16];
#if B64_SW
 int8_t cutscene;
#endif
} game_stop_t;
#if B64_SW
/* A cutscene (docs/specs/sw-audio.md 7): the front end asks for animation
 * 0 once at boot, before the title screen, and for game_stop_t.cutscene
 * after a level end's fade. The game starts it (eng_cut_start with its
 * holds, skip buttons, brightness ramp and cues; its own sound changes)
 * and returns 0, or returns -1 for none: the title or the statistics then
 * follow at once. The front end ticks it (eng_cut_tick, with the buttons
 * that went down) and presents it (eng_cut_present) once per 30 Hz engine
 * tick, in place of its own frame, until it ends. The engine's weak
 * definition returns -1 (no cutscene). */
int32_t game_cutscene(int32_t anim);
/* Once when a cutscene game_cutscene started has ended (played out or
 * skipped: eng_cut_tick returned 0), before the title or the statistics
 * screen: the game starts what follows it (the level-end music). The
 * engine's weak definition does nothing. */
void game_cutscene_end(int32_t anim);
#endif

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
 * teams); time_limit_ticks 0 none (30 Hz ticks); drop_packs 0 off, 1 on (a
 * dead player's kit drops as one pickup, docs/specs/blood-droppack.md;
 * ignored in single player). */
enum { GAME_MODE_SP, GAME_MODE_COOP, GAME_MODE_BLOODBATH, GAME_MODE_TEAMS };
typedef struct {
 int32_t mode, players, episode, level, skill;
 int32_t monsters, weapons, items, respawn, friendly_fire, keys;
 int32_t frag_limit, time_limit_ticks;
 int32_t drop_packs;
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
/* One simulation tick at the declared rate (game_decl_t.tick_hz): input[i]
 * is player i's input, `count` the match's players (1 in single player). A
 * pad that is not connected gives a zero input. */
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

/* Shadow Warrior's view (docs/specs/sw-view.md 3.6, 4.4, 5.4). Every field
 * below the camera's reads 0 = none, so a game that leaves them zero (Blood)
 * draws as before; the engine zeroes the struct before game_view. A build
 * without Shadow Warrior (B64_SW 0) has none of them. The engine draws the
 * tile views only with B64_TILE_VIEWS (off: no game uses them; a game's
 * tile_count is then ignored). */
/* game_view_t.pass: the view a game_view_sprites call serves, set by the
 * engine: the frame's own, the overlap view, a view through a linked
 * floor or ceiling (Blood), a mirror (reflected), a window, a tile view. */
enum { GAME_VIEW_MAIN, GAME_VIEW_OVERLAP, GAME_VIEW_LINK, GAME_VIEW_MIRROR, GAME_VIEW_WINDOW, GAME_VIEW_TILE };
/* game_view_t.over_side: no overlap view; a ceiling view (the other level
 * above, openings in ceilings); a floor view (below, openings in floors). */
enum { GAME_OVER_NONE, GAME_OVER_CEILING, GAME_OVER_FLOOR };
/* A floor or ceiling drawn otherwise than the tables say, in the views
 * `views` names; the engine never writes the tables for it. */
typedef struct {
 int16_t sector;
 uint8_t ceiling;              /* 0 floor, 1 ceiling */
 uint8_t views;                /* GAME_SURFACE_MAIN or GAME_SURFACE_ALL, with GAME_SURFACE_PAN */
 int16_t picnum;               /* -1: keep */
 uint16_t stat_set, stat_clear; /* drawn with (stat & ~stat_clear) | stat_set */
 /* With GAME_SURFACE_PAN in `views`: drawn with these x and y panning
  * (0..255), a parallaxed one's sky too (Duke Nukem 3D's moving clouds,
  * duke-view.md 6.3). */
 int16_t xpan, ypan;
} game_surface_t;
#define GAME_SURFACE_MAIN 1u    /* the frame's own view only (sw-view.md 4.2) */
#define GAME_SURFACE_ALL  2u    /* every view of the frame (4.3) */
#define GAME_SURFACE_PAN  4u    /* xpan, ypan given (duke-view.md 6.3) */
/* A camera drawn into a tile (TV cameras, sw-view.md 5.4): the engine draws
 * it at 64 x 64 and shows that picture for `tile` until the tile's next
 * view. Before its first view the tile shows its own picture. */
typedef struct { int32_t tile, x, y, z, ang_q16, horiz_q16, sect; } game_tile_view_t;
#define GAME_TILE_VIEWS 2

/* The camera of a drawn frame (docs/specs/blood-view.md 1.2). */
typedef struct {
 int32_t x, y, z;         /* the eye */
 int32_t ang_q16;         /* Build angle, 16.16 */
 int32_t horiz_q16;       /* 16.16; 100 puts the horizon in the middle */
 int32_t sect;
 int32_t visibility;      /* the frame's global visibility */
 int32_t clock;           /* 1/120 s, for tile animation */
 int32_t tilt;            /* roll of the 3D view in angle units (blood-view.md 1.5) */
 int32_t palette;         /* base palette (4.2): 0 normal, 1 water, 2 beast, 3 goo, 4 = 0; Duke Nukem 3D 0 normal,
                             1 water, 5 slime (duke-view.md 9.2); the pack's TPAL maps each id 0..15 to its variant */
 uint8_t tint_r, tint_g, tint_b, tint_a; /* full-screen tint over 3D and 2D (4.4), a = 0 none */
 int32_t player;          /* the view's player (0 in single player) */
 int32_t layout;          /* GAME_LAYOUT_* of the view's viewport */
 /* The overlap view (sw-view.md 3.6), drawn first: from sector over_sect
  * (forced: the camera need not be in it) with the camera at (over_x,
  * over_y) and the frame's z, angle, horiz and visibility. In that view
  * only, the over_count sectors of over_sects have their floor (ceiling
  * view) or ceiling (floor view) at over_z, flat, and draw nothing there.
  * over_sects is game memory valid until the frame ends. The engine draws
  * it only when the frame's own view sees an opening of that side: a
  * floor or ceiling showing an empty tile, or one a GAME_SURFACE_MAIN
  * entry changes. */
#if B64_SW
 int32_t over_side;       /* GAME_OVER_* */
 int32_t over_sect, over_x, over_y, over_z, over_count;
 const int16_t *over_sects;
 /* Surface overrides (4.4), game memory valid until the frame ends. */
 int32_t surf_count;
 const game_surface_t *surfs;
 /* Tile views due this frame (5.4), at most GAME_TILE_VIEWS. */
 int32_t tile_count;
 game_tile_view_t tiles[GAME_TILE_VIEWS];
 /* Duke Nukem 3D's view (docs/specs/duke-view.md 13); 0 = as before.
  * mirror (3.5): 0 every visible mirror (Blood, Shadow Warrior); k >= 1
  * only the map's mirror k - 1 (its k-th mirror link, B64_LINK_MIRROR, in
  * link order: the cook's mirror list), when the frame's own view sees its
  * wall from the front, with 3/4 of the frame's visibility ((v >> 1) +
  * (v >> 2)); -1 none. A mirror not drawn is an ordinary wall (a broken
  * one shows its new over-picture). */
 int32_t mirror;
 /* The horizontal field (5.4), 16.16: 0 or 65536 the engine's 90
  * degrees; larger a wider field, the picture's columns pulled toward the
  * centre by 65536 / fov_q16, rows unchanged (Build's viewingrange). */
 int32_t fov_q16;
 /* The live sky (6.4): with sky_scale 0 the map's (the pack's); else
  * 2^sky_bits sections a turn, section k drawn from the surface's tile +
  * sky_off[k & 7], the horizon scale sky_scale (16.16, 65536 = 1). */
 int32_t sky_bits, sky_scale;
 int16_t sky_off[8];
#endif
 int32_t pass;            /* GAME_VIEW_*: set by the engine for game_view_sprites */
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
/* Save-stream tables whose free records need not be kept
 * (build-world.md "Free slots and saved games"). */
typedef struct {
  uint32_t offset;        /* byte offset of record 0 in the game_save stream */
  uint32_t record_bytes;  /* stride */
  uint32_t count;         /* records */
  uint8_t  nkeep;         /* byte ranges of a free record that must be kept (0..4) */
  uint8_t  pad[3];
  struct { uint16_t off, len; } keep[4];
} game_save_table_t;
/* Fills up to max entries, in stream order, and returns the count. The tables:
 * the sprite table (keep statnum, sectnum), the per-sprite xvel, yvel, zvel,
 * the extension-record table and its hit table. Valid for the live state at
 * the moment of the call, until the next game_tick or game_load. */
int32_t game_save_tables(game_save_table_t *out, int32_t max);
/* Whether record `record` of table `table` (index into game_save_tables'
 * output) is free in the live state. */
int32_t game_save_free(int32_t table, int32_t record);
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

/* ---- Online play (D26): docs/design/net-qw.md, docs/specs/blood-net.md ----
 * The server is the host build running the game as in local play
 * (game_new_match, game_map_start, game_tick) plus the server calls below.
 * A client runs the game in thin mode: the engine never calls
 * game_new_match, game_new, game_session, game_map_start, game_tick,
 * game_save, game_save_sink, game_load or game_state_hash there, and the
 * game reads only the world tables, the map's records (game_map_t), its
 * resources and what the calls below hand it. Records are built member-wise,
 * little endian, every bit defined: equal bytes on host and cart for equal
 * state. Player numbers are 0..GAME_NET_PLAYERS_MAX-1. */

/* Players of an online match; split-screen matches keep GAME_PLAYERS_MAX. */
#define GAME_NET_PLAYERS_MAX 8

/* Fixed for a game build; the engine compares server and client at a join. */
typedef struct {
 uint16_t move_bytes;      /* move record (net-qw.md 4.5), at most 256 */
 uint16_t hud_bytes;       /* HUD record, at most 512 */
 uint16_t global_bytes;    /* global record, at most 512 */
 uint8_t sprite_extra;     /* per-sprite extra bytes, 0..8 */
 uint8_t sector_extra;     /* per-sector extra bytes, 0..16 */
 uint8_t wall_extra;       /* per-wall extra bytes, 0..4 */
 uint8_t tags;             /* bit 0: sector lotag/hitag/extra change in play, bit 1: wall's */
 uint32_t excl_sprite;     /* spritetype fields the client never reads: bit n =
                              the n-th field in declaration order (x = 0, y, z,
                              cstat, picnum, shade, pal, clipdist, blend,
                              xrepeat, yrepeat, xoffset, yoffset, sectnum,
                              statnum, ang, owner, xvel, yvel, zvel, lotag,
                              hitag, extra = 22); the engine does not send them */
 uint16_t client_sprites;  /* C: client-only sprite slots the game uses in thin mode */
 uint32_t oneshot_buttons; /* GAME_IN_* cleared when the server substitutes a missing usercmd */
 uint32_t strip_buttons;   /* GAME_IN_* the server always removes from usercmds */
} game_net_layout_t;
void game_net_layout(game_net_layout_t *out);

/* Both sides. The records of the state after the last game_tick (server)
 * or the last game_net_predict / game_net_set_* (client); each returns the
 * bytes written, which equal the layout's size. */
uint32_t game_net_move_record(int32_t player, uint8_t *out);
uint32_t game_net_hud_record(int32_t player, uint8_t *out);
uint32_t game_net_global_record(uint8_t *out);
/* An item's extra bytes (the layout's sizes): presentation and prediction
 * state of that item that is not in its table record; all zero for none. */
void game_net_sprite_extra(int32_t sprite, uint8_t *out);
void game_net_sector_extra(int32_t sector, uint8_t *out);
void game_net_wall_extra(int32_t wall, uint8_t *out);
/* The player's body sprite (also while dead), -1 when the slot has none. */
int32_t game_net_player_sprite(int32_t player);
/* The player's view angle, 16.16 Build angle units. A client sends its
 * predicted angle with each usercmd; after a substituted tick the server
 * adds the difference to that usercmd's `turn` once (net-qw.md 3.4). */
int32_t game_net_player_angle(int32_t player);
/* 1 while the player is alive and in control; 0 from the killing blow
 * until the respawned body is under control. Server and thin client agree
 * (blood-net.md 6; the angle check counts only alive ticks). */
int32_t game_net_player_alive(int32_t player);

/* Server. After game_map_start the engine calls active 0 for every slot
 * without a client. active 1 puts the player into the running match as a
 * respawn does; active 0 removes the body. `name`: at most 15 characters,
 * NUL-terminated (NULL when active is 0). */
void game_net_player_slot(int32_t player, int32_t active, const char *name);

/* Client. The engine resets the game state row (b64_mem_reset) and calls
 * this at a map load where the mode changes (net-qw.md 9.5): GAME_RUN_LOCAL
 * allocates the full state again as game_init does (the state after it is
 * the state after game_init); GAME_RUN_THIN allocates nothing. No pointer
 * into the game state row survives the call. */
enum { GAME_RUN_LOCAL, GAME_RUN_THIN };
void game_set_mode(int32_t mode);
/* Thin mode, at every map load in place of game_new_match and
 * game_map_start, after the engine reset the game state row and took its
 * own part of it: the game's per-map thin state (eng_game_state_alloc,
 * eng_map_alloc), tile keeps, the view's per-map tables, from `map` and
 * `match` alone; no AI units, events, triggers, sounds or music. `player`
 * is the local player. */
void game_net_thin_map_start(const game_map_t *map, const game_match_t *match, int32_t player);
/* The server's bytes (layout sizes), written by the engine when a frame
 * carries them; the view, HUD, prediction and game_match_stats use them. */
void game_net_set_move_record(int32_t player, const uint8_t *bytes);
void game_net_set_hud_record(int32_t player, const uint8_t *bytes);
void game_net_set_global_record(const uint8_t *bytes);
void game_net_set_sprite_extra(int32_t sprite, const uint8_t *bytes);
void game_net_set_sector_extra(int32_t sector, const uint8_t *bytes);
void game_net_set_wall_extra(int32_t wall, const uint8_t *bytes);
/* One usercmd of `player`'s own movement (net-qw.md 6): reads the world
 * tables, the records and the extras; writes only the player's sprite
 * (position, angle, sector through changespritesect, picture and flags from
 * its animation), its velocity and the move record. No random generator,
 * hitscan, neartag, trigger, pickup or change to another sprite, sector or
 * wall. Sounds only when `first` (the usercmd's first prediction; replays
 * pass 0). For equal move record, tables and usercmd the result equals the
 * server's for that player whenever nothing else touched the player in that
 * tick. */
void game_net_predict(int32_t player, const game_input_t *cmd, int32_t first);
/* Remove every write the view made to the world tables (sector lighting:
 * sector and wall shade and pal of shaded sectors, with their extension
 * values); idempotent. Called before the engine writes a frame into the
 * tables. */
void game_net_unview(void);
/* A reliable event from the server. v1: a player's name, made by the engine
 * from game_net_player_slot: bytes[0] = GAME_NET_EV_NAME, bytes[1] = player,
 * bytes[2..17] = the name, NUL-padded (n = 18); an empty name when the slot
 * is emptied. */
enum { GAME_NET_EV_NAME = 1 };
void game_net_event(const void *bytes, uint32_t n);
/* Once per client tick, after prediction: `tick` is the server tick the
 * view shows (the view's clock, shake and roll). */
void game_net_client_tick(uint32_t tick);

#if defined(B64_HOST) && !defined(B64_PC)
/* ---- Bots (docs/specs/blood-bots.md section 6): server builds only ----
 * Computer players inside b64-server (engine/bot/, engine/net/qws_bot.c).
 * Only host builds see these declarations; the game's definitions and
 * engine/bot/ are linked into the host programs only, so a cart or PC
 * client build that references them fails to build. Arrays are sized for
 * online play (GAME_NET_PLAYERS_MAX). */

/* 6.1 Body and the move hook. */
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
 * or no player is alive. Hazards reported through `damage`: falls,
 * crushing, leaving the map, lava; drowning is not modelled (the engine
 * limits underwater path segments to air_ticks). */
int32_t game_bot_probe(const game_bot_pose_t *from, const game_input_t *cmds,
                       int32_t ticks, game_bot_pose_t *to);

/* 6.2 Movers: Blood's moving sector types. */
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
/* Puts DOOR, LIFT or SLIDE mover `index` into end state 0 or 1 at once
 * (DOOR, LIFT: heights; SLIDE: the sector's walls and sprites moved to that
 * end; no sound, event or trigger). Builder use only. Ignored for other
 * kinds. */
void game_bot_mover_set(int32_t index, int32_t state);

/* 6.3 Items, self, weapons. */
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

/* 6.4 Facts, actions, goals. Facts are up to 64 bits per bot, named and
 * computed by the game from the bot's state and the engine's view. */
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

/* What the engine does for an action (spec 4, executors). GOTO_ITEM and
 * PICKUP: arg = item class (GAME_BOT_ITEM_*); path to (and arrive at) the
 * known present item of that class with the best game_bot_item_value per
 * path tick; GOTO adds that path's ticks to the cost and the action is not
 * available while no such item of nonzero worth is known. SELECT: arg =
 * weapon number, 0 = the best owned loaded weapon by game_bot_weapon
 * rating. ATTACK: arg 0 primary, 1 alternate fire, at the nearest known
 * enemy. FLEE, ROAM, RESPAWN: arg 0. USE: arg = wall number, or -2 - sprite.
 * INVENTORY: arg = index into game_bot_self_t.inv; the executor presses
 * the matching GAME_IN_* item button. GOTO_ENEMY: path to the nearest
 * enemy's last known position (arg 0). */
enum { GAME_BOT_EXEC_GOTO_ITEM, GAME_BOT_EXEC_PICKUP, GAME_BOT_EXEC_SELECT, GAME_BOT_EXEC_ATTACK,
       GAME_BOT_EXEC_FLEE, GAME_BOT_EXEC_ROAM, GAME_BOT_EXEC_USE, GAME_BOT_EXEC_RESPAWN,
       GAME_BOT_EXEC_INVENTORY, GAME_BOT_EXEC_GOTO_ENEMY };
typedef struct {
 const char *name;
 uint64_t pre_set, pre_clear;   /* facts that must be set / clear */
 uint64_t eff_set, eff_clear;   /* facts the action makes set / clear */
 int32_t cost;                  /* base cost; GOTO adds path ticks */
 uint8_t exec;                  /* GAME_BOT_EXEC_* */
 int32_t arg;                   /* see GAME_BOT_EXEC_* */
} game_bot_action_t;
const game_bot_action_t *game_bot_actions(int32_t *count);

typedef struct { const char *name; uint64_t want_set, want_clear; } game_bot_goal_t;
const game_bot_goal_t *game_bot_goals(int32_t *count);

uint64_t game_bot_facts(int32_t player, const game_bot_view_t *view);
/* One score per goal (0 = not wanted); higher wins. */
void game_bot_scores(int32_t player, const game_bot_view_t *view, uint64_t facts,
                     int32_t *scores);
#endif
#endif
