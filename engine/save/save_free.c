/* SPDX-License-Identifier: MIT */
/* The free-record rule of a save (docs/formats/n64-save.md section 3.1,
 * docs/specs/build-world.md "Free slots and saved games"), code unit
 * `save`: a free record of a table the game lists (game_save_tables,
 * include/b64/game.h) need not keep its bytes, so a save gives it the
 * base's, all but its keep ranges. free_scan runs while the saved state is
 * live (before the base is loaded) and leaves the tables and one bitmap per
 * table in the caller's scratch; free_apply clears the free records'
 * difference (stream XOR base) outside their keep ranges. A game without
 * the services, or a table that does not lie inside the stream, gives no
 * free records. Scratch layout: the table count (4 bytes), the tables,
 * then the bitmaps in table order. */
#include <string.h>
#include "b64/game.h"
#include "engine/save/call.h"
extern int32_t game_save_tables(game_save_table_t *out, int32_t max) __attribute__((weak));
extern int32_t game_save_free(int32_t table, int32_t record) __attribute__((weak));
#define TABLES_MAX 8
static game_save_table_t *tables_of(uint8_t *scratch) { return (game_save_table_t *)(void *)(scratch + 16); }
static uint8_t *bits_of(uint8_t *scratch, int32_t count) { return scratch + 16 + (uint32_t)count * sizeof(game_save_table_t); }
/* A table lies inside `bytes` of stream and its keep ranges inside a record. */
static int sane(const game_save_table_t *t, uint32_t bytes)
{
 uint32_t k;
 if (!t->record_bytes || t->nkeep > 4u || t->offset > bytes || t->count > (bytes - t->offset) / t->record_bytes) return 0;
 for (k = 0; k < t->nkeep; ++k) if (t->keep[k].off > t->record_bytes || t->keep[k].len > t->record_bytes - t->keep[k].off) return 0;
 return 1;
}
int32_t free_scan(uint32_t bytes, uint8_t *scratch, uint32_t capacity)
{
 game_save_table_t *t = tables_of(scratch); uint8_t *bits; int32_t count, i, r, nfree = 0; uint32_t need = 0;
 memset(scratch, 0, 16);
 if (!game_save_tables || !game_save_free) return 0;
 count = game_save_tables(t, TABLES_MAX);
 if (count <= 0 || count > TABLES_MAX) return 0;
 for (i = 0; i < count; ++i) {
  if (!sane(&t[i], bytes)) return 0;
  need += (t[i].count + 7u) / 8u;
 }
 bits = bits_of(scratch, count);
 if ((uint32_t)(bits - scratch) + need > capacity) return 0;
 memset(bits, 0, need);
 for (i = 0; i < count; ++i) {
  for (r = 0; r < (int32_t)t[i].count; ++r)
   if (game_save_free(i, r)) { bits[(uint32_t)r >> 3] |= (uint8_t)(1u << (r & 7)); ++nfree; }
  bits += (t[i].count + 7u) / 8u;
 }
 scratch[0] = (uint8_t)count;
 return nfree;
}
int32_t free_apply(uint8_t *d, uint32_t bytes, uint8_t *scratch)
{
 const game_save_table_t *t = tables_of(scratch); const uint8_t *bits; int32_t count = scratch[0], i, n = 0;
 uint32_t r, k, at;
 bits = bits_of(scratch, count);
 for (i = 0; i < count; ++i) {
  if (!sane(&t[i], bytes)) return n;
  for (r = 0; r < t[i].count; ++r) {
   uint8_t *rec = d + t[i].offset + r * t[i].record_bytes;
   if (!(bits[r >> 3] >> (r & 7) & 1u)) continue;
   /* clear the record but its keep ranges: walk the bytes in order */
   for (at = 0; at < t[i].record_bytes; ++at) {
    for (k = 0; k < t[i].nkeep && (at < t[i].keep[k].off || at >= (uint32_t)t[i].keep[k].off + t[i].keep[k].len); ++k) { }
    if (k == t[i].nkeep) rec[at] = 0;
   }
   ++n;
  }
  bits += (t[i].count + 7u) / 8u;
 }
 return n;
}
