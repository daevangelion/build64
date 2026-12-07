/* SPDX-License-Identifier: MIT */
/* Scene-test source for test/run/duke-view.py (docs/specs/duke-view.md 13):
 * map scenes without a game write into the loaded map what Duke Nukem 3D's
 * game would, before the first frame, so the posed pictures can be compared
 * with the engine's overrides of the same thing:
 *   DUKEVIEW_BREAK=W        wall W broken as the game breaks a mirror (3.4):
 *                           over-picture 70, cstat bit 4 cleared
 *   DUKEVIEW_PAN=X,Y,S...   the ceilings of sectors S... panned X, Y (6.3)
 * Without either it changes nothing. Not part of any normal build. */
#include <stdlib.h>
#include <string.h>
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/core/log.h"
void b64_scene_test_map(void)
{
 const char *brk=getenv("DUKEVIEW_BREAK"),*pan=getenv("DUKEVIEW_PAN");
 if(brk && *brk) {
  long w=strtol(brk,NULL,10);
  if(w<0 || w>=numwalls)sys_error("dukeview: wall %ld",w);
  wall[w].overpicnum=70; wall[w].cstat=(uint16_t)(wall[w].cstat&~CSTAT_WALL_MASKED);
  log_printf("dukeview: wall %ld broken\n",w);
 }
 if(pan && *pan) {
  char *at; long x=strtol(pan,&at,10),y,s; unsigned n=0;
  if(*at!=',')sys_error("dukeview: DUKEVIEW_PAN");
  y=strtol(at+1,&at,10);
  while(*at==',') {
   s=strtol(at+1,&at,10);
   if(s<0 || s>=numsectors)sys_error("dukeview: sector %ld",s);
   sector[s].ceilingxpanning=(uint8_t)x; sector[s].ceilingypanning=(uint8_t)y; ++n;
  }
  log_printf("dukeview: %u ceilings panned %ld,%ld\n",n,x,y);
 }
}
