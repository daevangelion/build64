/* SPDX-License-Identifier: MIT */
#ifndef B64_RES_OVERLAY_H
#define B64_RES_OVERLAY_H
#include <stdint.h>
/* A custom map's slot image (docs/formats/n64-custom.md 4): a 128-byte
 * header, then the overlay pack. The check runs in code unit `mapload`
 * (engine/res/mapload_overlay.c); its resident entry b64_overlay_mount
 * (engine/res/map.c) runs the unit, so a caller inside another unit asks
 * its resident caller to (the QW client: QWC_REQ_OVERLAY). */
#define B64_SLOT_HEADER 128u
#define B64_SLOT_MAGIC 0x42363443u   /* "B64C" */
#define B64_SLOT_VERSION 1u
/* Overlay sections: the map directory, its core and records, tile set 0's
 * directory, metadata and mask directory (required), the custom tiles'
 * texels and mask bitmaps (optional). */
#define B64_OVERLAY_MIN 6u
#define B64_OVERLAY_MAX 8u
/* A custom map's name (docs/specs/net-custommaps.md 6.3): 1-12 of a-z 0-9
 * _ -, not a stock map's (e1m1..e6m9, bb1-bb8, dm1-dm3, cp01-cp09, cpsl,
 * cpbb01-cpbb04). 1 when `n` (NUL-terminated within 16) is one. */
static inline int b64_custom_name_ok(const char *n)
{
 uint32_t i;
 for(i=0;i<16u && n[i];++i)
  if(i>=12u || !((n[i]>='a' && n[i]<='z') || (n[i]>='0' && n[i]<='9') || n[i]=='_' || n[i]=='-'))return 0;
 if(!i || i>=16u)return 0;
 if(i==4 && n[0]=='e' && n[1]>='1' && n[1]<='6' && n[2]=='m' && n[3]>='1' && n[3]<='9')return 0;
 if(i==3 && n[0]=='b' && n[1]=='b' && n[2]>='1' && n[2]<='8')return 0;
 if(i==3 && n[0]=='d' && n[1]=='m' && n[2]>='1' && n[2]<='3')return 0;
 if(i==4 && n[0]=='c' && n[1]=='p' && n[2]=='0' && n[3]>='1' && n[3]<='9')return 0;
 if(i==4 && n[0]=='c' && n[1]=='p' && n[2]=='s' && n[3]=='l')return 0;
 if(i==6 && n[0]=='c' && n[1]=='p' && n[2]=='b' && n[3]=='b' && n[4]=='0' && n[5]>='1' && n[5]<='4')return 0;
 return 1;
}
typedef struct {
 /* in */
 uint32_t rom, bytes;          /* the slot image: ROM offset, bytes written there */
 uint32_t content;             /* the cart pack's content id (CRC-32 of its file table) */
 uint8_t map_sha[32], art_sha[32]; /* the server's announcement (MAPINFO) */
 /* out */
 int32_t result;               /* 0 mounted, -1 refused */
 char name[16];                /* the map's name in the overlay's directory */
 char why[48];                 /* the refusal */
} b64_overlay_call_t;
/* The limits the cart's rows set (tile directory and metadata rooms, the
 * map row) and the reader of the slot (the cart: engine I/O). */
typedef struct { uint32_t dir_room, meta_room, map_row, texels, mbits; } b64_overlay_limits_t;
typedef void (*b64_overlay_read_fn)(void *dst, uint32_t offset, uint32_t bytes, void *context);
/* Every rule of the header, the hash and the file table, then the map's
 * (b64_overlay_map_check); 0, or -1 with c->why set. On success `table`
 * (B64_PACK_OVERLAY_TABLE bytes) holds the overlay's file table and
 * *table_bytes its size. No allocation; reads through `read` only within
 * c->bytes, at offsets and of sizes that are multiples of 16. */
int b64_overlay_check(b64_overlay_call_t *c, const b64_overlay_limits_t *lim, b64_overlay_read_fn read, void *context,
                      uint8_t *table, uint32_t *table_bytes);
/* The tile set's sections and the map's against what the engine and the
 * game take (docs/specs/net-custommaps.md 6, engine/res/mapload_mapcheck.c):
 * NULL, or the refusal. `end`: the slot bytes the overlay covers; `paths`:
 * 1,024 entries of scratch. */
const char *b64_overlay_map_check(const b64_overlay_limits_t *lim, b64_overlay_read_fn read, void *context, uint32_t end,
                                  const uint8_t *table, uint32_t tb, uint16_t *paths);
/* Resident: check the slot and mount its overlay over the pack (0), or
 * refuse with c->why (-1, nothing mounted). Loading state only. */
int b64_overlay_mount(b64_overlay_call_t *c);
void b64_overlay_unmount(void);
#endif
