/* SPDX-License-Identifier: MIT */
/* A tile directory entry's cooked size from its size code and the tile's
 * source size (docs/formats/n64-tiles.md 1): code 0 the source size,
 * 1..0x7f 2^(code-1), 0x80+k the source size halved k times, each time
 * rounding up. The cook's side is tools/cook/n64_tiles.py size_code; `make
 * tilesize-unit` runs the two against each other. */
#ifndef B64_RES_TILESIZE_H
#define B64_RES_TILESIZE_H
static inline unsigned b64_tile_size(unsigned code,unsigned source)
{
 if(!code)return source;
 if(code<0x80u)return code<=16u ? 1u<<(code-1u) : 0u;   /* sizes are 16 bits: beyond them, no tile */
 for(code-=0x80u;code;--code)source=(source+1u)/2u;
 return source;
}
#endif
