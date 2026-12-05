/* SPDX-License-Identifier: MIT */
/* The online client's reserved sprite slots (include/b64/build.h
 * build_net_*, docs/design/net-qw.md 4.2.3-4.2.5 and 9.4), code unit `net`
 * (engine/code/units.def): only the QW client calls them. Tail discipline
 * only (Blood's, D13). A reserved slot is present (in its sector's chain at
 * the place its entry key gives, and in its status list) or absent
 * (statnum MAXSTATUS, sectnum -1, on no list and never on the free list, so
 * insertsprite hands out client slots only). A sector chain keeps the
 * reserved slots in ascending key order; a client slot in a chain counts as
 * older than any reserved one placed after it. */
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"

static int32_t first_local;
static const uint32_t *keys;

static void tail_append(int16_t *head, int16_t *prev, int16_t *next, int16_t x)
{
 if (*head < 0) { *head = x; prev[x] = x; next[x] = -1; return; }
 { int16_t last = prev[*head]; next[last] = x; prev[x] = last; next[x] = -1; prev[*head] = x; }
}
static void tail_remove(int16_t *head, int16_t *prev, int16_t *next, int16_t x)
{
 int16_t p = prev[x], n = next[x];
 if (*head == x) { *head = n; if (n >= 0) prev[n] = p; }
 else if (n < 0) { next[p] = -1; prev[*head] = p; }
 else { next[p] = n; prev[n] = p; }
}
static void reserved(int32_t i, const char *function)
{
 if (!keys || i < 0 || i >= first_local) sys_error("world: %s: slot %ld is not a reserved slot", function, (long)i);
}

void build_net_reserve(int32_t first, const uint32_t *k)
{
 int32_t i;
 if (!sector || !world_lists_tail() || first < 0 || first > build_spritepool || !k)
  sys_error("world: build_net_reserve %ld of %ld (bound map, tail lists and keys needed)", (long)first,
            (long)build_spritepool);
 first_local = first; keys = k;
 /* The free list again, of the client slots only. */
 headspritestat[MAXSTATUS] = -1;
 for (i = 0; i < build_spritepool; ++i) {
  if (sprite[i].statnum != MAXSTATUS) continue;
  if (i < first) sprite[i].sectnum = -1;
  else tail_append(&headspritestat[MAXSTATUS], prevspritestat, nextspritestat, (int16_t)i);
 }
}

/* Into sector s's chain after the last member with a key not above x's
 * (a scan from the tail), else at the head. */
static void link_at_key(int16_t x, int16_t s)
{
 int16_t h = headspritesect[s], at;
 if (h < 0) { headspritesect[s] = x; prevspritesect[x] = x; nextspritesect[x] = -1; return; }
 for (at = prevspritesect[h];; at = prevspritesect[at]) {
  if (at >= first_local || keys[at] <= keys[x]) break;
  if (at == h) { at = -1; break; }
 }
 if (at < 0) {
  prevspritesect[x] = prevspritesect[h]; nextspritesect[x] = h; prevspritesect[h] = x; headspritesect[s] = x;
 } else {
  int16_t n = nextspritesect[at];
  nextspritesect[at] = x; prevspritesect[x] = at; nextspritesect[x] = n;
  if (n >= 0) prevspritesect[n] = x; else prevspritesect[h] = x;
 }
}

/* Off both lists; its per-sector list entry too. */
static void unlink_slot(int16_t i)
{
 spritetype *p = &sprite[i];
 int32_t from = p->sectnum;
 tail_remove(&headspritesect[from], prevspritesect, nextspritesect, i);
 tail_remove(&headspritestat[p->statnum], prevspritestat, nextspritestat, i);
 p->sectnum = -1;
 world_side_fix(i, from, WORLD_SIDE_TAIL);
}

void build_net_sprite_set(int16_t index, int16_t sectnum, int16_t statnum)
{
 spritetype *p;
 reserved(index, "build_net_sprite_set");
 if (!world_sector_ok(sectnum) || statnum < 0 || statnum >= MAXSTATUS)
  sys_error("world: build_net_sprite_set %d sector %d status %d", index, sectnum, statnum);
 p = &sprite[index];
 if (p->statnum != MAXSTATUS) unlink_slot(index);
 else ++Numsprites;
 link_at_key(index, sectnum);
 tail_append(&headspritestat[statnum], prevspritestat, nextspritestat, index);
 p->sectnum = sectnum; p->statnum = statnum;
 world_side_fix(index, -1, WORLD_SIDE_STATUS);
}

void build_net_sprite_clear(int16_t index)
{
 reserved(index, "build_net_sprite_clear");
 if (sprite[index].statnum == MAXSTATUS) return;
 unlink_slot(index);
 sprite[index].statnum = MAXSTATUS;
 --Numsprites;
}

void build_net_relink(const uint8_t *present)
{
 int32_t i;
 reserved(0, "build_net_relink");
 for (i = 0; i <= numsectors; ++i) headspritesect[i] = -1;
 for (i = 0; i <= MAXSTATUS; ++i) headspritestat[i] = -1;
 Numsprites = 0;
 for (i = 0; i < build_spritepool; ++i) {
  spritetype *p = &sprite[i];
  int16_t x = (int16_t)i;
  if (i < first_local && (present[i >> 3] >> (i & 7) & 1)) {
   if (!world_sector_ok(p->sectnum) || p->statnum < 0 || p->statnum >= MAXSTATUS)
    sys_error("world: build_net_relink: slot %ld sector %d status %d", (long)i, p->sectnum, p->statnum);
   link_at_key(x, p->sectnum);
   tail_append(&headspritestat[p->statnum], prevspritestat, nextspritestat, x);
   ++Numsprites;
  } else {
   p->sectnum = -1; p->statnum = MAXSTATUS;
   if (i >= first_local) { p->xvel = -1; tail_append(&headspritestat[MAXSTATUS], prevspritestat, nextspritestat, x); }
  }
 }
 build_sprites_restored();
}

int build_net_present(int16_t index)
{ return keys && index >= 0 && index < first_local && sprite[index].statnum != MAXSTATUS; }
