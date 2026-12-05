/* SPDX-License-Identifier: MIT */
#ifndef B64_HOST_NET_H
#define B64_HOST_NET_H
#include <stdint.h>
/* The host transport's bridge in-process (plat/host/net.c, B64_NET_UDP)
 * and the custom-map download it does as a bridge would
 * (plat/host/custom.c). */
/* A message to the client (queued as the server's are), or to the server
 * (one DATA datagram). */
void host_net_to_client(const uint8_t *msg, uint32_t bytes);
void host_net_to_server(const uint8_t *msg, uint32_t bytes);
/* The server's MAPINFO seen on its way to the client: the download starts
 * (once per map); a MAPCHUNK: taken (1, never queued to the client). */
void host_dl_mapinfo(const uint8_t *msg, uint32_t bytes);
int host_dl_chunk(const uint8_t *msg, uint32_t bytes);
/* Once per transport step: requests, acknowledgements, progress, the cook. */
void host_dl_step(void);
/* A new session (the client's HELLO) or the transport's close. */
void host_dl_reset(void);
#endif
