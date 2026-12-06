/* SPDX-License-Identifier: MIT */
/* Test builds only (B64_BAKE=1; engine/render/bake.h): the cart back end
 * of the baked static-sector prototype, plat/n64/rsp_bakedraw.S's commands
 * queued in order with plat/n64/gpu.c's batches and the materials' RDP
 * records. The overlay is registered by code unit `bake`
 * (plat/n64/gpu-bake-unit.c) at the first map. */
#include <libdragon.h>
#include <string.h>
#include "engine/render/bake.h"
#include "plat/n64/gpu.h"
#include "engine/core/sys.h"
void b64_gpu_flush(void);   /* plat/n64/gpu.c (B64_BAKE) */
enum { CMD_VIEW, CMD_DRAW, CMD_STATS };
static uint32_t ovl;
static int ready;
static uint32_t stats_buf[16] __attribute__((aligned(16))), zeros[16] __attribute__((aligned(16)));
static uint32_t swap16(int32_t v) { return (uint32_t)v<<16|(uint32_t)v>>16; }
void bake_gpu_set_overlay(uint32_t id)
{
 ovl=id;
 memset(zeros,0,sizeof(zeros)); data_cache_hit_writeback(zeros,sizeof(zeros));
 ready=1;
}
void bake_gpu_publish(const void *p,uint32_t bytes) { data_cache_hit_writeback(p,bytes); }
void bake_gpu_kick(void) { b64_gpu_flush(); rspq_flush(); }
void bake_gpu_view(const bake_view_t *v)
{
 int sx;
 if(!ready)sys_error("bake: overlay not registered");
 b64_gpu_flush();
 /* the view's screen scale and place on a 640-wide screen doubled, on the
  * 400-row one rows times 5/3 (architecture D27) */
 sx=b64_gpu_wide();
 rspq_write(ovl,CMD_VIEW,(uint32_t)(uint16_t)b64_gpu_rows(v->horizon_q2),(uint32_t)v->cosine<<16|(uint16_t)v->sine,swap16(v->far_q4+1),
            swap16(v->fog_q4),(uint32_t)(uint16_t)v->fog_k,(uint32_t)(v->xk_q16*(1+sx)),(uint32_t)b64_gpu_rows(v->yk_q16),
            (uint32_t)(uint16_t)(v->xoff_q2*(1+sx)));
}
void bake_gpu_draw(const bake_draw_t *d)
{
 b64_gpu_flush();
 rdpq_write(-1,ovl,CMD_DRAW,PhysicalAddr(d->chunk),d->bytes|d->mode<<16,PhysicalAddr(d->bright),(uint32_t)(uint16_t)d->shade,
            swap16(d->qd),swap16(d->qs),(uint32_t)d->rd16<<16|(uint32_t)(uint16_t)d->rs16,swap16(d->u0),(uint32_t)(uint16_t)d->vis,
            (uint32_t)(uint16_t)d->soff<<16|(uint16_t)d->toff);
}
void bake_gpu_stats(uint32_t out[16])
{
 if(!ready) { memset(out,0,16u*sizeof(uint32_t)); return; }
 data_cache_hit_writeback_invalidate(stats_buf,sizeof(stats_buf));
 rspq_write(ovl,CMD_STATS,PhysicalAddr(stats_buf),PhysicalAddr(zeros));
 b64_gpu_rsp_wait();
 data_cache_hit_invalidate(stats_buf,sizeof(stats_buf));
 memcpy(out,stats_buf,sizeof(stats_buf));
}
