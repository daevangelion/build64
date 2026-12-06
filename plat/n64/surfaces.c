/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054. */
/* Explicit surfaces: bypass the SDK's optional bank-choosing allocator.
 * Export its public adapter ABI so its default heap arenas are never linked.
 * These bytes belong to FIXED rows, never to libheap or a hidden bank. */
#include <libdragon.h>
#include <rba_ld.h>
#include "b64/mem.h"
#include "b64/gpu.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "plat/n64/gpu.h"
#include "plat/n64/surfaces.h"
static unsigned framebuffer_count;
static int z_allocated;
extern uint32_t sys_hardware_rdram;
/* Architecture D27: with an Expansion Pak the frame buffers and the Z
 * buffer are in its 4 MiB, each sized for 640x400 whatever the mode
 * (display_change keeps them): three frame buffers back to back from
 * 0x480000 (the 512 KiB below stay the high-memory guard's, which the
 * highmem probe writes), the Z buffer alone in bank 7. The stock rows
 * (fb, zbuf) stay carved and unused. The mode changes in plat/n64/display.c
 * (code unit front). */
#define PAK_Z 0x80700000u
int sys_display_pak;
vi_borders_t sys_display_borders;
uintptr_t sys_stack_base(void) { return 0x80400000u-B64_BYTES_stack; }
uintptr_t sys_z_base(void) { return sys_stack_base()-B64_POOL_BYTES(zbuf); }
uintptr_t sys_fb_base(void) { return sys_z_base()-B64_POOL_BYTES(fb); }
int rba_ld_init(const rba_ld_config_t *cfg) { (void)cfg; sys_memory_boot(); return 0; }
bool rba_ld_ready(void) { return mem_is_booted(); }
void *rba_ld_alloc_surface(size_t bytes)
{
 uintptr_t base=(sys_display_pak ? PAK_FB0 : sys_fb_base())+framebuffer_count*bytes;
 if(bytes!=(sys_display_pak ? PAK_FB_BYTES : B64_WIDTH*B64_HEIGHT*2u) || framebuffer_count>=2u+(unsigned)sys_display_pak)
  sys_error("pool fb invalid surface allocation");
 ++framebuffer_count; data_cache_hit_invalidate((void *)base,bytes);
 log_printf("placement: fb%u=%08lx bytes=%lu bank=%lu\n",framebuffer_count-1,(unsigned long)base,(unsigned long)bytes,(unsigned long)((base&0x1fffffffu)>>20));
 return UncachedAddr((void *)base);
}
void *rba_ld_alloc_z(size_t bytes)
{
 uintptr_t base=sys_display_pak ? PAK_Z : sys_z_base();
 if(bytes!=(sys_display_pak ? PAK_FB_BYTES : B64_POOL_BYTES(zbuf)) || z_allocated)sys_error("pool zbuf invalid surface allocation");
 z_allocated=1; data_cache_hit_invalidate((void *)base,bytes);
 log_printf("placement: z=%08lx bytes=%lu bank=%lu\n",(unsigned long)base,(unsigned long)bytes,(unsigned long)((base&0x1fffffffu)>>20));
 return UncachedAddr((void *)base);
}
void *rba_ld_alloc_stream(size_t bytes) { sys_error("pool io unassigned bank stream %lu",(unsigned long)bytes); }
/* The Pak's RDRAM the display leaves: between the third frame buffer and
 * the Z buffer, and above the Z buffer (the 512 KiB below PAK_FB0 stay the
 * high-memory guard's). */
void sys_memory_boot_pak(void)
{
 mem_region_t room[2];
 _Static_assert(PAK_Z-(PAK_FB0+3u*PAK_FB_BYTES)==B64_PAK_ROOM0_BYTES && 0x80800000u-(PAK_Z+PAK_FB_BYTES)==B64_PAK_ROOM1_BYTES,
                "include/b64/mem.h B64_PAK_ROOM*_BYTES");
 if(sys_hardware_rdram!=8u*1024u*1024u)sys_error("this cart needs the Expansion Pak");
 room[0].base=(void *)(PAK_FB0+3u*PAK_FB_BYTES); room[0].bytes=B64_PAK_ROOM0_BYTES;
 room[1].base=(void *)(PAK_Z+PAK_FB_BYTES); room[1].bytes=B64_PAK_ROOM1_BYTES;
 mem_boot_carve_pak(room,2u);
}
void rba_ld_free(void *ptr) { sys_error("fixed pool surface free %p",ptr); }
void rba_ld_dump(void)
{ log_printf("placement: fixed surfaces fb=%u z=%d\n",framebuffer_count,z_allocated); }
/* Boot: the stock display (320x240, two buffers in the fb row, Z in the
 * zbuf row), or with the Pak its three buffers and Z there, allocated at
 * 640x400 and shown at 320x240 (B64_PAK_MODE's mode in test builds) until
 * sys_display_set. */
void sys_display_boot(void)
{
 static const resolution_t pak_modes[]={{.width=640,.height=400,.interlaced=INTERLACE_FULL},{.width=320,.height=240},
  {.width=640,.height=240},{.width=640,.height=400,.interlaced=INTERLACE_FULL}};
 surface_t *z;
 int pak=sys_hardware_rdram==8u*1024u*1024u;
 /* A pool table without the fb row (include/b64/pools-sw.def) has its
  * display only in the Pak; Shadow Warrior's boot takes its stock table
  * without a Pak (mem_select), which has one. */
 if(!B64_POOL_BYTES(fb) && !pak)sys_error("this cart needs the Expansion Pak");
 sys_display_pak=pak;
 display_init(pak_modes[!pak],DEPTH_16_BPP,2+pak,GAMMA_NONE,FILTERS_DISABLED);
 z=display_get_zbuf();
 if(framebuffer_count!=2u+pak || !z_allocated || (uintptr_t)CachedAddr(z->buffer)!=(pak ? PAK_Z : sys_z_base()))
  sys_error("fixed surface placement mismatch");
 if(pak) {
#ifdef B64_PAK_MODE
  display_change(pak_modes[1+B64_PAK_MODE],DEPTH_16_BPP,3,GAMMA_NONE,FILTERS_DISABLED);
  log_printf("display: mode=%u (B64_PAK_MODE)\n",B64_PAK_MODE);
#else
  display_change(pak_modes[1],DEPTH_16_BPP,3,GAMMA_NONE,FILTERS_DISABLED);
#endif
  b64_gpu_async=1;
 }
 mem_fixed(B64_MEM_fb,(void *)sys_fb_base(),B64_POOL_BYTES(fb));
 mem_fixed(B64_MEM_zbuf,(void *)sys_z_base(),B64_POOL_BYTES(zbuf));
}
unsigned sys_display_modes(void) { return sys_display_pak ? SYS_DISPLAY_MODES : 1u; }
