/* SPDX-License-Identifier: MIT */
#ifndef B64_NET_CUSTOM_H
#define B64_NET_CUSTOM_H
#include <stdint.h>
#include "engine/res/overlay.h"
/* Custom maps served by an online server (docs/specs/net-custommaps.md,
 * docs/formats/n64-custom.md 2): the messages and their limits. Fixed
 * headers, little endian (net-qw.md 2), except the bridge's link messages
 * (big endian, as LINK). Ids in include/b64/net.h:
 * B64_QW_MAPREQ (client -> server: file u8, from chunk u32: send file
 * `file` from chunk `from`), B64_QW_MAPACK (client -> server: file u8, next
 * u32 (every chunk below received), bits u32 (chunk next+1+k)),
 * B64_QW_MAPCHUNK (server -> client: file u8, chunk u32, bytes u16, then
 * the bytes, at most B64_MAP_CHUNK), B64_QW_MAPINFO (server -> client, with
 * SERVERINFO until JOIN: the custom map, B64_MAPINFO_BYTES);
 * B64_NET_MSG_MAPREADY (bridge -> client: phase u8, done BE32, total BE32,
 * slot ROM offset BE32, slot bytes BE32), B64_NET_MSG_MAPREFUSE (bridge ->
 * client: the reason, NUL-terminated, at most 47 characters). */
#include "b64/net.h"
enum { B64_MAP_FILE_MAP = 0, B64_MAP_FILE_ART = 1 };
/* MAPREADY phases (the progress screen: bytes and percent of the phase). */
enum { B64_MAP_PHASE_DOWNLOAD = 1, B64_MAP_PHASE_COOK = 2, B64_MAP_PHASE_WRITE = 3, B64_MAP_PHASE_READY = 4 };
#define B64_MAP_CHUNK 1024u                     /* spec 2 */
#define B64_MAP_MAX (4u * 1024u * 1024u)        /* spec 1 */
#define B64_ART_MAX (16u * 1024u * 1024u + 16u + 24u * 256u)  /* the blob: 16 MiB of ART files and their directory */
#define B64_MAPINFO_BYTES 92u
#define B64_MAPREADY_BYTES 18u
#define B64_MAPINFO_ART 1u                      /* flags: an art blob */
#define B64_MAPINFO_PC_ONLY 2u                  /* flags: too large for the N64 (the server's own fit proof) */
/* MAPINFO: kind, version 1, flags, 0, map bytes LE32, art bytes LE32, map
 * SHA-256, art SHA-256 (zeros: no art), name (16, NUL-padded). */
typedef struct {
 uint32_t flags, map_bytes, art_bytes;
 uint8_t map_sha[32], art_sha[32];
 char name[16];
} b64_mapinfo_t;
static inline uint32_t b64_le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24; }
static inline void b64_put_le32(uint8_t *p, uint32_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24); }
/* 0, or -1 for a message that breaks a rule (sizes, name). */
static inline int b64_mapinfo_read(const uint8_t *m, uint32_t n, b64_mapinfo_t *out)
{
 uint32_t i;
 if(n!=B64_MAPINFO_BYTES || m[0]!=B64_QW_MAPINFO || m[1]!=1u)return -1;
 out->flags=m[2]; out->map_bytes=b64_le32(m+4); out->art_bytes=b64_le32(m+8);
 for(i=0;i<32u;++i) { out->map_sha[i]=m[12u+i]; out->art_sha[i]=m[44u+i]; }
 for(i=0;i<16u;++i)out->name[i]=(char)m[76u+i];
 if(!out->map_bytes || out->map_bytes>B64_MAP_MAX || out->art_bytes>B64_ART_MAX ||
    !(out->flags&B64_MAPINFO_ART)!=!out->art_bytes || out->name[15] || !b64_custom_name_ok(out->name))return -1;
 for(i=0;i<16u && out->name[i];++i) { }
 for(;i<16u;++i)if(out->name[i])return -1;
 return 0;
}
static inline uint32_t b64_mapinfo_write(uint8_t *m, const b64_mapinfo_t *in)
{
 uint32_t i;
 m[0]=B64_QW_MAPINFO; m[1]=1u; m[2]=(uint8_t)in->flags; m[3]=0;
 b64_put_le32(m+4,in->map_bytes); b64_put_le32(m+8,in->art_bytes);
 for(i=0;i<32u;++i) { m[12u+i]=in->map_sha[i]; m[44u+i]=in->art_sha[i]; }
 for(i=0;i<16u;++i)m[76u+i]=(uint8_t)in->name[i];
 return B64_MAPINFO_BYTES;
}
#endif
