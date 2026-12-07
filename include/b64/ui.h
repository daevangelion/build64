/* SPDX-License-Identifier: MIT */
#ifndef B64_UI_H
#define B64_UI_H
#include <stdint.h>
#include "b64/save.h"
#include "b64/game.h"
#include "b64/net.h"
/* The front end (engine/ui). Two halves:
 *   driver  engine/ui/ui.c, resident: a front-end scene's loop (title, new
 *           game, play, pause, save, load, level end), the pad, the
 *           options' effect, the code units' residency
 *   front   engine/ui/front_*.c, code unit `front`: the screens (title,
 *           menus, slot lists, options, level-end statistics) drawn
 *           through the 2D layer (eng_rotatesprite) with the fonts, tiles
 *           and strings of the cooked UI section (docs/formats/n64-ui.md)
 * They share the resident block b64_ui; the driver calls the front only
 * through code_call("front", B64_UI_OP_*). Nothing here names a game: the
 * game's level table comes from the game, the look from the cooked
 * section. */
#define B64_UI_EPISODES 8u
#define B64_UI_SKILLS 8u
#define B64_UI_NAME 32u          /* text fields, NUL-terminated */
#define B64_UI_MAP 17u           /* a map's name (at most 16 characters), NUL-terminated */
/* Screens the driver opens (B64_UI_OP_OPEN); the front keeps its own
 * sub-menus below them. LEVEL: the loading screen before a map loads
 * (version 2 sections that have one, n64-ui.md 6.5; b64_ui.level_title
 * names the level). */
enum { B64_UI_TITLE, B64_UI_MAIN, B64_UI_PAUSE, B64_UI_STATS, B64_UI_MATCH_END, B64_UI_NET_PAUSE, B64_UI_JOINING,
       B64_UI_BROWSER, B64_UI_LEVEL };
/* Actions the front asks for (b64_ui.action, cleared by the driver). */
enum {
 B64_UI_NONE,
 B64_UI_NEW_GAME,  /* arg0 episode, arg1 skill */
 B64_UI_LOAD,      /* arg0 slot (its state is B64_SAVE_OK) */
 B64_UI_SAVE,      /* arg0 slot (pause only) */
 B64_UI_RESUME,    /* pause: back to the game */
 B64_UI_QUIT,      /* pause: back to the title */
 B64_UI_OPTIONS,   /* b64_ui.options changed (one step) */
 B64_UI_CONTINUE,  /* stats: on to the next map */
 B64_UI_NEW_MATCH, /* join screen (b64_ui.mp, every player's pad connected) or match end (the same
                      match again): start b64_ui.start; match end's quit is B64_UI_QUIT */
 B64_UI_SETTINGS,  /* the options menu was left: the driver writes the settings record when they changed */
 B64_UI_JOIN,      /* JOIN SERVER: online play with b64_ui.net_address and net_name */
 B64_UI_DISCONNECT, /* the online menu (B64_UI_NET_PAUSE), the server browser: leave, to the title */
 B64_UI_BROWSE,    /* JOIN SERVER (net 1), SERVER BROWSER (PC): online, the server list (B64_UI_BROWSER) */
 B64_UI_CONNECT,   /* the server browser: join entry arg0 of b64_ui.servers */
 B64_UI_REFRESH    /* the server browser: ask for the list again */
};
/* What the busy line says while a save or load runs (b64_ui.busy). */
enum { B64_UI_IDLE, B64_UI_SAVING, B64_UI_LOADING, B64_UI_SAVED, B64_UI_SAVE_FAILED, B64_UI_LOAD_FAILED,
       B64_UI_SAVE_TOO_LARGE };
/* fx, music 0..15 (default 12); layout 0 = docs/controls.md, 1 = Z and R
 * swapped (fire on R); turn, look 1..9 (default 5, the speed of
 * docs/controls.md; n scales it by n / 5); textures 0 SMOOTH (default),
 * 1 SHARP (b64_render_sharp); edge_x, edge_y 0..6 SCREEN EDGE X and Y
 * (default 0): the HUD and the text moved in from the screen's edges by
 * edge_x/60 of its width at the left and the right (at least
 * B64_DRAW2D_MIN_X columns) and edge_y/60 of its height at the top and
 * the bottom, step 6 10% (b64_draw2d_edge_x, _y; the 3D view does not
 * move); resolution 0 320x240 (default),
 * 1 640x240, 2 640x400 interlaced (architecture D27: RESOLUTION, shown
 * with an Expansion Pak, b64_ui.pak; without one the screen is 320x240
 * whatever it holds); crosshair 0 OFF, 1 ORIGINAL, 2 WHITE, 3 CONTRAST
 * (default the game's, game_decl_t.crosshair; eng_crosshair returns a
 * boolean); crosshair_size 0 NORMAL (100%), 1 LARGE (150%), 2 XL (200%). Kept in
 * the settings record (b64_save_settings_*):
 * fx..edge_x as bytes 0..6 in this order, the resolution at
 * B64_UI_SETTINGS_RESOLUTION, edge_y at B64_UI_SETTINGS_EDGE_Y, crosshair
 * at B64_UI_SETTINGS_CROSSHAIR, crosshair_size at B64_UI_SETTINGS_CROSSHAIR_SIZE. */
typedef struct { uint8_t fx, music, layout, turn, look, textures, edge_x, edge_y, resolution, crosshair, crosshair_size; } b64_ui_options_t;
/* The MULTIPLAYER screen's match (docs/architecture.md D23), as
 * include/b64/game.h game_match_t: mode GAME_MODE_COOP..TEAMS, players
 * 2..4, episode and level in the game's table (BloodBath and teams: an
 * episode flagged GAME_EP_BLOODBATH_ONLY; co-op: another), frags 0 (off)
 * or the limit, minutes 0 (off) or the time limit, drop 0 (off) or 1
 * (drop packs, docs/specs/blood-droppack.md; the only match setting kept in
 * the settings record, its byte B64_UI_SETTINGS_DROP). */
typedef struct {
 uint8_t mode, players, episode, level, skill, monsters, weapons, items, respawn, ff, keys, frags, minutes, drop;
} b64_ui_match_t;
/* The settings record's byte after the options: DROP PACKS (0 off, 1 on;
 * a record written before it holds 0 there). */
#define B64_UI_SETTINGS_DROP 7u
/* The settings record's byte of the RESOLUTION option (a record written
 * before it holds 0 there: 320x240). */
#define B64_UI_SETTINGS_RESOLUTION 8u
/* The settings record's byte of SCREEN EDGE Y: 0x80 | edge_y. A record
 * written before it holds 0 there: its one SCREEN EDGE (byte 6) is both
 * edge_x and edge_y. */
#define B64_UI_SETTINGS_EDGE_Y 9u
#define B64_UI_SETTINGS_EDGE_Y_SET 0x80u
/* The settings record's byte of CROSSHAIR: 0x80 | crosshair. A record
 * written before it holds 0 there: the game's default
 * (game_decl_t.crosshair). */
#define B64_UI_SETTINGS_CROSSHAIR 10u
#define B64_UI_SETTINGS_CROSSHAIR_SET 0x80u
/* CROSSHAIR SIZE: an older record already holds 0 here (NORMAL). */
#define B64_UI_SETTINGS_CROSSHAIR_SIZE 11u
typedef struct {
 uint8_t state;                 /* B64_SAVE_EMPTY, _OK, _CORRUPT */
 uint8_t other;                 /* an OK save of another cart (its cart id is not this cart's): not loadable */
 uint8_t episode, level, skill; /* 0-based */
 uint32_t ticks;                /* game ticks played since the new game (30 Hz) */
 char map[B64_UI_MAP];          /* the map's name as the game's level table gives it (its own label: e1m1, cp01) */
 char title[B64_UI_NAME];       /* the level's title */
} b64_ui_slot_t;
typedef struct {
 /* Driver to front, before each B64_UI_OP_INPUT / DRAW. */
 uint16_t pressed;              /* B64_PAD_* that went down this tick; the stick past 40 counts as the D-pad */
 uint8_t screen;                /* the screen last opened */
 uint8_t in_game;               /* a map is loaded and drawn behind the menu (pause, stats) */
 uint8_t busy;                  /* B64_UI_SAVING / _LOADING: draw that line, ignore input; _SAVED, _*_FAILED: a result to show */
 int32_t clock;                 /* 120 Hz, for tile animation and blinking */
 const uint8_t *section;        /* the cooked UI section (B64U), resident */
 uint32_t section_bytes;
 /* The game's level table, filled once at boot. */
 uint8_t episodes, skills, skill_default;
 /* Bit e: episode e has levels and none of its maps is in this cart's pack
  * (the two-cart set, tools/cook/carts.py): not listed at all. An episode
  * with no levels (the shareware's 2-4) is listed but cannot be chosen. */
 uint8_t absent;
 uint8_t levels[B64_UI_EPISODES];
 char episode[B64_UI_EPISODES][B64_UI_NAME];
 char skill[B64_UI_SKILLS][B64_UI_NAME];
 /* The save slots, refreshed by the driver after a mount or a write. */
 uint8_t has_medium;
 b64_ui_slot_t slot[B64_SAVE_SLOTS];
 /* Level end (B64_UI_STATS), filled by the driver. */
 char level_title[B64_UI_NAME];
 int32_t kills, kills_total, secrets, secrets_total, level_ticks;
 /* Edited by the front, applied by the driver after B64_UI_OPTIONS. */
 b64_ui_options_t options;
 /* The settings record's bytes (b64_save_settings): the options as the
  * medium holds them. The driver reads them at boot (all 0 without a
  * record), the front's OPTIONS takes the options from them or the
  * defaults and puts back what it took; leaving the options menu with
  * changed options the front puts them here and asks B64_UI_SETTINGS. */
 uint8_t settings[B64_SAVE_SETTINGS_BYTES];
 /* The screen modes the platform offers (sys_display_modes): 3 with an
  * Expansion Pak on the cart (the RESOLUTION row), else 1. */
 uint8_t pak;
 /* Local multiplayer. pads: the connected controllers (bit k: port k);
  * match: the game behind the menu is a match (no saving or loading);
  * mp: edited and checked by the front, which names its level (mp_level)
  * and reads the game's episode flags (GAME_EP_*). Match end
  * (B64_UI_MATCH_END), filled by the front from game_match_stats: players,
  * mode, frags, deaths, team scores, game ticks. */
 uint8_t pads, match;
 uint8_t ep_flags[B64_UI_EPISODES];
 b64_ui_match_t mp;
 char mp_level[B64_UI_NAME];
 uint8_t end_players, end_mode;
 int16_t end_frags[4], end_deaths[4], end_team[2];
 int32_t end_ticks;
 /* B64_UI_NEW_MATCH's match, filled by the front. */
 game_match_t start;
 /* Online play (docs/design/net-qw.md, D26). net, set by the driver: the
  * platform's link transport (0 none: no JOIN SERVER on the main menu;
  * 1 a bridge (the cart's SummerCart64): JOIN SERVER opens the server
  * browser, the bridge finds the servers (docs/specs/net-master.md 3);
  * 2 the PC: an address to enter, or its own server browser; 3 a host
  * test client given the server's address: JOIN SERVER joins it at once). The join itself (the player's name,
  * the rate, the reach) is engine/ui/online.h b64_ui_join, which the
  * front fills. net_address (PC): edited by the front, NUL-terminated.
  * typed (PC): the characters the keyboard gave since the last tick
  * (printable ASCII, '\b' erase, '\r' enter, 27 escape), for the front's
  * text fields. note: a line the title shows until the next press (why an
  * online session ended). servers: the server browser's list (the net
  * unit's memory; NULL before it was asked for), set by the driver. */
 uint8_t net;
 char note[B64_UI_NAME];
 const b64_net_list_t *servers;
#if B64_PC
 uint8_t typed_count;
 char typed[8];
 char net_address[48];
#endif
 /* Front to driver. */
 uint8_t action, arg0, arg1;
 /* The front's own state (menu stack, cursors); the driver never reads it. */
 uint8_t menu[64];
} b64_ui_t;
extern b64_ui_t b64_ui;
/* The level's title (episode e, level l of the game's table): the UI
 * section's name for its map when it has one (n64-ui.md 6.3, version 2:
 * Twin Dragon's), else the game's. */
const char *b64_ui_level_title(int32_t e, int32_t l);
/* The section's name of kind 0 (episode e's title), 1 (its subtitle) or 2
 * (the level whose map is `map`, any case; e unused): its text, best and
 * par times in seconds (-1: none; times may be NULL). NULL when the
 * section names none (always in a version 1 section). */
const char *b64_ui_name(unsigned kind, unsigned e, const char *map, int32_t *best, int32_t *par);
/* Unit `front` (uint32_t b64_unit_front(uint32_t op)): OPEN starts
 * b64_ui.screen at its first item; INPUT reads b64_ui.pressed and may set
 * an action; DRAW draws the screen, only inside the 2D layer (over the
 * frozen game view when in_game, else over the screen's own background);
 * PRELOAD reads every tile the screens draw into the tile cache now
 * (b64_tile_preload; between frames, at boot and after the cache was lent
 * to a save or load), so a screen's first frame is whole; OPTIONS keeps
 * b64_ui.options when every value lies in its range, else sets every
 * option to its default and returns 1. */
enum { B64_UI_OP_OPEN = 1, B64_UI_OP_INPUT, B64_UI_OP_DRAW, B64_UI_OP_PRELOAD, B64_UI_OP_OPTIONS };
#endif
