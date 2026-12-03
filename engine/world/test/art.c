/* SPDX-License-Identifier: MIT */
/* Host test reader for the player's ART tile files (docs/formats/src-art.md),
 * read at run time from the data extract: sizes, the picanm fields as
 * docs/specs/build-tiles.md decodes them, and the pixels that back the
 * texel query in tests. */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine/world/test/support.h"

static uint32_t le32u(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

/* NAME###.art in any case for NAME = pattern's prefix; returns ### or -1. */
static int art_match(const char *name, const char *pattern)
{
 int i, number = 0;
 if (strlen(name) != strlen(pattern)) return -1;
 for (i = 0; pattern[i]; ++i) {
  if (pattern[i] == '#') { if (!isdigit((unsigned char)name[i])) return -1; number = number * 10 + (name[i] - '0'); }
  else if (tolower((unsigned char)name[i]) != pattern[i]) return -1;
 }
 return number;
}

/* tilesNNN.art (registered) or shareNNN.art (the shareware's one file,
 * tiles 0..4095), any case; returns NNN or -1. */
static int art_number(const char *name)
{
 int number = art_match(name, "tiles###.art");
 return number >= 0 ? number : art_match(name, "share###.art");
}

static int load_file(const char *path, tw_art_t *art)
{
 FILE *file = fopen(path, "rb");
 uint8_t *data, *pixels;
 long size;
 int32_t first, last, n, i;
 if (!file) return 1;
 fseek(file, 0, SEEK_END); size = ftell(file); fseek(file, 0, SEEK_SET);
 data = malloc((size_t)size);
 if (!data || fread(data, 1, (size_t)size, file) != (size_t)size) { fclose(file); free(data); return 1; }
 fclose(file);
 if (size < 16 || le32u(data) != 1) { free(data); return 1; }
 first = (int32_t)le32u(data + 8); last = (int32_t)le32u(data + 12); n = last - first + 1;
 if (first < 0 || n < 1 || last >= TW_ART_TILES || size < 16 + 8L * n) { free(data); return 1; }
 pixels = data + 16 + 8 * n;
 for (i = 0; i < n; ++i) {
  int32_t t = first + i;
  int16_t sx = (int16_t)(data[16 + 2 * i] | (data[17 + 2 * i] << 8));
  int16_t sy = (int16_t)(data[16 + 2 * n + 2 * i] | (data[17 + 2 * n + 2 * i] << 8));
  uint32_t word = le32u(data + 16 + 4 * n + 4 * i);
  long area = (long)sx * sy;
  memset(&art->anim[t], 0, sizeof art->anim[t]);
  art->size[t].x = sx; art->size[t].y = sy; art->pixels[t] = NULL;
  if (area <= 0) continue; /* an absent tile: no pixels, picanm all zero */
  if (pixels + area > data + size) { free(data); return 1; }
  art->anim[t].num = (uint8_t)(word & 63u);
  art->anim[t].xofs = (int8_t)(uint8_t)(word >> 8);
  art->anim[t].yofs = (int8_t)(uint8_t)(word >> 16);
  art->anim[t].sf = (uint8_t)(((word >> 24) & 15u) | (word & 192u));
  art->anim[t].extra = (uint8_t)(word >> 28);
  art->pixels[t] = pixels;
  pixels += area;
  if (t >= art->count) art->count = t + 1;
 }
 return pixels != data + size; /* every byte accounted for; the file stays in memory */
}

static int load_directory(const char *directory, tw_art_t *art, uint8_t seen[200])
{
 DIR *d = opendir(directory);
 struct dirent *entry;
 char path[1024];
 if (!d) return 1;
 while ((entry = readdir(d)) != NULL) {
  int number = art_number(entry->d_name);
  if (number < 0 || number >= 200 || seen[number]) continue;
  seen[number] = 1;
  snprintf(path, sizeof path, "%s/%s", directory, entry->d_name);
  if (load_file(path, art)) { fprintf(stderr, "cannot read %s\n", path); closedir(d); return 1; }
 }
 closedir(d);
 return 0;
}

int tw_art_load(const char *directory, const char *replacement, tw_art_t *art)
{
 uint8_t seen[200];
 memset(seen, 0, sizeof seen);
 memset(art, 0, sizeof *art);
 /* Replacement is by file name and total: the add-on directory first. */
 if (replacement && load_directory(replacement, art, seen)) return 1;
 return load_directory(directory, art, seen);
}
