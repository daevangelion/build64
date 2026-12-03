/* SPDX-License-Identifier: MIT */
#ifndef B64_UI_H
#define B64_UI_H
#include <stdint.h>
#include "b64/save.h"
#include "b64/game.h"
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
 * sub-menus below them. */
enum { B64_UI_TITLE, B64_UI_MAIN, B64_UI_PAUSE, B64_UI_STATS, B64_UI_MATCH_END };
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
 B64_UI_NEW_MATCH  /* join screen (b64_ui.mp, every player's pad connected) or match end (the same
                      match again): start b64_ui.start; match end's quit is B64_UI_QUIT */
};
/* What the busy line says while a save or load runs (b64_ui.busy). */
enum { B64_UI_IDLE, B64_UI_SAVING, B64_UI_LOADING, B64_UI_SAVED, B64_UI_SAVE_FAILED, B64_UI_LOAD_FAILED };
/* fx, music 0..15 (default 12); layout 0 = docs/controls.md, 1 = Z and R
 * swapped (fire on R); turn, look 1..9 (default 5, the speed of
 * docs/controls.md; n scales it by n / 5). */
typedef struct { uint8_t fx, music, layout, turn, look; } b64_ui_options_t;
/* The MULTIPLAYER screen's match (docs/architecture.md D23), as
 * include/b64/game.h game_match_t: mode GAME_MODE_COOP..TEAMS, players
 * 2..4, episode and level in the game's table (BloodBath and teams: an
 * episode flagged GAME_EP_BLOODBATH_ONLY; co-op: another), frags 0 (off)
 * or the limit, minutes 0 (off) or the time limit. */
typedef struct {
 uint8_t mode, players, episode, level, skill, monsters, weapons, items, respawn, ff, keys, frags, minutes;
} b64_ui_match_t;
typedef struct {
 uint8_t state;                 /* B64_SAVE_EMPTY, _OK, _CORRUPT */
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
 /* Front to driver. */
 uint8_t action, arg0, arg1;
 /* The front's own state (menu stack, cursors); the driver never reads it. */
 uint8_t menu[64];
} b64_ui_t;
extern b64_ui_t b64_ui;
/* Unit `front` (uint32_t b64_unit_front(uint32_t op)): OPEN starts
 * b64_ui.screen at its first item; INPUT reads b64_ui.pressed and may set
 * an action; DRAW draws the screen, only inside the 2D layer (over the
 * frozen game view when in_game, else over the screen's own background);
 * PRELOAD reads every tile the screens draw into the tile cache now
 * (b64_tile_preload; between frames, at boot and after the cache was lent
 * to a save or load), so a screen's first frame is whole. */
enum { B64_UI_OP_OPEN = 1, B64_UI_OP_INPUT, B64_UI_OP_DRAW, B64_UI_OP_PRELOAD };
#endif
