/* SPDX-License-Identifier: MIT */
/* For the stand-alone host test programs: the engine's fatal path and the
 * readers of the oracle fixtures and of the player's tables.dat (read at
 * run time from the work tree, never part of the repository). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/build.h"
#include "b64/eng.h"
#include "engine/world/test/support.h"

void sys_error(const char *fmt, ...)
{
 va_list arguments;
 va_start(arguments, fmt);
 fputs("sys_error: ", stderr); vfprintf(stderr, fmt, arguments); fputc('\n', stderr);
 va_end(arguments);
 exit(1);
}

int tw_tables_load(const char *path)
{
 static int16_t file_sines[2048], file_arctans[640];
 uint8_t raw[5376];
 FILE *file = fopen(path, "rb");
 int i;
 if (!file || fread(raw, 1, sizeof raw, file) != sizeof raw) { fprintf(stderr, "cannot read %s\n", path); if (file) fclose(file); return 1; }
 fclose(file);
 for (i = 0; i < 2048; ++i) file_sines[i] = (int16_t)(raw[2 * i] | (raw[2 * i + 1] << 8));
 for (i = 0; i < 640; ++i) file_arctans[i] = (int16_t)(raw[4096 + 2 * i] | (raw[4096 + 2 * i + 1] << 8));
 if (tw_tables_generate()) { fprintf(stderr, "generated math tables fail their CRC values\n"); return 1; }
 if (!tw_tables_equal(file_sines, file_arctans)) { fprintf(stderr, "%s differs from the generated tables\n", path); return 1; }
 tw_tables_bind(file_sines, file_arctans);
 return 0;
}

/* ---- fixtures/api-harness world text ---- */
enum { TW_TILES = 30720, TW_CLIPLINES = 4096, TW_POOL = 4096 };

int tw_load_harness_world(const char *path)
{
 FILE *file = fopen(path, "r");
 char line[512];
 long v[20];
 int sectors = 0, walls = 0, sprites = 0, have = 0;
 if (!file) { fprintf(stderr, "cannot open %s\n", path); return 1; }
 while (fgets(line, sizeof line, file)) {
  char kind[16];
  int used = 0, n = 0;
  char *at;
  if (line[0] == '#' || sscanf(line, "%15s%n", kind, &used) != 1) continue;
  for (at = line + used; n < 20; ++n) {
   char *end;
   v[n] = strtol(at, &end, 10);
   if (end == at) break;
   at = end;
  }
  if (!strcmp(kind, "counts") && n == 3) {
   sectors = (int)v[0]; walls = (int)v[1]; sprites = (int)v[2];
   tw_world_new(sectors, walls, 0, sprites > TW_POOL ? sprites : TW_POOL, TW_TILES, TW_CLIPLINES);
   have = 1;
  } else if (!have) {
   fprintf(stderr, "%s: record before counts\n", path); fclose(file); return 1;
  } else if (!strcmp(kind, "global") && n == 3) {
   clipmoveboxtracenum = (int32_t)v[0]; hitscangoal.x = (int32_t)v[1]; hitscangoal.y = (int32_t)v[2];
  } else if (!strcmp(kind, "sector") && n == 12 && v[0] >= 0 && v[0] < sectors) {
   sectortype *s = &sector[v[0]];
   s->wallptr = (int16_t)v[1]; s->wallnum = (int16_t)v[2]; s->ceilingz = (int32_t)v[3]; s->floorz = (int32_t)v[4];
   s->ceilingstat = (uint16_t)v[5]; s->floorstat = (uint16_t)v[6];
   s->ceilingheinum = (int16_t)v[7]; s->floorheinum = (int16_t)v[8];
   s->lotag = (int16_t)v[9]; s->hitag = (int16_t)v[10];
   headspritesect[v[0]] = (int16_t)v[11];
  } else if (!strcmp(kind, "wall") && n == 9 && v[0] >= 0 && v[0] < walls) {
   walltype *w = &wall[v[0]];
   w->x = (int32_t)v[1]; w->y = (int32_t)v[2]; w->point2 = (int16_t)v[3]; w->nextwall = (int16_t)v[4];
   w->nextsector = (int16_t)v[5]; w->cstat = (uint16_t)v[6]; w->lotag = (int16_t)v[7]; w->hitag = (int16_t)v[8];
  } else if (!strcmp(kind, "sparewall") && n == 6) {
   walltype *w = &wall[walls];
   w->x = (int32_t)v[0]; w->y = (int32_t)v[1]; w->point2 = (int16_t)v[2]; w->nextwall = (int16_t)v[3];
   w->nextsector = (int16_t)v[4]; w->cstat = (uint16_t)v[5];
  } else if (!strcmp(kind, "sprite") && n == 17 && v[0] >= 0 && v[0] < build_spritepool) {
   spritetype *p = &sprite[v[0]];
   p->x = (int32_t)v[1]; p->y = (int32_t)v[2]; p->z = (int32_t)v[3]; p->cstat = (uint16_t)v[4];
   p->picnum = (int16_t)v[5]; p->clipdist = (uint8_t)v[6]; p->xrepeat = (uint8_t)v[7]; p->yrepeat = (uint8_t)v[8];
   p->xoffset = (int8_t)v[9]; p->yoffset = (int8_t)v[10]; p->sectnum = (int16_t)v[11]; p->statnum = (int16_t)v[12];
   p->ang = (int16_t)v[13]; p->lotag = (int16_t)v[14]; p->hitag = (int16_t)v[15];
   nextspritesect[v[0]] = (int16_t)v[16];
   ++Numsprites;
  } else if (!strcmp(kind, "tile") && n == 5 && v[0] >= 0 && v[0] < TW_TILES) {
   tilesiz[v[0]].x = (int16_t)v[1]; tilesiz[v[0]].y = (int16_t)v[2];
   picanm[v[0]].xofs = (int8_t)v[3]; picanm[v[0]].yofs = (int8_t)v[4];
  } else {
   fprintf(stderr, "%s: bad record: %s", path, line); fclose(file); return 1;
  }
 }
 fclose(file);
 if (!have || Numsprites != sprites) { fprintf(stderr, "%s: incomplete (%ld sprites of %d)\n", path, (long)Numsprites, sprites); return 1; }
 build_walls_moved();
 build_sprites_restored(); /* the lists were written here */
 return 0;
}

/* ---- fixtures/snap binary snapshot (little endian; host test only) ---- */
static int32_t le32(const uint8_t *p) { return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24)); }
static int16_t le16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }
int tw_snap_sw;

int tw_load_snap(const char *path)
{
 FILE *file = fopen(path, "rb");
 uint8_t *data, *at;
 long size;
 int32_t sectors, walls, live, maxsectors, pool, maxstatus, tiles, i;
 size_t need;
 if (!file) { fprintf(stderr, "cannot open %s\n", path); return 1; }
 fseek(file, 0, SEEK_END); size = ftell(file); fseek(file, 0, SEEK_SET);
 data = malloc((size_t)size);
 if (!data) sys_error("test: out of memory");
 if (fread(data, 1, (size_t)size, file) != (size_t)size) { fclose(file); free(data); return 1; }
 fclose(file);
 if (size < 80 || memcmp(data, "B64S", 4) || le32(data + 4) != 1) { fprintf(stderr, "%s: not a snapshot\n", path); free(data); return 1; }
 sectors = le32(data + 12); walls = le32(data + 16); live = le32(data + 20); maxsectors = le32(data + 24);
 pool = le32(data + 32); maxstatus = le32(data + 36); tiles = le32(data + 40);
 need = 80u + 40u * (size_t)sectors + 32u * (size_t)walls + 44u * (size_t)pool + 2u * (size_t)(maxsectors + 1) +
  2u * (size_t)(maxstatus + 1) + 8u * (size_t)pool + 8u * (size_t)tiles;
 if (need != (size_t)size || maxstatus != MAXSTATUS || sectors > maxsectors) {
  fprintf(stderr, "%s: size %ld, expected %lu\n", path, size, (unsigned long)need); free(data); return 1;
 }
 tw_world_new(sectors, walls, 0, pool, tiles > TW_TILES ? tiles : TW_TILES, TW_CLIPLINES);
 randomseed = le32(data + 44); build_wrandstate = (uint32_t)le32(data + 48); totalclock = le32(data + 52);
 hitscangoal.x = le32(data + 56); hitscangoal.y = le32(data + 60); clipmoveboxtracenum = le32(data + 64);
 at = data + 80;
 /* The records are the version 7 layouts, which a little-endian host holds as is. */
 memcpy(sector, at, 40u * (size_t)sectors); at += 40u * (size_t)sectors;
 memcpy(wall, at, 32u * (size_t)walls); at += 32u * (size_t)walls;
 build_walls_moved();
 memcpy(sprite, at, 44u * (size_t)pool); at += 44u * (size_t)pool;
 for (i = 0; i <= sectors; ++i) headspritesect[i] = le16(at + 2 * i);
 if (tw_snap_sw) headspritesect[sectors] = le16(at + 2 * maxsectors);
 at += 2u * (size_t)(maxsectors + 1);
 for (i = 0; i <= MAXSTATUS; ++i) headspritestat[i] = le16(at + 2 * i);
 at += 2u * (size_t)(maxstatus + 1);
 for (i = 0; i < pool; ++i) prevspritesect[i] = le16(at + 2 * i);
 at += 2u * (size_t)pool;
 for (i = 0; i < pool; ++i) nextspritesect[i] = le16(at + 2 * i);
 at += 2u * (size_t)pool;
 for (i = 0; i < pool; ++i) prevspritestat[i] = le16(at + 2 * i);
 at += 2u * (size_t)pool;
 for (i = 0; i < pool; ++i) nextspritestat[i] = le16(at + 2 * i);
 at += 2u * (size_t)pool;
 for (i = 0; i < tiles; ++i, at += 8) {
  tilesiz[i].x = le16(at); tilesiz[i].y = le16(at + 2);
  picanm[i].xofs = (int8_t)at[4]; picanm[i].yofs = (int8_t)at[5];
  picanm[i].num = at[6]; picanm[i].sf = at[7];
 }
 Numsprites = live;
 if (tw_snap_sw)
  for (i = 0; i < pool; ++i) if (sprite[i].statnum == MAXSTATUS && sprite[i].sectnum == maxsectors) sprite[i].sectnum = (int16_t)sectors;
 free(data);
 build_sprites_restored(); /* the lists were written here */
 return 0;
}
