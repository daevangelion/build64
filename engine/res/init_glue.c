/* SPDX-License-Identifier: MIT */
/* Code unit `init` (engine/code/boot.h): the pack's math tables (section
 * TABL) bound into the Build API, once, from the `io` row. */
#include "b64/pack.h"
#include "b64/mem.h"
#include "b64/build.h"
#include "engine/code/boot.h"
#define TABLE_BYTES 5376u      /* sin[2048], atan[640] */
static int tables_bound;
void init_tables_bind(void)
{
 uint8_t *data;
 if(tables_bound)return;
 data=b64_mem_alloc(B64_MEM_io,TABLE_BYTES+4096u*2u);
 b64_pack_load(B64_ID_TABLES,data,TABLE_BYTES);
 b64_swap16(data,TABLE_BYTES/2u);
 build_sqrt_table((uint16_t *)(void *)(data+TABLE_BYTES));
 build_bind_tables((const int16_t *)(const void *)data,(const int16_t *)(const void *)(data+4096),
                   (const uint16_t *)(const void *)(data+TABLE_BYTES));
 tables_bound=1;
}
