/* SPDX-License-Identifier: MIT */
#ifndef B64_FRONT_H
#define B64_FRONT_H
#include <stdint.h>
/* Private to code unit `front` (engine/ui/front_*.c) and the resident
 * message lines (engine/ui/msg.c: ST_MESSAGE, L_MSG_*). The ids index the
 * tables of the cooked UI section (docs/formats/n64-ui.md); their order is
 * tools/cook/n64_ui.py's (PICTURES, STYLES, LAYOUT, STRINGS). */
enum { PIC_TITLE, PIC_MENU, PIC_BANNER, PIC_DIM, PIC_COUNT };
enum { ST_BANNER, ST_ITEM, ST_SELECT, ST_OFF, ST_DETAIL, ST_BUSY, ST_PROMPT, ST_MESSAGE, ST_COUNT };
enum {
 L_PROMPT_Y, L_BANNER_Y, L_BANNER_W, L_ITEM_X, L_ITEM_Y, L_ITEM_STEP, L_ITEM_ROWS, L_OPT_LABEL_X, L_OPT_VALUE_X,
 L_SLOT_Y, L_SLOT_STEP, L_SLOT_NUM_X, L_SLOT_TEXT_X, L_SLOT_DETAIL_DY, L_NOTE_Y, L_STAT_Y, L_STAT_STEP,
 L_STAT_LABEL_X, L_STAT_VALUE_X, L_STAT_PROMPT_Y, L_BUSY_Y,
 L_MSG_X, L_MSG_Y, L_MSG_LINES, L_MSG_TIME, L_MSG_SHADE_TOP, L_MSG_SHADE_STEP, L_MSG_SHADE_SPREAD,
 L_TITLE_Y, /* y of the title screen's title line; negative: none */
 L_COUNT
};
enum {
 S_PRESS_START, S_MAIN, S_NEW_GAME, S_LOAD_GAME, S_SAVE_GAME, S_OPTIONS, S_RESUME, S_QUIT, S_EPISODE, S_SKILL,
 S_PAUSED, S_EMPTY, S_DAMAGED, S_NO_MEDIUM, S_SAVING, S_LOADING, S_SAVED, S_SAVE_FAILED, S_LOAD_FAILED, S_FX,
 S_MUSIC, S_CONTROLS, S_TURN, S_LOOK, S_STANDARD, S_SWAPPED, S_KILLS, S_SECRETS, S_TIME, S_UNUSED_E,
 S_UNUSED_M, S_OF,   /* 29, 30: the slot detail's episode and level tags until the map's own name replaced them */
 /* local multiplayer (D23) */
 S_MULTIPLAYER, S_MODE, S_COOP, S_BLOODBATH, S_TEAMS, S_PLAYERS, S_MAP, S_MONSTERS, S_NONE, S_ON, S_RESPAWN,
 S_WEAPONS, S_ITEMS, S_NO_RESPAWN, S_PERMANENT, S_MARKERS, S_SPAWN, S_RANDOM, S_NEAR_WEAPONS, S_AWAY, S_FF, S_OFF,
 S_KEYS, S_LOST, S_KEPT, S_SHARED, S_FRAG_LIMIT, S_TIME_LIMIT, S_MINUTES, S_START, S_PLAYER, S_READY, S_NO_PAD,
 S_MATCH_OVER, S_FRAGS, S_DEATHS, S_RED, S_BLUE, S_AGAIN,
 /* the cart: its title line, a save slot of another cart */
 S_TITLE, S_OTHER_CART,
 /* the texture filter and screen edge options' rows and values */
 S_TEXTURES, S_SMOOTH, S_SHARP, S_EDGE,
 /* a save whose payload the store cannot hold */
 S_SAVE_TOO_LARGE,
 /* online play: the main menu's entry, the PC's server screen, the online menu */
 S_JOIN_SERVER, S_ADDRESS, S_NAME, S_CONNECT, S_DISCONNECT, S_ONLINE,
 /* the MULTIPLAYER screen's DROP PACKS row */
 S_DROP_PACKS,
 /* the server browser (docs/specs/net-master.md 3) */
 S_BROWSER, S_REFRESH, S_SEARCHING, S_NO_SERVERS, S_NO_REPLY, S_OTHER_VERSION, S_PC_ONLY, S_MS, S_COUNT
};
/* front_text's alignment. */
enum { FRONT_LEFT, FRONT_CENTRE, FRONT_RIGHT };
/* Fatal (sys_error) unless b64_ui.section is a whole B64U section of this
 * version holding every id above. Every other call assumes it passed. */
void front_check(void);
const char *front_string(unsigned id);
/* b64_tile_preload of every picture tile and every glyph tile of the
 * fonts the styles name; returns the tiles the cache refused. */
uint32_t front_preload(void);
int32_t front_layout(unsigned id);
/* A picture of the section's table (nothing when its tile is -1). */
void front_picture(unsigned id);
/* Width in pixels of s in a style's font, or in the small (ST_DETAIL)
 * font with `small` (blood-view.md 6). */
int32_t front_width(unsigned style, int small, const char *s);
/* Line height in pixels of a style's font, or of the small font with
 * `small` (the font's tallest glyph). */
int32_t front_height(unsigned style, int small);
/* s on the 1:1 top HUD layer at (x, y), the top of its glyphs, aligned
 * left, centred or right on x; in the style's shade, pal, shadow, pulse
 * and blink (by b64_ui.clock), in the small font with `small`. */
void front_text(unsigned style, int small, int32_t x, int32_t y, const char *s, int align);
/* s fitted to `room` pixels: the style's font, else the small font. */
void front_text_fit(unsigned style, int32_t x, int32_t y, const char *s, int align, int32_t room);
/* Decimal digits of v at p, at least `digits` of them; returns the end
 * (NUL-terminated). */
char *front_number(char *p, uint32_t v, unsigned digits);
/* s copied to p, NUL-terminated; returns the end (callers size p). */
char *front_copy(char *p, const char *s);
#endif
