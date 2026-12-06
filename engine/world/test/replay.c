/* SPDX-License-Identifier: MIT */
/* Replay of the recorded oracle calls against engine/world (architecture
 * section 9 item 5). Reads, at run time, the world snapshots and call files
 * of fixtures/api-harness (docs/specs/build-collision.md appendix A) and
 * fixtures/snap + fixtures/api (docs/specs/oracle-fixtures.md), calls the
 * engine and prints per function: calls, exact matches, first mismatches. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/build.h"
#include "b64/eng.h"
#include "b64/res.h"
#include "engine/world/wintern.h"
#include "engine/world/test/support.h"
#include "engine/res/maskbits.h"
#include "engine/res/lz.h"

enum { CANARY = 0x55555555, MAXVALUES = 24, MAXFUNCTIONS = 40 };

typedef void (*call_fn)(const int32_t *in, int32_t *out);
typedef struct {
 const char *name;
 int inputs, outputs;   /* per record; outputs < 0: dragpoint's wall list */
 int probe;             /* function number in a .probe file, 0 for none */
 call_fn call;
 long calls, exact, shown;
} function_t;

static int verbose = 3;
/* What every pointer output holds before a call, so that an output the
 * function does not write compares equal to the recording: the canary of
 * the api-harness files (build-collision.md appendix A.2), or the presets
 * of the .probe files (oracle-fixtures.md section 7). */
static int32_t preset32 = CANARY;
static int16_t preset16 = 0x5555;

/* ---- the calls; outputs in the order of the api-harness files ---- */
static void c_inside(const int32_t *in, int32_t *out) { out[0] = inside(in[0], in[1], (int16_t)in[2]); }
static void c_updatesector(const int32_t *in, int32_t *out)
{ int16_t s = (int16_t)in[2]; updatesector(in[0], in[1], &s); out[0] = s; }
static void c_updatesectorz(const int32_t *in, int32_t *out)
{ int16_t s = (int16_t)in[3]; updatesectorz(in[0], in[1], in[2], &s); out[0] = s; }
static void c_getzsofslope(const int32_t *in, int32_t *out)
{ getzsofslope((int16_t)in[0], in[1], in[2], &out[0], &out[1]); }
static void c_getceilzofslope(const int32_t *in, int32_t *out) { out[0] = getceilzofslope((int16_t)in[0], in[1], in[2]); }
static void c_getflorzofslope(const int32_t *in, int32_t *out) { out[0] = getflorzofslope((int16_t)in[0], in[1], in[2]); }
static void c_alignceilslope(const int32_t *in, int32_t *out)
{
 sectortype saved = sector[in[0]];
 alignceilslope((int16_t)in[0], in[1], in[2], in[3]);
 out[0] = sector[in[0]].ceilingheinum; out[1] = sector[in[0]].ceilingstat;
 sector[in[0]] = saved;
}
static void c_alignflorslope(const int32_t *in, int32_t *out)
{
 sectortype saved = sector[in[0]];
 alignflorslope((int16_t)in[0], in[1], in[2], in[3]);
 out[0] = sector[in[0]].floorheinum; out[1] = sector[in[0]].floorstat;
 sector[in[0]] = saved;
}
static void c_nextsectorneighborz(const int32_t *in, int32_t *out)
{ out[0] = nextsectorneighborz((int16_t)in[0], in[1], (int16_t)in[2], (int16_t)in[3]); }
static void c_rotatepoint(const int32_t *in, int32_t *out)
{
 vec2_t pivot, p, r;
 pivot.x = in[0]; pivot.y = in[1]; p.x = in[2]; p.y = in[3];
 rotatepoint(pivot, p, (int16_t)in[4], &r);
 out[0] = r.x; out[1] = r.y;
}
static void c_getwalldist(const int32_t *in, int32_t *out)
{
 vec2_t p, c;
 p.x = in[0]; p.y = in[1];
 out[0] = getwalldistpoint(p, in[2], &c); out[1] = c.x; out[2] = c.y;
 if (getwalldist(p, in[2]) != out[0]) out[0] = CANARY;
}
static void c_getsectordist(const int32_t *in, int32_t *out)
{
 vec2_t p, c;
 p.x = in[0]; p.y = in[1];
 out[0] = getsectordist(p, in[2], &c); out[1] = c.x; out[2] = c.y;
}
static void c_clipinsideboxline(const int32_t *in, int32_t *out)
{ out[0] = clipinsideboxline(in[0], in[1], in[2], in[3], in[4], in[5], in[6]); }
static void c_clipinsidebox(const int32_t *in, int32_t *out)
{ vec2_t p; p.x = in[0]; p.y = in[1]; out[0] = clipinsidebox(p, in[2], in[3]); }
static void c_rintersect(const int32_t *in, int32_t *out)
{ out[0] = rintersect(in[0], in[1], in[2], in[3], in[4], in[5], in[6], in[7], in[8], in[9], &out[1], &out[2], &out[3]); }
static void c_rayintersect(const int32_t *in, int32_t *out)
{ out[0] = rayintersect(in[0], in[1], in[2], in[3], in[4], in[5], in[6], in[7], in[8], in[9], &out[1], &out[2], &out[3]); }
static void c_lintersect(const int32_t *in, int32_t *out)
{ out[0] = lintersect(in[0], in[1], in[2], in[3], in[4], in[5], in[6], in[7], in[8], in[9], &out[1], &out[2], &out[3]); }
static void c_getzrange(const int32_t *in, int32_t *out)
{ getzrange(in[0], in[1], in[2], (int16_t)in[3], &out[0], &out[1], &out[2], &out[3], in[4], (uint32_t)in[5]); }
static void c_hitscan(const int32_t *in, int32_t *out)
{
 vec3_t from;
 hitdata_t hit;
 from.x = in[0]; from.y = in[1]; from.z = in[2];
 hit.x = hit.y = hit.z = preset32; hit.sect = hit.wall = hit.sprite = preset16;
 hitscangoal.x = in[8]; hitscangoal.y = in[9];
 out[0] = hitscan(&from, (int16_t)in[3], in[4], in[5], in[6], &hit, (uint32_t)in[7]);
 out[1] = hit.sect; out[2] = hit.wall; out[3] = hit.sprite; out[4] = hit.x; out[5] = hit.y; out[6] = hit.z;
}
static void c_cansee9(const int32_t *in, int32_t *out)
{ out[0] = world_cansee(in[0], in[1], in[2], (int16_t)in[3], in[4], in[5], in[6], (int16_t)in[7], (uint32_t)in[8]); }
static void c_cansee(const int32_t *in, int32_t *out)
{ out[0] = cansee(in[0], in[1], in[2], (int16_t)in[3], in[4], in[5], in[6], (int16_t)in[7]); }
static void c_neartag(const int32_t *in, int32_t *out)
{
 int16_t s = preset16, w = preset16, p = preset16;
 neartag(in[0], in[1], in[2], (int16_t)in[3], (int16_t)in[4], &s, &w, &p, &out[3], in[5], (uint8_t)in[6], NULL);
 out[0] = s; out[1] = w; out[2] = p;
}
static void c_clipmove(const int32_t *in, int32_t *out)
{
 int16_t s = (int16_t)in[3];
 out[1] = in[0]; out[2] = in[1]; out[3] = in[2];
 clipmoveboxtracenum = in[10];
 out[0] = clipmove(&out[1], &out[2], &out[3], &s, in[4], in[5], in[6], in[7], in[8], (uint32_t)in[9]);
 out[4] = s;
}
static void c_pushmove(const int32_t *in, int32_t *out)
{
 int16_t s = (int16_t)in[3];
 out[1] = in[0]; out[2] = in[1]; out[3] = in[2];
 out[0] = pushmove(&out[1], &out[2], &out[3], &s, in[4], in[5], in[6], (uint32_t)in[7]);
 out[4] = s;
}
/* .probe order of the two movers: x y z sectnum, then the return value. */
static void c_clipmove_probe(const int32_t *in, int32_t *out)
{ int32_t t[5]; c_clipmove(in, t); out[0] = t[1]; out[1] = t[2]; out[2] = t[3]; out[3] = t[4]; out[4] = t[0]; }
static void c_pushmove_probe(const int32_t *in, int32_t *out)
{ int32_t t[5]; c_pushmove(in, t); out[0] = t[1]; out[1] = t[2]; out[2] = t[3]; out[3] = t[4]; out[4] = t[0]; }
static void c_ksqrt(const int32_t *in, int32_t *out) { out[0] = ksqrt((uint32_t)in[0]); }
static void c_getangle(const int32_t *in, int32_t *out) { out[0] = getangle(in[0], in[1]); }
static void c_krand(const int32_t *in, int32_t *out) { randomseed = in[0]; out[0] = krand(); out[1] = randomseed; }
static void c_wrand(const int32_t *in, int32_t *out)
{ build_wrandstate = (uint32_t)in[0]; out[0] = wrand(); out[1] = (int32_t)build_wrandstate; }
static void c_mulscale(const int32_t *in, int32_t *out) { out[0] = mulscale(in[0], in[1], in[2]); }
static void c_divscale(const int32_t *in, int32_t *out) { out[0] = divscale(in[0], in[1], in[2]); }
static void c_scale(const int32_t *in, int32_t *out) { out[0] = scale(in[0], in[1], in[2]); }
static void c_dmulscale(const int32_t *in, int32_t *out) { out[0] = dmulscale(in[0], in[1], in[2], in[3], in[4]); }

/* ---- the Shadow Warrior probes 23-26 (docs/specs/sw-sim.md 3.1) ---- */
/* The oracle's sector-table size: a free sprite's sectnum, the engine's
 * "sector numsectors". */
enum { SW_MAXSECTORS = 4096 };
static int32_t sw_sector(int32_t s) { return s == numsectors ? SW_MAXSECTORS : s; }
/* setspritez's negative control: the sector searched without z. */
static int sw_ignore_z;
/* 23-25 start every record from the snapshot: the lists and the one
 * sprite record are put back after each call. */
static int16_t *kept_lists;
static spritetype kept_sprite;
static void lists_copy(int restore)
{
 static size_t held;
 size_t sects = (size_t)numsectors + 1u, stats = MAXSTATUS + 1u, pool = (size_t)build_spritepool;
 size_t need = sects + stats + 4u * pool;
 int16_t *k;
 if (held < need) { free(kept_lists); kept_lists = malloc(2u * need); held = need; }
 if (!kept_lists) sys_error("test: out of memory");
 k = kept_lists;
#define COPY(table, n) do { if (restore) memcpy(table, k, 2u * (n)); else memcpy(k, table, 2u * (n)); k += (n); } while (0)
 COPY(headspritesect, sects); COPY(headspritestat, stats);
 COPY(prevspritesect, pool); COPY(nextspritesect, pool); COPY(prevspritestat, pool); COPY(nextspritestat, pool);
#undef COPY
}
static void sw_set(const int32_t *in, int32_t *out, int z)
{
 int32_t i = in[0], r, rank = 0;
 int ok = (uint32_t)i < (uint32_t)build_spritepool;
 if (ok) { kept_sprite = sprite[i]; lists_copy(0); }
 if (z && !sw_ignore_z) r = setspritez((int16_t)i, in[1], in[2], in[3]);
 else { vec3_t p; p.x = in[1]; p.y = in[2]; p.z = in[3]; r = setsprite((int16_t)i, &p); }
 out[0] = r;
 if (!ok) { out[1] = out[2] = -1; return; }
 out[1] = sw_sector(sprite[i].sectnum);
 if (sprite[i].sectnum >= 0 && sprite[i].sectnum <= numsectors) {
  int32_t k;
  for (k = headspritesect[sprite[i].sectnum]; k >= 0 && k != i; k = nextspritesect[k]) ++rank;
  if (k < 0) rank = -1;
 } else rank = -1;
 out[2] = rank;
 sprite[i] = kept_sprite; lists_copy(1);
 build_sprites_restored();
}
static void c_setspritez(const int32_t *in, int32_t *out) { sw_set(in, out, 1); }
static void c_setsprite3(const int32_t *in, int32_t *out) { sw_set(in, out, 0); }
/* 25: the count of walls whose point changed, then the first 16 ascending, -1 pad. */
static void c_dragpoint3(const int32_t *in, int32_t *out)
{
 static vec2_t *before;
 static int32_t held;
 int32_t count = 0, i;
 if (held < numwalls) { free(before); before = malloc(sizeof(vec2_t) * (size_t)numwalls); held = numwalls; }
 if (!before) sys_error("test: out of memory");
 for (i = 0; i < numwalls; ++i) before[i] = wall[i].xy;
 for (i = 1; i < 17; ++i) out[i] = -1;
 dragpoint((int16_t)in[0], in[1], in[2], 0);
 for (i = 0; i < numwalls; ++i)
  if (wall[i].x != before[i].x || wall[i].y != before[i].y) { if (count < 16) out[1 + count] = i; ++count; wall[i].xy = before[i]; }
 out[0] = count;
 build_walls_moved();
}
/* 26: one chain of list operations from the snapshot. */
static void c_spritelists(const int32_t *in, int32_t *out)
{
 int32_t x = -1, r = -1;
 switch (in[0]) {
 case 1: r = insertsprite((int16_t)in[1], (int16_t)in[2]); x = r; break;
 case 2: r = deletesprite((int16_t)in[1]); x = in[1]; break;
 case 3: r = changespritesect((int16_t)in[1], (int16_t)in[2]); x = in[1]; break;
 case 4: r = changespritestat((int16_t)in[1], (int16_t)in[2]); x = in[1]; break;
 default: break;
 }
 out[0] = r;
 out[7] = headspritestat[MAXSTATUS];
 if ((uint32_t)x >= (uint32_t)build_spritepool) { out[1] = out[2] = out[3] = out[4] = out[5] = out[6] = out[8] = out[9] = -1; return; }
 out[1] = sw_sector(sprite[x].sectnum); out[2] = sprite[x].statnum;
 out[3] = prevspritesect[x]; out[4] = nextspritesect[x]; out[5] = prevspritestat[x]; out[6] = nextspritestat[x];
 out[8] = world_sector_ok(sprite[x].sectnum) ? headspritesect[sprite[x].sectnum] : -1;
 out[9] = (uint32_t)sprite[x].statnum < MAXSTATUS ? headspritestat[sprite[x].statnum] : -1;
}

static function_t harness[] = {
 { "inside", 3, 1, 0, c_inside, 0, 0, 0 },
 { "updatesector", 3, 1, 0, c_updatesector, 0, 0, 0 },
 { "updatesectorz", 4, 1, 0, c_updatesectorz, 0, 0, 0 },
 { "getzsofslope", 3, 2, 0, c_getzsofslope, 0, 0, 0 },
 { "getceilzofslope", 3, 1, 0, c_getceilzofslope, 0, 0, 0 },
 { "getflorzofslope", 3, 1, 0, c_getflorzofslope, 0, 0, 0 },
 { "alignceilslope", 4, 2, 0, c_alignceilslope, 0, 0, 0 },
 { "alignflorslope", 4, 2, 0, c_alignflorslope, 0, 0, 0 },
 { "nextsectorneighborz", 4, 1, 0, c_nextsectorneighborz, 0, 0, 0 },
 { "dragpoint", 3, -1, 0, NULL, 0, 0, 0 },
 { "rotatepoint", 5, 2, 0, c_rotatepoint, 0, 0, 0 },
 { "getwalldist", 3, 3, 0, c_getwalldist, 0, 0, 0 },
 { "getsectordist", 3, 3, 0, c_getsectordist, 0, 0, 0 },
 { "clipinsideboxline", 7, 1, 0, c_clipinsideboxline, 0, 0, 0 },
 { "clipinsidebox", 4, 1, 0, c_clipinsidebox, 0, 0, 0 },
 { "rintersect", 10, 4, 0, c_rintersect, 0, 0, 0 },
 { "rayintersect", 10, 4, 0, c_rayintersect, 0, 0, 0 },
 { "lintersect", 10, 4, 0, c_lintersect, 0, 0, 0 },
 { "getzrange", 6, 4, 0, c_getzrange, 0, 0, 0 },
 { "hitscan", 10, 7, 0, c_hitscan, 0, 0, 0 },
 { "cansee", 9, 1, 0, c_cansee9, 0, 0, 0 },
 { "neartag", 7, 4, 0, c_neartag, 0, 0, 0 },
 { "clipmove", 11, 5, 0, c_clipmove, 0, 0, 0 },
 { "pushmove", 8, 5, 0, c_pushmove, 0, 0, 0 },
 { NULL, 0, 0, 0, NULL, 0, 0, 0 }
};
static function_t probes[] = {
 { "inside", 3, 1, 1, c_inside, 0, 0, 0 },
 { "updatesector", 3, 1, 2, c_updatesector, 0, 0, 0 },
 { "updatesectorz", 4, 1, 3, c_updatesectorz, 0, 0, 0 },
 { "getzsofslope", 3, 2, 4, c_getzsofslope, 0, 0, 0 },
 { "getceilzofslope", 3, 1, 5, c_getceilzofslope, 0, 0, 0 },
 { "getflorzofslope", 3, 1, 6, c_getflorzofslope, 0, 0, 0 },
 { "nextsectorneighborz", 4, 1, 7, c_nextsectorneighborz, 0, 0, 0 },
 { "getzrange", 6, 4, 8, c_getzrange, 0, 0, 0 },
 { "clipmove", 11, 5, 9, c_clipmove_probe, 0, 0, 0 },
 { "pushmove", 8, 5, 10, c_pushmove_probe, 0, 0, 0 },
 { "hitscan", 10, 7, 11, c_hitscan, 0, 0, 0 },
 { "cansee", 8, 1, 12, c_cansee, 0, 0, 0 },
 { "neartag", 7, 4, 13, c_neartag, 0, 0, 0 },
 { "ksqrt", 1, 1, 14, c_ksqrt, 0, 0, 0 },
 { "getangle", 2, 1, 15, c_getangle, 0, 0, 0 },
 { "rotatepoint", 5, 2, 16, c_rotatepoint, 0, 0, 0 },
 { "krand", 1, 2, 17, c_krand, 0, 0, 0 },
 { "wrand", 1, 2, 18, c_wrand, 0, 0, 0 },
 { "mulscale", 3, 1, 19, c_mulscale, 0, 0, 0 },
 { "divscale", 3, 1, 20, c_divscale, 0, 0, 0 },
 { "scale", 3, 1, 21, c_scale, 0, 0, 0 },
 { "dmulscale", 5, 1, 22, c_dmulscale, 0, 0, 0 },
 /* Shadow Warrior's (sw-sim.md 3.1); spritelists, a chain that changes
  * the lists, stays last. */
 { "setspritez", 4, 3, 23, c_setspritez, 0, 0, 0 },
 { "setsprite", 4, 3, 24, c_setsprite3, 0, 0, 0 },
 { "dragpoint", 3, 17, 25, c_dragpoint3, 0, 0, 0 },
 { "spritelists", 3, 10, 26, c_spritelists, 0, 0, 0 },
 { NULL, 0, 0, 0, NULL, 0, 0, 0 }
};

static void show(function_t *f, const char *where, long record, const int32_t *in, const int32_t *want, int nwant, const int32_t *got, int ngot)
{
 int i;
 if (f->shown++ >= verbose) return;
 printf("  MISMATCH %s %s record %ld\n    in      ", f->name, where, record);
 for (i = 0; i < f->inputs; ++i) printf(" %ld", (long)in[i]);
 printf("\n    expected");
 for (i = 0; i < nwant; ++i) printf(" %ld", (long)want[i]);
 printf("\n    got     ");
 for (i = 0; i < ngot; ++i) printf(" %ld", (long)got[i]);
 printf("\n");
}

/* ---- world integrity: the calls must leave the tables as they were ---- */
static uint32_t world_crc(void)
{
 uint32_t crc = Bcrc32(sector, (int)(sizeof(sectortype) * (size_t)numsectors), 0);
 crc = Bcrc32(wall, (int)(sizeof(walltype) * (size_t)(numwalls + 1)), crc);
 crc = Bcrc32(sprite, (int)(sizeof(spritetype) * (size_t)build_spritepool), crc);
 crc = Bcrc32(headspritesect, 2 * (numsectors + 1), crc);
 return Bcrc32(nextspritesect, 2 * (int)build_spritepool, crc);
}

/* dragpoint: the output is the set of walls whose point changed. */
static void replay_dragpoint(function_t *f, const char *where, long record, const int32_t *in, const int32_t *want, int nwant)
{
 static vec2_t *before;
 static int32_t held;
 int32_t got[MAXVALUES], count = 0, i;
 if (held < numwalls) { free(before); before = malloc(sizeof(vec2_t) * (size_t)numwalls); held = numwalls; }
 if (!before) sys_error("test: out of memory");
 for (i = 0; i < numwalls; ++i) before[i] = wall[i].xy;
 dragpoint((int16_t)in[0], in[1], in[2], 0);
 for (i = 0; i < numwalls; ++i) {
  if (wall[i].x != before[i].x || wall[i].y != before[i].y) { if (count < MAXVALUES - 1) got[1 + count] = i; ++count; }
  wall[i].xy = before[i];
 }
 build_walls_moved();
 got[0] = count;
 ++f->calls;
 if (count + 1 == nwant && count < MAXVALUES - 1 && !memcmp(got, want, sizeof(int32_t) * (size_t)nwant)) ++f->exact;
 else show(f, where, record, in, want, nwant, got, count < MAXVALUES - 1 ? count + 1 : 1);
}

static void replay_record(function_t *f, const char *where, long record, const int32_t *in, const int32_t *want, int nwant)
{
 int32_t got[MAXVALUES];
 int i;
 if (f->outputs < 0) { replay_dragpoint(f, where, record, in, want, nwant); return; }
 for (i = 0; i < f->outputs; ++i) got[i] = preset32;
 f->call(in, got);
 ++f->calls;
 if (nwant == f->outputs && !memcmp(got, want, sizeof(int32_t) * (size_t)nwant)) ++f->exact;
 else show(f, where, record, in, want, nwant, got, f->outputs);
}

/* ---- fixtures/api-harness: text call files ---- */
static int replay_text(function_t *f, const char *path, const char *where)
{
 FILE *file = fopen(path, "r");
 char line[1024];
 long record = 0;
 uint32_t before;
 if (!file) return 0;
 before = sector ? world_crc() : 0;
 while (fgets(line, sizeof line, file)) {
  int32_t in[MAXVALUES], want[MAXVALUES];
  int nin = 0, nwant = 0, arrow = 0;
  char *at = line;
  if (line[0] == '#') continue;
  for (;;) {
   char *end;
   long long v;
   while (*at == ' ') ++at;
   if (at[0] == '=' && at[1] == '>') { arrow = 1; at += 2; continue; }
   v = strtoll(at, &end, 10);
   if (end == at) break;
   at = end;
   if (!arrow) { if (nin < MAXVALUES) in[nin++] = (int32_t)v; }
   else if (nwant < MAXVALUES) want[nwant++] = (int32_t)v;
  }
  if (!arrow || nin != f->inputs) { fprintf(stderr, "%s: bad record: %s", path, line); fclose(file); return 1; }
  replay_record(f, where, record++, in, want, nwant);
 }
 fclose(file);
 if (sector && world_crc() != before) { printf("  WORLD CHANGED by %s %s\n", f->name, where); --f->exact; }
 return 0;
}

/* ---- fixtures/api: binary probe files ---- */
static int32_t le32(const uint8_t *p) { return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24)); }

static int replay_probe(function_t *f, const char *path, const char *where)
{
 FILE *file = fopen(path, "rb");
 uint8_t header[40], raw[4 * MAXVALUES];
 int32_t records, i, k;
 uint32_t before;
 if (!file) return 0;
 if (fread(header, 1, 40, file) != 40 || memcmp(header, "B64P", 4) || le32(header + 4) != 1 || le32(header + 8) != f->probe ||
     le32(header + 24) != f->inputs || le32(header + 28) != f->outputs || le32(header + 16) != numsectors || le32(header + 20) != numwalls) {
  fprintf(stderr, "%s: unexpected probe header\n", path); fclose(file); return 1;
 }
 records = le32(header + 32);
 before = world_crc();
 preset32 = INT32_MIN; preset16 = INT16_MIN;
 for (i = 0; i < records; ++i) {
  int32_t in[MAXVALUES], want[MAXVALUES];
  size_t bytes = 4u * (size_t)(f->inputs + f->outputs);
  if (fread(raw, 1, bytes, file) != bytes) { fprintf(stderr, "%s: short file\n", path); fclose(file); return 1; }
  for (k = 0; k < f->inputs; ++k) in[k] = le32(raw + 4 * k);
  for (k = 0; k < f->outputs; ++k) want[k] = le32(raw + 4 * (f->inputs + k));
  replay_record(f, where, i, in, want, f->outputs);
 }
 fclose(file);
 preset32 = CANARY; preset16 = 0x5555;
 /* The sprite-list chain (26) changes the lists by design. */
 if (f->probe != 26 && world_crc() != before) { printf("  WORLD CHANGED by %s %s\n", f->name, where); --f->exact; }
 return 0;
}

static int by_name(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

/* ---- tile tables and the texel query against the player's ART files ---- */
static tw_art_t art_base, art_addon;
static const tw_art_t *art_bound;
static function_t tile_rows[] = {
 { "tile size, offsets", 1, 4, 0, NULL, 0, 0, 0 },
 { "tile animation", 1, 2, 0, NULL, 0, 0, 0 },
 { NULL, 0, 0, 0, NULL, 0, 0, 0 }
};

static int32_t art_texel(int32_t tilenum, int32_t x, int32_t y)
{ return art_bound->pixels[tilenum][x * art_bound->size[tilenum].y + y] == 255; }

/* The cooked texel masks (docs/formats/n64-masks.md, `--masks PACK`): the
 * engine's lookup rule (engine/res/maskbits.c) over the whole bits section
 * in memory. One byte of the section may be perturbed (negative control). */
static uint8_t *mask_pack;
static long mask_pack_size;
static const uint32_t *mask_dir;
static const uint8_t *mask_bits;
static uint32_t mask_count, mask_bits_size, mask_flip = UINT32_MAX;
static const uint8_t *mask_fetch(uint32_t block, void *context)
{
 static uint8_t copy[B64_MASK_BLOCK];
 (void)context;
 if (mask_flip / B64_MASK_BLOCK != block) return mask_bits + block * B64_MASK_BLOCK;
 memcpy(copy, mask_bits + block * B64_MASK_BLOCK, B64_MASK_BLOCK);
 copy[mask_flip % B64_MASK_BLOCK] ^= 0xff;
 return copy;
}
static int32_t mask_texel(int32_t tilenum, int32_t x, int32_t y)
{ return b64_mask_texel(mask_dir[tilenum], tilesiz[tilenum].y, x, y, mask_fetch, NULL); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
/* Section `id` of the pack (file table: include/b64/res.h), or NULL; a
 * compressed section is decoded by the engine's decoder (engine/res/lz.h)
 * after the engine's check words, into memory of its own. */
static const uint8_t *pack_section(uint32_t id, uint32_t *size)
{
 b64_filetable_t table; b64_file_t file; uint8_t *room; uint32_t want;
 if (b64_filetable_open(&table, mask_pack, be32(mask_pack + 12)) || (long)table.pack_size != mask_pack_size ||
     b64_file_find(&table, id, &file) || b64_crc32(0, mask_pack + file.offset, file.stored) != file.crc) return NULL;
 *size = file.size;
 if (file.stored == file.size) return mask_pack + file.offset;
 room = malloc(file.room);
 if (!room) return NULL;
 memcpy(room + file.room - ((file.stored + 15u) & ~15u), mask_pack + file.offset, file.stored);
 if (b64_lz_decode(room, file.room, file.stored, file.size, &want) || b64_crc32(0, room, file.size) != want) { free(room); return NULL; }
 return room;
}
static int load_masks(const char *path)
{
 FILE *file = fopen(path, "rb");
 if (!file) return 1;
 fseek(file, 0, SEEK_END); mask_pack_size = ftell(file); fseek(file, 0, SEEK_SET);
 mask_pack = malloc((size_t)mask_pack_size);
 if (!mask_pack || fread(mask_pack, 1, (size_t)mask_pack_size, file) != (size_t)mask_pack_size || mask_pack_size < 32 ||
     memcmp(mask_pack, "B64F", 4)) { fclose(file); return 1; }
 fclose(file);
 return 0;
}
/* Bind tile set `set`'s masks; 1 when the pack's sections are malformed. */
static int bind_masks(int set, const tw_art_t *art)
{
 static uint32_t entries[TW_ART_TILES];
 uint32_t dir_size, bits_end, i; const uint8_t *dir = pack_section(20u + 2u * (uint32_t)set, &dir_size);
 mask_bits = pack_section(21u, &mask_bits_size);   /* one bitmaps section for both sets */
 if (!dir || !mask_bits || dir_size < 16 || memcmp(dir, "B64K", 4) || memcmp(mask_bits, "B64B", 4)) return 1;
 mask_count = be32(dir + 8);
 if (mask_count != (uint32_t)art->count || dir_size < 16 + 4 * mask_count || be32(dir + 12) > mask_bits_size) return 1;
 for (i = 0; i < mask_count; ++i) entries[i] = be32(dir + 16 + 4 * i);
 bits_end = be32(dir + 12);
 if (dir < mask_pack || dir >= mask_pack + mask_pack_size) free((void *)dir);
 mask_dir = entries;
 if (b64_mask_check(mask_dir, mask_count, art->size, bits_end) >= 0) return 1;
 build_bind_texel(mask_texel);
 return 0;
}

/* The bound tile tables (from a fixture) against the ART decode. In a
 * snapshot of the running game the slots the game re-creates at run time
 * (build-tiles.md section 6: the mirror tile 504 and the render-target and
 * placeholder tiles 4077..4095) are not the art's and are not compared. */
static void check_tiles(const tw_art_t *art, const char *where, int running)
{
 int32_t t;
 for (t = 0; t < numtiles && t < TW_ART_TILES; ++t) {
  int32_t in[1], want[4], got[4];
  if (running && (t == 504 || (t >= 4077 && t <= 4095))) continue;
  in[0] = t;
  want[0] = tilesiz[t].x; want[1] = tilesiz[t].y; want[2] = picanm[t].xofs; want[3] = picanm[t].yofs;
  got[0] = art->size[t].x; got[1] = art->size[t].y; got[2] = art->anim[t].xofs; got[3] = art->anim[t].yofs;
  ++tile_rows[0].calls;
  if (!memcmp(want, got, sizeof want)) ++tile_rows[0].exact; else show(&tile_rows[0], where, t, in, want, 4, got, 4);
  if (!running) continue;
  want[0] = picanm[t].num; want[1] = picanm[t].sf; got[0] = art->anim[t].num; got[1] = art->anim[t].sf;
  ++tile_rows[1].calls;
  if (want[0] == got[0] && want[1] == got[1]) ++tile_rows[1].exact; else show(&tile_rows[1], where, t, in, want, 2, got, 2);
 }
}

/* Every texel of every tile through the bound query: the ART itself, or
 * with --masks the cooked store, compared texel by texel with the ART; then
 * the store with one bitmap byte perturbed must differ (negative control). */
static int texel_sweep(const tw_art_t *art, const char *name, int set)
{
 static vec2_16_t sizes[TW_ART_TILES];
 static picanm_t anims[TW_ART_TILES];
 static uint8_t picsizes[TW_ART_TILES], got[bitmap_size(TW_ART_TILES)];
 long tiles = 0, texels = 0, transparent = 0, differ = 0, noticed = 0;
 int32_t t, x, y, flipped = -1;
 memcpy(sizes, art->size, sizeof sizes); memcpy(anims, art->anim, sizeof anims);
 build_bind_tiles(art->count, sizes, anims, picsizes, got);
 art_bound = art;
 if (!mask_pack) build_bind_texel(art_texel);
 else if (bind_masks(set, art)) { printf("texel masks of the %s set: malformed or missing in the pack, FAIL\n", name); return 1; }
 for (t = 0; t < art->count; ++t) {
  if (!art->pixels[t]) continue;
  ++tiles;
  for (x = 0; x < sizes[t].x; ++x)
   for (y = 0; y < sizes[t].y; ++y) {
    int32_t answer = build_texel_transparent(t, x, y);
    ++texels; transparent += answer;
    differ += answer != art_texel(t, x, y);
   }
 }
 printf("texel query over the %s ART set%s: %ld tiles, %ld texels, %ld transparent, %ld differ from the ART\n", name,
        mask_pack ? " (cooked masks bound)" : "", tiles, texels, transparent, differ);
 if (!mask_pack) return 0;
 for (t = 0; t < art->count && flipped < 0; ++t) if (mask_dir[t] > B64_MASK_TRANSPARENT) flipped = t;
 if (flipped >= 0) {
  mask_flip = mask_dir[flipped];
  for (x = 0; x < sizes[flipped].x; ++x)
   for (y = 0; y < sizes[flipped].y; ++y) noticed += build_texel_transparent(flipped, x, y) != art_texel(flipped, x, y);
  mask_flip = UINT32_MAX;
 }
 printf("negative control (one byte of tile %ld's bitmap flipped): %ld texels differ: %s\n", (long)flipped, noticed,
        noticed ? "noticed, PASS" : "NOT noticed, FAIL");
 return differ != 0 || !noticed;
}

/* Names in a directory with the given suffix, sorted; 64 bytes each. */
static int list_names(const char *directory, const char *suffix, char (**names)[64])
{
 DIR *d = opendir(directory);
 struct dirent *entry;
 int count = 0, held = 0;
 *names = NULL;
 if (!d) return 0;
 while ((entry = readdir(d)) != NULL) {
  size_t n = strlen(entry->d_name), s = strlen(suffix);
  if (n <= s || n >= 64 || strcmp(entry->d_name + n - s, suffix)) continue;
  if (count == held) { held = held ? 2 * held : 64; *names = realloc(*names, 64u * (size_t)held); if (!*names) sys_error("test: out of memory"); }
  memcpy((*names)[count], entry->d_name, n - s); (*names)[count][n - s] = 0;
  ++count;
 }
 closedir(d);
 if (count) qsort(*names, (size_t)count, 64, by_name);
 return count;
}

static int selected(const char *name, int argc, char **argv, int first)
{
 int i;
 if (first >= argc) return 1;
 for (i = first; i < argc; ++i) if (!strcmp(argv[i], name)) return 1;
 return 0;
}

/* Exact matches per calls as a percentage with four decimals, in integers. */
static void print_row(const char *name, long calls, long exact)
{
 long long rate = calls ? (long long)exact * 1000000 / calls : 0;
 printf("%-22s %10ld %10ld %4ld.%04ld%%\n", name, calls, exact, (long)(rate / 10000), (long)(rate % 10000));
}

static int report(const char *title, function_t *table, long *all_calls, long *all_exact)
{
 function_t *f;
 long calls = 0, exact = 0;
 printf("\n%s\n%-22s %10s %10s %9s\n", title, "function", "calls", "exact", "rate");
 for (f = table; f->name; ++f) {
  if (!f->calls) continue;
  print_row(f->name, f->calls, f->exact);
  calls += f->calls; exact += f->exact;
 }
 print_row("total", calls, exact);
 *all_calls += calls; *all_exact += exact;
 return calls != exact;
}

/* 1 when the capture set's manifest says it ran with the add-on's files. */
static int addon_set(const char *fixtures, const char *set)
{
 char path[1024], *text;
 FILE *file;
 long size;
 int addon;
 snprintf(path, sizeof path, "%s/manifest/%s.json", fixtures, set);
 file = fopen(path, "rb");
 if (!file) return 0;
 fseek(file, 0, SEEK_END); size = ftell(file); fseek(file, 0, SEEK_SET);
 text = malloc((size_t)size + 1);
 if (!text) sys_error("test: out of memory");
 text[fread(text, 1, (size_t)size, file)] = 0;
 fclose(file);
 addon = strstr(text, "\"cryptic_passage\": 1") != NULL;
 free(text);
 return addon;
}

/* The negative control: every call replayed against a world moved off its
 * recorded state must be noticed. */
static void perturb_world(void)
{
 int32_t i;
 for (i = 0; i < numwalls; ++i) wall[i].x += 64;
 for (i = 0; i < numsectors; ++i) { sector[i].floorz += 2048; sector[i].ceilingz -= 512; }
 build_walls_moved();
}

/* Every snapshot of fixtures/snap and its probe files (those of the
 * selected functions). 0, or 2 on an unreadable file. */
static int replay_snaps(const char *fixtures, const char *only_map, int tiles, int argc, char **argv, int first)
{
 char path[1024], where[160], (*names)[64];
 function_t *f;
 int count, i;
 snprintf(path, sizeof path, "%s/snap", fixtures);
 count = list_names(path, "", &names);
 if (!count) names = NULL;
 for (i = 0; i < count; ++i) {
  char (*snaps)[64];
  int nsnaps, k;
  if (names[i][0] == '.' || (only_map && strcmp(only_map, names[i]))) continue;
  snprintf(path, sizeof path, "%s/snap/%s", fixtures, names[i]);
  nsnaps = list_names(path, ".snap", &snaps);
  for (k = 0; k < nsnaps; ++k) {
   snprintf(path, sizeof path, "%s/snap/%s/%s.snap", fixtures, names[i], snaps[k]);
   if (tw_load_snap(path)) return 2;
   snprintf(where, sizeof where, "%s-%s", names[i], snaps[k]);
   if (tiles) check_tiles(addon_set(fixtures, names[i]) ? &art_addon : &art_base, where, 1);
   for (f = probes; f->name; ++f) {
    if (!selected(f->name, argc, argv, first)) continue;
    snprintf(path, sizeof path, "%s/api/%s/%s.probe", fixtures, f->name, where);
    if (replay_probe(f, path, where)) return 2;
   }
  }
  free(snaps);
 }
 free(names);
 return 0;
}

static void reset_counts(void)
{
 function_t *f;
 for (f = probes; f->name; ++f) f->calls = f->exact = f->shown = 0;
}

/* Shadow Warrior's probe sets (docs/specs/sw-sim.md 3.1) in the SW variant,
 * head lists, with no domain fault. With `negative`, each rule the probes
 * decide, taken away in turn, must be noticed: Blood's clipmove and
 * neartag, setspritez without z, the tail list discipline. (No live
 * sprite of the probe snapshots has alignment 48, and no record reaches
 * 512 sectors or 1,024 clip lines: world-unit covers those rules.) */
static int replay_sw(const char *fixtures, const char *only_map, int negative, int argc, char **argv, int first)
{
 static const struct { const char *title, *functions[3]; uint32_t off; int discipline, ignore_z; } controls[] = {
  { "clipmove's unsigned codes (3.4 a)", { "clipmove", NULL, NULL }, WORLD_SW_CLIPCODE, BUILD_LISTS_HEAD, 0 },
  { "clipmove keeping the sector on its reversal exit (3.4 b)", { "clipmove", NULL, NULL }, WORLD_SW_CLIPSECTOR, BUILD_LISTS_HEAD, 0 },
  { "Blood's neartag (3.5)", { "neartag", NULL, NULL }, WORLD_SW_NEARTAG, BUILD_LISTS_HEAD, 0 },
  { "setspritez searching without z (3.2)", { "setspritez", NULL, NULL }, 0, BUILD_LISTS_HEAD, 1 },
  /* (Tail operations on the head-built lists exhaust the free list: the
   * full-pool rule is off for this control.) */
  { "the tail list discipline (3.3)", { "spritelists", NULL, NULL }, WORLD_SW_POOLFULL, BUILD_LISTS_TAIL, 0 },
 };
 long calls = 0, exact = 0;
 uint32_t faults;
 unsigned c;
 int failed = 0;
 tw_snap_sw = 1;
 if (tw_tables_generate()) { fprintf(stderr, "generated math tables fail their CRC values\n"); return 2; }
 if (!negative) {
  /* krand is not the oracle engine's and the simulation never calls it
   * (sw-sim.md 1.3): left out unless named. */
  char *all[sizeof probes / sizeof probes[0]];
  int n = 0;
  function_t *f;
  if (first >= argc) {
   for (f = probes; f->name; ++f) if (strcmp(f->name, "krand")) all[n++] = (char *)f->name;
   all[n] = NULL; argc = n; argv = all; first = 0;
   printf("krand: not replayed (the oracle engine's differs; the simulation never calls it, sw-sim.md 1.3)\n");
  }
  tw_variant = BUILD_VARIANT_SW; tw_discipline = BUILD_LISTS_HEAD;
  faults = build_domain_faults();
  if (replay_snaps(fixtures, only_map, 0, argc, argv, first)) return 2;
  failed |= report("fixtures/sw/sim (SW variant, head lists)", probes, &calls, &exact);
  faults = build_domain_faults() - faults;
  printf("domain faults counted in the SW variant: %lu\n", (unsigned long)faults);
  printf("\nall sets: %ld calls, %ld exact, %ld different\n", calls, exact, calls - exact);
  printf("clip lines: peak %lu in one clipmove call (18 bytes each)\n", (unsigned long)build_clipline_peak());
  return failed || faults;
 }
 for (c = 0; c < sizeof controls / sizeof controls[0]; ++c) {
  char *names[4];
  int n = 0;
  long differ;
  while (n < 3 && controls[c].functions[n]) { names[n] = (char *)controls[c].functions[n]; ++n; }
  names[n] = NULL;
  tw_variant = BUILD_VARIANT_SW; tw_sw_off = controls[c].off; tw_discipline = controls[c].discipline; sw_ignore_z = controls[c].ignore_z;
  reset_counts(); calls = exact = 0; verbose = 0;
  if (replay_snaps(fixtures, only_map, 0, n, names, 0)) return 2;
  { function_t *f; for (f = probes; f->name; ++f) { calls += f->calls; exact += f->exact; } }
  differ = calls - exact;
  printf("negative control, %s: %ld of %ld records differ: %s\n", controls[c].title, differ, calls,
         calls && differ ? "noticed, PASS" : "NOT noticed, FAIL");
  failed |= !(calls && differ);
 }
 return failed;
}

int main(int argc, char **argv)
{
 const char *fixtures = NULL, *data = NULL, *only_map = NULL, *only_set = NULL;
 char path[1024], (*names)[64];
 function_t *f;
 long calls = 0, exact = 0;
 int first = 1, count, i, failed = 0, negative = 0, sw = 0, tiles;
 while (first < argc && argv[first][0] == '-') {
  if (!strcmp(argv[first], "--negative")) { negative = 1; ++first; continue; }
  if (!strcmp(argv[first], "--sw")) { sw = 1; ++first; continue; }
  if (!strcmp(argv[first], "--fixtures") && first + 1 < argc) fixtures = argv[first + 1];
  else if (!strcmp(argv[first], "--data") && first + 1 < argc) data = argv[first + 1];
  else if (!strcmp(argv[first], "--map") && first + 1 < argc) only_map = argv[first + 1];
  else if (!strcmp(argv[first], "--set") && first + 1 < argc) only_set = argv[first + 1];
  else if (!strcmp(argv[first], "--masks") && first + 1 < argc) { if (load_masks(argv[first + 1])) { fprintf(stderr, "world-replay: cannot read masks pack %s\n", argv[first + 1]); return 2; } }
  else if (!strcmp(argv[first], "-v") && first + 1 < argc) verbose = atoi(argv[first + 1]);
  else { fprintf(stderr, "usage: world-replay --fixtures DIR --data DIR [--masks PACK] [--negative] [--set harness|api] [--map NAME] [-v mismatches-shown] [function ...]\n"
                 "       world-replay --sw --fixtures SW-SIM-DIR [--negative] [--map SET] [-v mismatches-shown] [function ...]\n"); return 2; }
  first += 2;
 }
 if (sw && fixtures) return replay_sw(fixtures, only_map, negative, argc, argv, first);
 if (!fixtures || !data) { fprintf(stderr, "world-replay: --fixtures and --data are required\n"); return 2; }
 if (negative) { verbose = 0; only_set = "harness"; if (!only_map) only_map = "E1M1"; }
 tiles = first >= argc && !negative;
 snprintf(path, sizeof path, "%s/tables.dat", data);
 if (tw_tables_load(path)) return 2;
 printf("math tables: %s equals the generated tables (sine, arctangent); root table CRC ok\n", path);
 if (tiles) {
  snprintf(path, sizeof path, "%s/cryptic", data);
  if (tw_art_load(data, NULL, &art_base) || tw_art_load(data, path, &art_addon)) return 2;
 }

 /* Map-independent helpers, then every map of the harness set. */
 tw_world_new(1, 1, 0, 1, 1, TW_MINLINES);
 for (f = harness; f->name; ++f) {
  if (!selected(f->name, argc, argv, first) || only_map || (only_set && strcmp(only_set, "harness"))) continue;
  snprintf(path, sizeof path, "%s/api-harness/%s/NOMAP.txt", fixtures, f->name);
  if (replay_text(f, path, "NOMAP")) return 2;
 }
 snprintf(path, sizeof path, "%s/api-harness/world", fixtures);
 count = only_set && strcmp(only_set, "harness") ? 0 : list_names(path, ".txt", &names);
 if (!count) names = NULL;
 for (i = 0; i < count; ++i) {
  if (only_map && strcmp(only_map, names[i])) continue;
  snprintf(path, sizeof path, "%s/api-harness/world/%s.txt", fixtures, names[i]);
  if (tw_load_harness_world(path)) return 2;
  if (tiles) check_tiles(&art_base, names[i], 0);
  if (negative) perturb_world();
  for (f = harness; f->name; ++f) {
   if (!selected(f->name, argc, argv, first)) continue;
   snprintf(path, sizeof path, "%s/api-harness/%s/%s.txt", fixtures, f->name, names[i]);
   if (replay_text(f, path, names[i])) return 2;
  }
 }
 free(names);
 failed |= report("fixtures/api-harness (maps as loaded)", harness, &calls, &exact);
 if (negative) {
  int rows = 0, noticed = 0;
  for (f = harness; f->name; ++f) if (f->calls) { ++rows; noticed += f->exact < f->calls; }
  printf("\nnegative control (walls and heights moved): %ld of %ld calls differ, in %d of %d functions: %s\n",
   calls - exact, calls, noticed, rows, noticed >= rows - 1 && rows ? "noticed, PASS" : "NOT noticed, FAIL");
  return !(noticed >= rows - 1 && rows);
 }

 /* Snapshots of the running game and their probe files. */
 if (!(only_set && strcmp(only_set, "api")) && replay_snaps(fixtures, only_map, tiles, argc, argv, first)) return 2;
 failed |= report("fixtures/api (snapshots of the running game)", probes, &calls, &exact);
 if (tiles) {
  failed |= report("tile tables of the fixtures against the ART files of the data extract (per tile slot)", tile_rows, &calls, &exact);
  failed |= texel_sweep(&art_base, "base", 0);
  failed |= texel_sweep(&art_addon, "add-on", 1);
 }
 printf("\nall sets: %ld calls, %ld exact, %ld different\n", calls, exact, calls - exact);
 printf("clip lines: peak %lu in one clipmove call (18 bytes each)\n", (unsigned long)build_clipline_peak());
 return failed;
}
