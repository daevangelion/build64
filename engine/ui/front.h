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
 S_PRESS_START, S_MAIN, S_NEW_GAME, S_LOAD_GAME, S_SAVE_GAME, S_SETTINGS, S_RESUME, S_QUIT, S_EPISODE, S_SKILL,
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
 S_BROWSER, S_REFRESH, S_SEARCHING, S_NO_SERVERS, S_NO_REPLY, S_OTHER_VERSION, S_PC_ONLY, S_MS,
 /* 93..98: version 2's strings (SS_* below; single spaces in a version 1
  * section, which holds them so that the ids after them are the same in
  * both versions) */
 S_EXT,
 /* the menus of architecture D29: MULTIPLAYER's SPLIT SCREEN and ONLINE's
  * reason line, SETTINGS' pages and the rows whose labels were the
  * front's own */
 S_SPLIT_SCREEN = S_EXT + 6, S_NO_LINK, S_VIDEO, S_AUDIO, S_LAYOUT, S_RESOLUTION, S_CROSSHAIR,
 S_CROSSHAIR_SIZE, S_XHAIR_ORIGINAL, S_XHAIR_WHITE, S_XHAIR_CONTRAST, S_XHAIR_NORMAL, S_XHAIR_LARGE, S_XHAIR_XL, S_COUNT
};
/* Version 2 (docs/formats/n64-ui.md 6): the optional front-end features a
 * game's section may use. B64_UI_EXT 0 compiles them out of a build whose
 * game's sections use none (Blood: version 1), which then refuses a
 * version 2 section (check 2). Ids appended to the version 1 tables,
 * present when the table's count passes them (tools/cook/n64_ui.py EXT_*),
 * and the extension tables' numbering. */
#ifndef B64_UI_EXT
#define B64_UI_EXT B64_SW
#endif
enum { PX_HEADER = PIC_COUNT, PX_CURSOR, PX_LOADING, PX_STATS, PX_FIGURE, PX_END };
enum { SX_ALT_ITEM = ST_COUNT, SX_ALT_SELECT, SX_ALT_OFF, SX_SUBTITLE, SX_HEADLINE, SX_TEXT, SX_END };
enum { LX_MSG_ALIGN = L_COUNT, LX_LOGO_CUT, LX_LOGO_TIME, LX_FIGURE_IDLE, LX_FIGURE_MOVES, LX_FIGURE_MOVE_COUNT,
       LX_END };
enum { SS_COMPLETED = S_EXT, SS_BEST_TIME, SS_PAR_TIME, SS_ENTERING, SS_CONTINUE, SS_TIME_SEP, SS_END };
typedef char front_ss_fits[(int)SS_COMPLETED == 93 && (int)SS_END == (int)S_SPLIT_SCREEN ? 1 : -1];
/* Extension tables (header bytes 32..55: offset and count of each) and
 * their record sizes. */
enum { FX_MENUS, FX_NAMES, FX_SOUNDS, FX_LINES, FX_SEQUENCES, FX_FRAMES, FX_COUNT };
enum { FRONT_NAME_EPISODE, FRONT_NAME_SUBTITLE, FRONT_NAME_LEVEL, FRONT_NAME_MATCH_ONLY };
#define FRONT_NONE 0xffffu
/* Version 2's resident helpers (engine/ui/ext.c, B64_UI_EXT builds): they
 * keep code unit `front` within its pages. A menu's look (n64-ui.md 6.2):
 * header and cursor pictures (-1 none), flags, the rows' styles, the first
 * row's x and y, the step, the values' x, the subtitle's dy;
 * front_look_apply overrides the version 1 defaults with the section's
 * record. */
enum { FRONT_MF_LEFT = 1, FRONT_MF_VALUES_LEFT = 2, FRONT_MF_SUBTITLES = 4, FRONT_MF_PLACED = 8 };
typedef struct { int32_t header, cursor, x, y, step, value_x, sub_dy; unsigned flags, item, select, off, sub; } front_look_t;
/* The front's state bytes in b64_ui.menu after its menu stack (19 bytes):
 * the sound plays' handles by slot (4 bytes each), the pitch generator,
 * the skill whose voice is awaited (1 + skill), the end screen's figure
 * move (1 + move), its start clock (4 bytes), whether its cue sounded. */
enum { FRONT_SL_MOVE, FRONT_SL_CHOOSE, FRONT_SL_BACK, FRONT_SL_CLOSE, FRONT_SL_VOICE, FRONT_SL_CUE, FRONT_SL_COUNT };
enum { FRONT_M_SND = 19, FRONT_M_RNG = FRONT_M_SND + 4 * FRONT_SL_COUNT, FRONT_M_WAIT = FRONT_M_RNG + 4, FRONT_M_MOVE,
       FRONT_M_MOVE_T, FRONT_M_CUED = FRONT_M_MOVE_T + 4, FRONT_M_END };
uint32_t front_ext_check(uint32_t bytes);           /* checks 11..14 of a version 2 section, 0 when they pass */
void front_look_apply(unsigned id, front_look_t *l);
int32_t front_frame_count(const uint8_t *picture, int32_t tile);
int32_t front_frame_of(const uint8_t *picture, int32_t tile);
/* Sound id of the sound table in handle slot `slot` (not again while
 * that slot's play goes on); the handle or -1. */
int32_t front_sound(unsigned id, unsigned slot);
void front_sounds_reset(void);   /* also no voice awaited, no figure move */
int front_slot_playing(unsigned slot);
/* The end screen's figure: start a move (0: the section has none), a
 * move's tick (1: it has ended), the tile to draw (-1 none). */
int front_figure_start(void);
int front_figure_step(void);
int32_t front_figure_tile(void);
/* Line i of the line table when it is screen's and drawn: its record,
 * its text (label and field) in text (96 bytes); NULL otherwise. */
const uint8_t *front_line(uint32_t i, unsigned screen, char *text);
unsigned front_line_count(unsigned screen);
uint32_t front_preload_frames(void);   /* the sequences' frames preloaded; the tiles refused */
/* Episode e in the single-player episode list: on this cart (b64_ui.absent)
 * and before the first episode the name table marks match-only (kind 3,
 * n64-ui.md 6.3); the MULTIPLAYER screen lists it all the same. */
int front_listed(unsigned e);
/* front_text's alignment; or'ed with FRONT_STILL the text does not move
 * down or up with SCREEN EDGE Y (a list's rows: the OPTIONS rows reach the
 * bottom zone, where the edge would move one row onto the one above).
 * Every text keeps inside SCREEN EDGE X's inset. */
enum { FRONT_LEFT, FRONT_CENTRE, FRONT_RIGHT, FRONT_STILL = 4 };
/* SCREEN EDGE Y's move for a screen's text or picture on rows top..bottom
 * of the 320x240 layout (engine/ui/front_text.c). */
int32_t front_edge_dy(int32_t top, int32_t bottom);
/* Fatal (sys_error) unless b64_ui.section is a whole B64U section of this
 * version holding every id above. Every other call assumes it passed. */
void front_check(void);
const char *front_string(unsigned id);
/* Version 2: extension table `table` (FX_*) and its record count (0 and
 * NULL in a version 1 section); a version 1 table's count (header field
 * 10, 14, 18, 22, 26: fonts .. strings). */
const uint8_t *front_ext(unsigned table, uint32_t *count);
uint32_t front_count(unsigned header_field);
/* b64_tile_preload of every picture tile and every glyph tile of the
 * fonts the styles name; returns the tiles the cache refused. */
uint32_t front_preload(void);
int32_t front_layout(unsigned id);
/* A picture of the section's table (nothing when its tile is -1). */
void front_picture(unsigned id);
/* The same moved by (dx, dy) (a cursor beside its row), with tile `as`
 * when it is not negative (a sequence's frame in the picture's place);
 * front_has_picture: 1 when the section has the picture with a tile. */
void front_picture_at(unsigned id, int32_t as, int32_t dx, int32_t dy);
int front_has_picture(unsigned id);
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
