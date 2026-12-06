/* SPDX-License-Identifier: MIT */
/* Sprite lists (docs/specs/build-sprites.md): two families of linked lists
 * over the sprite table, in one of two disciplines chosen at start-up.
 *
 * Passive statuses (build_sprite_passive_status): per sector, a third list
 * of the sprites on its sector list whose status is not passive, in
 * sector-list order, singly linked (2 bytes per sector and per sprite slot).
 * Only the list functions here change it: a sprite appended to a sector
 * list is appended to it, one inserted at the head goes to its head, one
 * whose status turns non-passive goes after the last listed sprite before
 * it in the sector list; a sprite leaving its sector list or turning
 * passive leaves it. The sector sprite walks of getzrange, clipmove and
 * hitscan follow it when their mask is within WORLD_PASSIVE_BITS: a
 * passive sprite fails such a mask by the declaration, so the walk meets
 * the same sprites that pass the mask, in the same order. */
#include <string.h>
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/wintern.h"

static int8_t chosen = -1; /* BUILD_LISTS_*, -1 until the game chooses */
static int tail_lists;     /* chosen == BUILD_LISTS_TAIL */

void build_set_spritelists(int discipline)
{
 if (discipline != BUILD_LISTS_HEAD && discipline != BUILD_LISTS_TAIL)
  sys_error("world: sprite list discipline %d", discipline);
 /* The lists of a bound map are in one discipline; they cannot change under it. */
 if (sector && discipline != chosen) sys_error("world: sprite list discipline changed while a map is bound");
 chosen = (int8_t)discipline;
 tail_lists = discipline == BUILD_LISTS_TAIL;
}

void world_lists_require_discipline(void)
{ if (chosen < 0) sys_error("world: sprite list discipline not chosen (build_set_spritelists)"); }
int world_lists_tail(void) { return tail_lists; }

/* Reports an input outside the function's domain; 1 when it is. */
static int outside(int condition, const char *function)
{
 if (condition) build_domain_fault(function);
 return condition;
}
static inline int sprite_ok(int32_t i) { return (uint32_t)i < (uint32_t)build_spritepool; }
static inline int status_ok(int32_t t) { return (uint32_t)t < (uint32_t)MAXSTATUS; }

/* ---- passive statuses ---- */
static uint8_t passive[MAXSTATUS / 8];
static int32_t passive_count;
int16_t *world_side_head, *world_side_next; /* [numsectors], [pool] */
enum { SIDE_OFF = -2, SIDE_STATUS = WORLD_SIDE_STATUS, SIDE_TAIL = WORLD_SIDE_TAIL, SIDE_HEAD = WORLD_SIDE_HEAD }; /* next of a sprite on no list: SIDE_OFF */
static inline int status_passive(int32_t t) { return status_ok(t) && ((passive[t >> 3] >> (t & 7)) & 1); }

void build_sprite_passive_status(int16_t statnum)
{
 if (!status_ok(statnum)) sys_error("world: passive status %d outside 0..%d", statnum, MAXSTATUS - 1);
 if (status_passive(statnum)) return;
 /* The bound map's storage has no lists for it. */
 if (sector) sys_error("world: passive status %d declared while a map is bound", statnum);
 passive[statnum >> 3] |= (uint8_t)(1u << (statnum & 7));
 ++passive_count;
}
int build_sprite_status_passive(int16_t statnum) { return status_passive(statnum); }

uint32_t world_side_bytes(int32_t numsectors_, int32_t spritepool)
{ return passive_count ? 2u * (uint32_t)numsectors_ + 2u * (uint32_t)spritepool : 0u; }

void world_side_bind(void *memory)
{
 if (!passive_count) { world_side_head = world_side_next = NULL; return; }
 world_side_head = memory;
 world_side_next = world_side_head + numsectors;
}

/* The lists are singly linked and short (the sprites that can block):
 * finding an end or a predecessor walks them. */
static void side_link(int32_t s, int16_t after, int16_t x)
{
 int16_t *at = after < 0 ? &world_side_head[s] : &world_side_next[after];
 world_side_next[x] = *at; *at = x;
}
static int16_t side_last(int32_t s)
{
 int16_t i, last = -1;
 for (i = world_side_head[s]; i >= 0; i = world_side_next[i]) last = i;
 return last;
}
static void side_unlink(int32_t s, int16_t x)
{
 int16_t *at = &world_side_head[s];
 while (*at >= 0 && *at != x) at = &world_side_next[*at];
 if (*at == x) *at = world_side_next[x];
 world_side_next[x] = SIDE_OFF;
}

/* The last listed sprite before x in sector s's sprite list, or -1. */
static int16_t side_before(int32_t s, int16_t x)
{
 int16_t i, last = -1;
 for (i = headspritesect[s]; i >= 0 && i != x; i = nextspritesect[i]) if (world_side_next[i] != SIDE_OFF) last = i;
 return last;
}

/* After a list function changed sprite x, which was in sector `from`
 * before: how is SIDE_TAIL or SIDE_HEAD when x was put at that end of its
 * sector list, SIDE_STATUS when its place there did not change. */
void world_side_fix(int16_t x, int32_t from, int how)
{
 int32_t s;
 int on, want;
 if (!world_side_next) return;
 s = sprite[x].sectnum;
 on = world_side_next[x] != SIDE_OFF;
 want = s >= 0 && s < numsectors && !status_passive(sprite[x].statnum);
 if (on && (how != SIDE_STATUS || !want)) {
  /* `from` holds it unless the lists were written without build_sprites_restored. */
  if (from >= 0 && from < numsectors) side_unlink(from, x);
  world_side_next[x] = SIDE_OFF;
  on = 0;
 }
 if (!want || on) return;
 side_link(s, how == SIDE_HEAD ? -1 : how == SIDE_TAIL ? side_last(s) : side_before(s, x), x);
}

/* The per-sector lists from the sector lists. */
static void side_rebuild(void)
{
 int32_t s, i;
 if (!world_side_next) return;
 for (i = 0; i < build_spritepool; ++i) world_side_next[i] = SIDE_OFF;
 for (s = 0; s < numsectors; ++s) {
  int16_t *at = &world_side_head[s];
  for (i = headspritesect[s]; i >= 0; i = nextspritesect[i])
   if (!status_passive(sprite[i].statnum)) { *at = (int16_t)i; at = &world_side_next[i]; }
  *at = -1;
 }
}

void build_sprites_restored(void) { side_rebuild(); }

#if WORLD_VERIFY
void world_side_check(int32_t s, uint32_t sprmask, const char *function)
{
 int32_t i, k = world_side_head[s];
 for (i = headspritesect[s]; i >= 0; i = nextspritesect[i]) {
  const spritetype *p = &sprite[i];
  if (status_passive(p->statnum)) {
   if (p->cstat & sprmask)
    sys_error("world: %s skipped sprite %ld of passive status %d with cstat %d (mask %lu) at totalclock %ld: "
              "build_sprite_passive_status declared that status never blocks", function, (long)i, p->statnum, p->cstat,
              (unsigned long)sprmask, (long)totalclock);
   continue;
  }
  if (k != i)
   sys_error("world: %s: sector %ld lists sprite %ld where its sprite list has %ld: a list or status write without "
             "build_sprites_restored", function, (long)s, (long)k, (long)i);
  k = world_side_next[k];
 }
 if (k >= 0)
  sys_error("world: %s: sector %ld lists sprite %ld after its sprite list ends: a list or status write without "
            "build_sprites_restored", function, (long)s, (long)k);
}
#endif

/* ---- tail discipline (section 3): prev of the head is the tail ---- */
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

/* ---- head discipline (section 5): prev of the head is -1 ---- */
static void head_insert(int16_t *head, int16_t *prev, int16_t *next, int16_t x)
{
 prev[x] = -1; next[x] = *head;
 if (*head >= 0) prev[*head] = x;
 *head = x;
}
static void end_insert(int16_t *head, int16_t *prev, int16_t *next, int16_t x, int16_t last)
{
 next[x] = -1; prev[x] = last;
 if (last >= 0) next[last] = x; else *head = x;
}
static void head_remove(int16_t *head, int16_t *prev, int16_t *next, int16_t x)
{
 int16_t p = prev[x], n = next[x];
 if (p >= 0) next[p] = n; else *head = n;
 if (n >= 0) prev[n] = p;
}

static void clear_heads(void)
{
 int32_t i;
 for (i = 0; i <= numsectors; ++i) headspritesect[i] = -1;
 for (i = 0; i <= MAXSTATUS; ++i) headspritestat[i] = -1;
}

/* Slots from `first` up go to the free list in index order. In the head
 * discipline a free sprite is also chained as "sector numsectors", the
 * value that stands for no sector there. */
static void free_from(int32_t first)
{
 int32_t i;
 for (i = first; i < build_spritepool; ++i) {
  int16_t x = (int16_t)i;
  if (tail_lists) {
   sprite[i].sectnum = -1; sprite[i].xvel = -1;
   tail_append(&headspritestat[MAXSTATUS], prevspritestat, nextspritestat, x);
  } else {
   int16_t last = i > first ? (int16_t)(i - 1) : -1;
   sprite[i].sectnum = numsectors;
   end_insert(&headspritestat[MAXSTATUS], prevspritestat, nextspritestat, x, last);
   end_insert(&headspritesect[numsectors], prevspritesect, nextspritesect, x, last);
  }
  sprite[i].statnum = MAXSTATUS;
 }
}

void initspritelists(void)
{
 clear_heads();
 free_from(0);
 Numsprites = 0;
 side_rebuild();
}

void world_lists_load(int32_t numsprites)
{
 int32_t i;
 clear_heads();
 for (i = 0; i < numsprites; ++i) {
  int16_t x = (int16_t)i, s = sprite[i].sectnum, t = sprite[i].statnum;
  if (s < 0 || s >= numsectors || t < 0 || t >= MAXSTATUS)
   sys_error("world: map sprite %ld sector %d status %d", (long)i, s, t);
  if (tail_lists) {
   tail_append(&headspritestat[t], prevspritestat, nextspritestat, x);
   tail_append(&headspritesect[s], prevspritesect, nextspritesect, x);
  } else {
   head_insert(&headspritestat[t], prevspritestat, nextspritestat, x);
   head_insert(&headspritesect[s], prevspritesect, nextspritesect, x);
  }
 }
 free_from(numsprites);
 Numsprites = numsprites;
 side_rebuild();
}

int32_t insertsprite(int16_t sectnum, int16_t statnum)
{
 int16_t x = headspritestat[MAXSTATUS];
 /* Shadow Warrior's pool (3,072) is smaller than the original's 4,096, whose
  * game never meets a full pool at these counts: a full pool is fatal there,
  * naming the pool (Main, 2026-12-06). Blood's gets -1. */
 if (x < 0 && (world_3dr & WORLD_3DR_POOLFULL))
  sys_error("world: sprite pool full: insertsprite with all %ld slots live (%ld sprites)", (long)build_spritepool,
            (long)Numsprites);
 if (tail_lists) {
  if (outside(!world_sector_ok(sectnum) || statnum < 0 || statnum > MAXSTATUS, "insertsprite")) return -1;
  if (x < 0) return -1;
  tail_remove(&headspritestat[MAXSTATUS], prevspritestat, nextspritestat, x);
  memset(&sprite[x], 0, sizeof(spritetype));
  tail_append(&headspritestat[statnum], prevspritestat, nextspritestat, x);
  tail_append(&headspritesect[sectnum], prevspritesect, nextspritesect, x);
 } else {
  if (statnum >= MAXSTATUS || x < 0) return -1;
  if (outside(!world_sector_ok(sectnum) || statnum < 0, "insertsprite")) return -1;
  head_remove(&headspritestat[MAXSTATUS], prevspritestat, nextspritestat, x);
  head_remove(&headspritesect[numsectors], prevspritesect, nextspritesect, x);
  head_insert(&headspritestat[statnum], prevspritestat, nextspritestat, x);
  head_insert(&headspritesect[sectnum], prevspritesect, nextspritesect, x);
 }
 sprite[x].statnum = statnum; sprite[x].sectnum = sectnum;
 ++Numsprites;
 world_side_fix(x, -1, tail_lists ? SIDE_TAIL : SIDE_HEAD);
 return x;
}

int32_t deletesprite(int16_t spritenum)
{
 spritetype *p;
 int32_t from;
 if (outside(!sprite_ok(spritenum), "deletesprite")) return -1;
 p = &sprite[spritenum];
 from = p->sectnum;
 if (tail_lists) {
  /* A free sprite, or a record whose list fields were overwritten. */
  if (outside(!status_ok(p->statnum) || !world_sector_ok(p->sectnum), "deletesprite")) return -1;
  tail_remove(&headspritestat[p->statnum], prevspritestat, nextspritestat, spritenum);
  tail_remove(&headspritesect[p->sectnum], prevspritesect, nextspritesect, spritenum);
  tail_append(&headspritestat[MAXSTATUS], prevspritestat, nextspritestat, spritenum);
  p->statnum = MAXSTATUS; p->sectnum = -1;
  --Numsprites;
  world_side_fix(spritenum, from, SIDE_TAIL);
  return spritenum;
 }
 if (p->statnum == MAXSTATUS) return -1;
 if (outside(!status_ok(p->statnum) || !world_sector_ok(p->sectnum), "deletesprite")) return -1;
 head_remove(&headspritestat[p->statnum], prevspritestat, nextspritestat, spritenum);
 head_remove(&headspritesect[p->sectnum], prevspritesect, nextspritesect, spritenum);
 head_insert(&headspritestat[MAXSTATUS], prevspritestat, nextspritestat, spritenum);
 head_insert(&headspritesect[numsectors], prevspritesect, nextspritesect, spritenum);
 p->statnum = MAXSTATUS; p->sectnum = numsectors;
 --Numsprites;
 world_side_fix(spritenum, from, SIDE_HEAD);
 return 0;
}

int32_t changespritesect(int16_t spritenum, int16_t newsectnum)
{
 spritetype *p;
 int32_t from;
 if (outside(!sprite_ok(spritenum), "changespritesect")) return -1;
 p = &sprite[spritenum];
 from = p->sectnum;
 if (tail_lists) {
  if (outside(!world_sector_ok(newsectnum) || !world_sector_ok(p->sectnum), "changespritesect")) return -1;
  tail_remove(&headspritesect[p->sectnum], prevspritesect, nextspritesect, spritenum);
  tail_append(&headspritesect[newsectnum], prevspritesect, nextspritesect, spritenum);
 } else {
  if (newsectnum < 0 || newsectnum > numsectors || p->statnum == MAXSTATUS) return -1;
  if (p->sectnum == newsectnum) return 0;
  if (outside(p->sectnum < 0 || p->sectnum > numsectors, "changespritesect")) return -1;
  head_remove(&headspritesect[p->sectnum], prevspritesect, nextspritesect, spritenum);
  head_insert(&headspritesect[newsectnum], prevspritesect, nextspritesect, spritenum);
 }
 p->sectnum = newsectnum;
 world_side_fix(spritenum, from, tail_lists ? SIDE_TAIL : SIDE_HEAD);
 return 0;
}

int32_t changespritestat(int16_t spritenum, int16_t newstatnum)
{
 spritetype *p;
 if (outside(!sprite_ok(spritenum), "changespritestat")) return -1;
 p = &sprite[spritenum];
 if (tail_lists) {
  if (outside(!status_ok(newstatnum) || !status_ok(p->statnum), "changespritestat")) return -1;
  tail_remove(&headspritestat[p->statnum], prevspritestat, nextspritestat, spritenum);
  tail_append(&headspritestat[newstatnum], prevspritestat, nextspritestat, spritenum);
 } else {
  if (newstatnum < 0 || newstatnum > MAXSTATUS || p->statnum == MAXSTATUS) return -1;
  if (p->statnum == newstatnum) return 0;
  if (outside(!status_ok(p->statnum), "changespritestat")) return -1;
  head_remove(&headspritestat[p->statnum], prevspritestat, nextspritestat, spritenum);
  head_insert(&headspritestat[newstatnum], prevspritestat, nextspritestat, spritenum);
 }
 p->statnum = newstatnum;
 world_side_fix(spritenum, p->sectnum, SIDE_STATUS);
 return 0;
}

int32_t setsprite(int16_t spritenum, const vec3_t *newpos)
{
 spritetype *p;
 int16_t s;
 if (outside(!sprite_ok(spritenum), "setsprite")) return -1;
 p = &sprite[spritenum];
 if (newpos != &p->xyz) p->xyz = *newpos;
 s = p->sectnum;
 updatesector(newpos->x, newpos->y, &s);
 if (s < 0) return -1;
 if (s != p->sectnum) changespritesect(spritenum, s);
 return 0;
}

int32_t setspritez(int16_t spritenum, int32_t x, int32_t y, int32_t z)
{
 spritetype *p;
 int16_t s;
 if (outside(!sprite_ok(spritenum), "setspritez")) return -1;
 p = &sprite[spritenum];
 p->x = x; p->y = y; p->z = z;
 s = p->sectnum;
 updatesectorz(x, y, z, &s);
 if (s < 0) return -1;
 if (s != p->sectnum) changespritesect(spritenum, s);
 return 0;
}
