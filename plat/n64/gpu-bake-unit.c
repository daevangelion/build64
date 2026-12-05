/* SPDX-License-Identifier: MIT */
/* Test builds only (B64_BAKE=1): code unit `bake`'s cart part. The draw
 * overlay's images (plat/n64/rsp_bakedraw.S) sit in the unit's read-only
 * data, mapped and so not DMA-able: copied into the bake's work area at
 * the first map and registered from there (the ucode records and the
 * overlay id are resident: a unit's writable data stays in the image). */
#include <libdragon.h>
#include <string.h>
#include "engine/render/bakeint.h"
#include "engine/core/sys.h"
DEFINE_RSP_UCODE(rsp_bakedraw);
static rsp_ucode_t copy;
void bake_gpu_set_overlay(uint32_t id);   /* plat/n64/gpu-bake.c */
static uint8_t *put(uint8_t **at,const void *from,uint32_t bytes)
{
 uint8_t *p=*at;
 memcpy(p,from,bytes);
 data_cache_hit_writeback(p,bytes);
 *at+=(bytes+15u)&~15u;
 return p;
}
void bake_gpu_unit_init(uint8_t *dst,uint32_t room)
{
 uint32_t code=(uint32_t)((uint8_t *)rsp_bakedraw.code_end-rsp_bakedraw.code),data=(uint32_t)((uint8_t *)rsp_bakedraw.data_end-(uint8_t *)rsp_bakedraw.data);
 uint32_t meta=(uint32_t)((uint8_t *)rsp_bakedraw.meta_end-rsp_bakedraw.meta); uint8_t *at=dst;
 if(code+data+meta+48u>room)sys_error("bake: overlay images of %lu bytes",(unsigned long)(code+data+meta));
 copy=rsp_bakedraw;
 copy.code=put(&at,rsp_bakedraw.code,code); copy.code_end=copy.code+code;
 copy.data=put(&at,rsp_bakedraw.data,data); copy.data_end=(uint8_t *)copy.data+data;
 copy.meta=put(&at,rsp_bakedraw.meta,meta); copy.meta_end=copy.meta+meta;
 bake_gpu_set_overlay(rspq_overlay_register(&copy));
}
