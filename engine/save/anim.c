/* SPDX-License-Identifier: MIT */
/* The picanm records of a save (docs/formats/n64-save.md 3.1,
 * docs/specs/sw-sim.md 5.1), resident (code unit `save` has no page to
 * spare, engine/save/module.mk): every tile number whose live
 * picanm record differs from the tile set's cooked one (tile numbers past
 * the set's: from 0 x 0 with no animation), as B64_SAVE_ANIM_RECORD bytes
 * each: the tile number (2 bytes, big endian), then the 5 bytes of the
 * record (frames, x offset, y offset, speed | type << 6, view bits), in
 * ascending tile order. A load writes the cooked table back, then the
 * records. The cooked table is read from the pack into the caller's
 * scratch (b64_tiles_cooked). A build without Shadow Warrior (B64_SW 0)
 * saves no records and compiles none of this. */
#if B64_SW
#include <string.h>
#include "b64/build.h"
#include "b64/tiles.h"
#include "b64/save.h"
static const picanm_t none;
static const picanm_t *cooked_of(const picanm_t *cooked, uint32_t count, uint32_t tile)
{ return tile < count ? &cooked[tile] : &none; }
int32_t b64_save_anim_diff(uint8_t *dst, uint32_t capacity, uint8_t *scratch, uint32_t bytes)
{
 uint32_t count, tile, k = 0; const picanm_t *cooked = b64_tiles_cooked(scratch, bytes, &count);
 if (!cooked) return -1;
 for (tile = 0; tile < (uint32_t)numtiles; ++tile) {
  const picanm_t *c = cooked_of(cooked, count, tile), *p = &picanm[tile];
  uint8_t *r;
  if (p->num == c->num && p->xofs == c->xofs && p->yofs == c->yofs && p->sf == c->sf && p->extra == c->extra) continue;
  if (capacity / B64_SAVE_ANIM_RECORD <= k) return -1;
  r = dst + B64_SAVE_ANIM_RECORD * k++;
  r[0] = (uint8_t)(tile >> 8); r[1] = (uint8_t)tile;
  r[2] = p->num; r[3] = (uint8_t)p->xofs; r[4] = (uint8_t)p->yofs; r[5] = p->sf; r[6] = p->extra;
 }
 return (int32_t)k;
}
int32_t b64_save_anim_restore(const uint8_t *src, uint32_t records, uint8_t *scratch, uint32_t bytes)
{
 uint32_t count, tile, i, last = 0; const picanm_t *cooked;
 /* every record checked before the table is touched */
 for (i = 0; i < records; ++i) {
  tile = (uint32_t)src[B64_SAVE_ANIM_RECORD * i] << 8 | src[B64_SAVE_ANIM_RECORD * i + 1];
  if (tile >= (uint32_t)numtiles || (i && tile <= last)) return -1;
  last = tile;
 }
 cooked = b64_tiles_cooked(scratch, bytes, &count);
 if (!cooked) return -1;
 for (tile = 0; tile < (uint32_t)numtiles; ++tile) picanm[tile] = *cooked_of(cooked, count, tile);
 for (i = 0; i < records; ++i) {
  const uint8_t *r = src + B64_SAVE_ANIM_RECORD * i; picanm_t *p = &picanm[(uint32_t)r[0] << 8 | r[1]];
  p->num = r[2]; p->xofs = (int8_t)r[3]; p->yofs = (int8_t)r[4]; p->sf = r[5]; p->extra = r[6];
 }
 return 0;
}
#endif
