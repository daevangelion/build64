/* SPDX-License-Identifier: MIT */
#ifndef B64_UI_MSG_H
#define B64_UI_MSG_H
#include <stdint.h>
#include "engine/ui/front.h"   /* B64_UI_EXT */
/* The on-screen message lines behind eng_msg (docs/specs/blood-view.md 5.7,
 * the default behaviour; engine/ui/msg.c, resident). The look (font,
 * position, line count, time, shades) is the cooked UI section's
 * (docs/formats/n64-ui.md: style MESSAGE, layout MSG_*). */
/* Boot: the message store from the `render` row. */
void b64_msg_boot(void);
/* Loading state: read the pack's UI section into engine/ui's resident
 * buffer (b64_ui.section) when the pack has one; 0 when it has none. */
int b64_ui_section_load(void);
/* Loading state, after b64_ui_section_load: messages are drawn when the
 * section holds the message style and layout (else they are only logged). */
void b64_msg_begin(void);
/* Forget every message (a map start, a loaded game). */
void b64_msg_clear(void);
/* Loading state: read the message font's glyph tiles into the tile cache. */
void b64_msg_preload(void);
/* Inside the 2D layer, after the game's own 2D: the lines shown at the
 * presentation clock `clock` (120 a second) in the view of `player` with
 * `layout` (b64/game.h GAME_LAYOUT_*): those for every view and those
 * eng_msg_to sent to that player; a split view shows fewer lines. */
void b64_msg_draw(int32_t clock, int32_t player, int32_t layout);
/* The leftmost screen column (320 wide) a line began at in the frame's
 * views, every split view's lines counted at their place on the screen;
 * -1 when none drew one. The overlay hook sets it to -1 before a frame's
 * first view (the scenes' SCREEN EDGE observable, engine/test/trace.c). */
extern int32_t b64_msg_left;
/* The lines' look and the ring's cursor (resident, msg.c); b64_msg_begin
 * sets the look from the UI section in code unit `init`
 * (engine/ui/init_msg.c). */
#define MSG_LINES_MAX 16u   /* the message-count option's range (5.7) */
/* align (version 2, layout MSG_ALIGN): 1 each line is centred on x, else
 * its left edge is at x. */
typedef struct {
 uint32_t next, seq; const uint8_t *font; int32_t x, y, lines, time, top, step, spread;
#if B64_UI_EXT
 int32_t align;
#endif
} msg_queue_t;
msg_queue_t *msg_queue(void);
#endif
