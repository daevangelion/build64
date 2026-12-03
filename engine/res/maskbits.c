/* SPDX-License-Identifier: MIT */
/* The texel masks' lookup rule (docs/formats/n64-masks.md); the directory
 * check is in code unit `mapload` (engine/res/mapload_maskbits.c). */
#include "engine/res/maskbits.h"
int32_t b64_mask_texel(uint32_t entry,int32_t h,int32_t x,int32_t y,b64_mask_fetch_fn fetch,void *context)
{
 uint32_t bit,byte;
 if(entry==B64_MASK_OPAQUE)return 0;
 if(entry==B64_MASK_TRANSPARENT)return 1;
 bit=(uint32_t)x*(uint32_t)h+(uint32_t)y; byte=entry+(bit>>3);
 return (fetch(byte/B64_MASK_BLOCK,context)[byte%B64_MASK_BLOCK]>>(bit&7u))&1;
}
