/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 38306f5 (originally ac3n64 04134cc): raw pad
 * normalization. The pad-to-game mapping (docs/controls.md) is build64's. */
#include <string.h>
#include "b64/in.h"
#include "engine/core/sys.h"
#define DEAD 8
#if B64_SW
/* GAME_PAD_*, set from the game's declaration (engine/core/eng.c
 * b64_rate_set); Blood's until then. */
static uint32_t pad_layout = GAME_PAD_BLOOD;
void b64_input_layout(uint32_t layout) { pad_layout = layout; }
#endif
b64_input_t b64_input_read(unsigned port)
{
 b64_pad_t p; b64_input_t out;
 sys_pad_read(port,&p);
 out.buttons = p.buttons;
 out.x = p.x < -80 ? -80 : p.x > 80 ? 80 : p.x;
 out.y = p.y < -80 ? -80 : p.y > 80 ? 80 : p.y;
 return out;
}
static int32_t dead(int32_t v) { return v > -DEAD && v < DEAD ? 0 : v; }
#if B64_SW
/* GAME_PAD_SW (docs/controls.md, docs/specs/sw-sim.md 2.4): R is a shift
 * for the second functions; RUN is never set (full stick runs). Turn and
 * movement are per game tick (40 Hz). */
static void sw_game(b64_input_t pad, uint16_t held, game_input_t *out)
{
 uint16_t b = pad.buttons, pressed = (uint16_t)(b & ~held);
 int32_t forward = dead(pad.y) * 2048 / 80;
 out->forward = (int16_t)(forward > 2048 ? 2048 : forward < -2048 ? -2048 : forward);
 /* angvel 28 at full stick: 39 angle units per game tick. */
 out->turn = dead(pad.x) * 22938;
 if (b & B64_PAD_C_LEFT && !(b & B64_PAD_R)) out->strafe += 2048;
 if (b & B64_PAD_C_RIGHT && !(b & B64_PAD_R)) out->strafe -= 2048;
 if (b & B64_PAD_Z) out->buttons |= GAME_IN_FIRE;
 if (pressed & B64_PAD_START) out->buttons |= GAME_IN_PAUSE;
 if (b & B64_PAD_R) {
  if (b & B64_PAD_C_UP) out->buttons |= GAME_IN_LOOKUP;
  if (b & B64_PAD_C_DOWN) out->buttons |= GAME_IN_LOOKDOWN;
  if (pressed & B64_PAD_C_LEFT) out->item = 1;    /* medkit */
  if (pressed & B64_PAD_C_RIGHT) out->item = 3;   /* night vision */
  if (pressed & B64_PAD_LEFT) out->buttons |= GAME_IN_PREVITEM;
  if (pressed & B64_PAD_RIGHT) out->buttons |= GAME_IN_NEXTITEM;
  if (pressed & B64_PAD_DOWN) out->buttons |= GAME_IN_HOLSTER;
  if (pressed & B64_PAD_UP) out->buttons |= GAME_IN_SPIN180;
  if (pressed & B64_PAD_L) out->buttons |= GAME_IN_CRAWLLOCK;
  if (pressed & B64_PAD_A) out->buttons |= GAME_IN_RUNLOCK;
  return;
 }
 if ((b & B64_PAD_C_UP) && (b & B64_PAD_C_DOWN)) out->buttons |= GAME_IN_LOOKCENTER;
 else if (b & B64_PAD_C_UP) out->buttons |= GAME_IN_AIMUP;
 else if (b & B64_PAD_C_DOWN) out->buttons |= GAME_IN_AIMDOWN;
 if (b & B64_PAD_A) out->buttons |= GAME_IN_JUMP;
 if (b & B64_PAD_B) out->buttons |= GAME_IN_USE;
 if (b & B64_PAD_L) out->buttons |= GAME_IN_CROUCH;
 if (pressed & B64_PAD_LEFT) out->buttons |= GAME_IN_PREVWEAPON;
 if (pressed & B64_PAD_RIGHT) out->buttons |= GAME_IN_NEXTWEAPON;
 if (pressed & B64_PAD_UP) out->buttons |= GAME_IN_WEAPONMODE;
 if (pressed & B64_PAD_DOWN) out->buttons |= GAME_IN_USEITEM;
}
/* GAME_PAD_DUKE (docs/controls.md, docs/specs/duke-sim.md 2.4, provisional
 * until the cart's play check): SW's shape, R a shift; RUN never set. */
static void duke_game(b64_input_t pad, uint16_t held, game_input_t *out)
{
 uint16_t b = pad.buttons, pressed = (uint16_t)(b & ~held);
 int32_t forward = dead(pad.y) * 2048 / 80;
 out->forward = (int16_t)(forward > 2048 ? 2048 : forward < -2048 ? -2048 : forward);
 /* avel 30 at full stick: 60 angle units per tick. */
 out->turn = dead(pad.x) * 24576;
 if (b & B64_PAD_Z) out->buttons |= GAME_IN_FIRE;
 if (pressed & B64_PAD_START) out->buttons |= GAME_IN_PAUSE;
 if (b & B64_PAD_R) {
  if (b & B64_PAD_C_UP) out->buttons |= GAME_IN_LOOKUP;
  if (b & B64_PAD_C_DOWN) out->buttons |= GAME_IN_LOOKDOWN;
  if (b & B64_PAD_C_LEFT) out->buttons |= GAME_IN_LOOKLEFT;
  if (b & B64_PAD_C_RIGHT) out->buttons |= GAME_IN_LOOKRIGHT;
  if (pressed & B64_PAD_LEFT) out->buttons |= GAME_IN_PREVITEM;
  if (pressed & B64_PAD_RIGHT) out->buttons |= GAME_IN_NEXTITEM;
  if (pressed & B64_PAD_DOWN) out->buttons |= GAME_IN_HOLSTER;
  if (pressed & B64_PAD_UP) out->buttons |= GAME_IN_SPIN180;
  if (pressed & B64_PAD_L) out->item = 4;     /* jetpack */
  if (pressed & B64_PAD_B) out->item = 1;     /* medkit */
  if (pressed & B64_PAD_A) out->item = 5;     /* night vision */
  return;
 }
 if (b & B64_PAD_C_LEFT) out->strafe += 2048;
 if (b & B64_PAD_C_RIGHT) out->strafe -= 2048;
 if ((b & B64_PAD_C_UP) && (b & B64_PAD_C_DOWN)) out->buttons |= GAME_IN_LOOKCENTER;
 else if (b & B64_PAD_C_UP) out->buttons |= GAME_IN_AIMUP;
 else if (b & B64_PAD_C_DOWN) out->buttons |= GAME_IN_AIMDOWN;
 if (b & B64_PAD_A) out->buttons |= GAME_IN_JUMP;
 if (b & B64_PAD_B) out->buttons |= GAME_IN_USE;
 if (b & B64_PAD_L) out->buttons |= GAME_IN_CROUCH;
 if (pressed & B64_PAD_LEFT) out->buttons |= GAME_IN_PREVWEAPON;
 if (pressed & B64_PAD_RIGHT) out->buttons |= GAME_IN_NEXTWEAPON;
 if (pressed & B64_PAD_UP) out->buttons |= GAME_IN_QUICKKICK;
 if (pressed & B64_PAD_DOWN) out->buttons |= GAME_IN_USEITEM;
}
#endif
void b64_input_game(b64_input_t pad, uint16_t held, game_input_t *out)
{
 uint16_t b = pad.buttons, pressed = (uint16_t)(b & ~held);
 int32_t forward = dead(pad.y) * 2048 / 80;
 memset(out, 0, sizeof(*out));
#if B64_SW
 if (pad_layout == GAME_PAD_SW) { sw_game(pad, held, out); return; }
 if (pad_layout == GAME_PAD_DUKE) { duke_game(pad, held, out); return; }
#endif
 out->forward = (int16_t)(forward > 2048 ? 2048 : forward < -2048 ? -2048 : forward);
 /* 32 angle units per tick at full stick, right turns toward larger angles. */
 out->turn = dead(pad.x) * 26214;
 if (b & B64_PAD_C_LEFT) out->strafe += 2048;
 if (b & B64_PAD_C_RIGHT) out->strafe -= 2048;
 if ((b & B64_PAD_C_UP) && (b & B64_PAD_C_DOWN)) out->buttons |= GAME_IN_LOOKCENTER;
 else if (b & B64_PAD_C_UP) out->look = 4 << 16;
 else if (b & B64_PAD_C_DOWN) out->look = -(4 << 16);
 if (b & B64_PAD_Z) out->buttons |= GAME_IN_FIRE;
 if (b & B64_PAD_R) out->buttons |= GAME_IN_ALTFIRE;
 if (b & B64_PAD_A) out->buttons |= GAME_IN_JUMP;
 if (pressed & B64_PAD_B) out->buttons |= GAME_IN_USE;
 if (b & B64_PAD_L) out->buttons |= GAME_IN_CROUCH;
 if (pressed & B64_PAD_RIGHT) out->buttons |= GAME_IN_NEXTWEAPON;
 if (pressed & B64_PAD_LEFT) out->buttons |= GAME_IN_PREVWEAPON;
 if (pressed & B64_PAD_UP) out->buttons |= GAME_IN_PREVITEM;
 if (pressed & B64_PAD_DOWN) out->buttons |= GAME_IN_USEITEM;
 if (pressed & B64_PAD_START) out->buttons |= GAME_IN_PAUSE;
 out->buttons |= GAME_IN_RUN;
}
uint32_t b64_input_connected(void) { return sys_pad_connected(); }
