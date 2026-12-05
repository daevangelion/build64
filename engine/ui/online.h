/* SPDX-License-Identifier: MIT */
#ifndef B64_UI_ONLINE_H
#define B64_UI_ONLINE_H
#include <stdint.h>
#include "b64/net.h"
/* Online play in a front-end scene (engine/ui/ui.c; docs/design/net-qw.md
 * section 1, D26): JOIN SERVER on the main menu, the online menu
 * (DISCONNECT), the platform loops' part. The client's loop is
 * engine/test/play.h b64_play_online_*: per main-loop pass the receive, per
 * client tick the pad's game input (b64_play_online_tick), one draw per
 * loop (the N64 after the loop's ticks; the PC every pass, between ticks
 * at the fraction b64_front_frac_q16). */
/* Every main-loop pass, before the ticks due: online, the link pumped and
 * the received frames applied (b64_play_online_receive: on the cart this
 * reads the SC64's USB-pending bit every pass); returns 0 when not online,
 * else B64_FRONT_ONLINE, with B64_SCENE_RESTART (engine/core/frame.h) when
 * the client's state changed in it (a map load or a join ran: the clock
 * starts again). Not online, the cart's loop pumps the link itself. */
enum { B64_FRONT_ONLINE = 1 };
uint32_t b64_front_pass(void);
/* The join JOIN SERVER starts (b64_play_online_begin): the front fills it
 * (the name, edited on the PC; rate 1; the platform's reach), b64-pc
 * --connect too. */
extern b64_qw_join_t b64_ui_join;
#if B64_PC
/* PC: the draw's fraction of a tick past the last client tick (16.16,
 * 0..65535), set by the loop before each draw. */
extern int32_t b64_front_frac_q16;
/* PC: online play now, from the title, with b64_ui.net_address and
 * b64_ui_join (b64-pc --connect). */
void b64_front_join(void);
/* plat/sdl: the characters typed since the last call (b64/ui.h typed). */
uint32_t sys_text_read(char *out, uint32_t capacity);
/* plat/sdl: the server's HOST:PORT for the link's next open. */
void sys_net_address(const char *address);
#endif
/* The platform's link transport (b64/ui.h net): 0 none, 1 a bridge that
 * finds the servers (the cart: the SummerCart64 answered; JOIN SERVER
 * opens the server browser), 2 the PC (an address, or its own browser),
 * 3 a host test client given the server's address (joined at once).
 * Weak: a build without one has no JOIN SERVER. */
int sys_net_link(void) __attribute__((weak));
#endif
