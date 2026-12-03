/* SPDX-License-Identifier: MIT */
/* Code unit `mapload` (engine/res/mapload.h): the texel masks' directory
 * check (docs/formats/n64-masks.md, engine/res/maskbits.h). */
#include "engine/res/maskbits.h"
int32_t b64_mask_check(const uint32_t *entries,uint32_t count,const vec2_16_t *sizes,uint32_t bits_size)
{
 uint32_t t;
 for(t=0;t<count;++t) {
  uint32_t e=entries[t],area=sizes[t].x>0 && sizes[t].y>0 ? (uint32_t)sizes[t].x*(uint32_t)sizes[t].y : 0u;
  if(e==B64_MASK_OPAQUE)continue;
  if(!area || (e!=B64_MASK_TRANSPARENT && (e<B64_MASK_HEADER || e>bits_size || (area+7u)/8u>bits_size-e)))return (int32_t)t;
 }
 return -1;
}
