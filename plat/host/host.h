/* SPDX-License-Identifier: MIT */
#ifndef B64_HOST_H
#define B64_HOST_H
#include <stdint.h>
/* Host-only: bind the modelled cart to a file (the built ROM, or a test
 * fixture). Returns its size, or -1 (unreadable, over 64 MiB, read pending). */
int sys_cart_open(const char *path);
/* The path sys_cart_open bound (NULL before). */
const char *host_cart_path(void);
/* Where sys_shot_index writes: the --shot path. */
void sys_shot_base(const char *path);
int b64_selftest(void);
/* Sleep about 200 microseconds (real-time loops waiting for the clock). */
void host_nap(void);
/* The server's pads (plat/host/server.c): what sys_pad_read returns for
 * `port` from now on, and that a controller is connected there. Other host
 * runs never call it: their pads stay zero and unconnected. */
void host_pad_set(unsigned port, uint16_t buttons, int8_t x, int8_t y);
/* The custom-map slot behind the ROM file (engine/core/sys.h sys_slot):
 * write `count` bytes at ROM offset `offset` (0, or -1 outside the slot's
 * memory: 64 MiB on the host, more than any cart's slot, so a PC client
 * takes the full map; the slot a host client offers a bridge is a cart's,
 * plat/host/net.c). */
int host_slot_write(uint32_t offset, const void *bytes, uint32_t count);
/* A slot image file into the slot: its ROM offset and bytes (0, or -1). */
int host_slot_load(const char *path, uint32_t *rom, uint32_t *bytes);

/* ---- the server list (docs/specs/net-master.md) ---- */
#include "b64/net.h"
/* A server's status (plat/host/status.c): what a STATUS_REPLY carries
 * (include/b64/net.h B64_NET_STATUS_*) and a heartbeat names. */
typedef struct {
 uint16_t protocol, port;
 uint8_t players, bots, slots, flags, mode;
 char name[B64_NET_STATUS_NAME_MAX + 1u];
 char map[B64_NET_STATUS_MAP_MAX + 1u];
 uint64_t id;          /* the server's id for this run (0: none, an older server) */
} host_status_t;
/* The server's parts others own: its bots (server bots), the custom-map
 * flags (B64_NET_STATUS_CUSTOM, _PC_ONLY). b64-server reads them into its
 * status replies and heartbeats; other programs ignore them. */
void server_status_set_bots(int32_t bots);
void server_status_set_custom(uint8_t flags);
extern int32_t host_status_bots;
extern uint8_t host_status_custom;
/* The STATUS_REPLY payload of s into out (at most B64_NET_STATUS_FIXED +
 * name + map + B64_NET_STATUS_ID_BYTES bytes; the id only with with_id);
 * its length. */
uint32_t host_status_write(const host_status_t *s, uint8_t *out, int with_id);
/* A STATUS_REPLY payload read (id 0 when it carries none): 0, or -1
 * malformed. */
int host_status_read(const uint8_t *p, uint32_t bytes, host_status_t *s);
/* A random server id, never 0 (getrandom; the clock and pid without it). */
uint64_t host_status_new_id(void);
/* The STATUS query datagram (B64_NET_STATUS_QUERY_BYTES) with this nonce. */
uint32_t host_status_query(uint8_t *out, uint32_t nonce);
/* The heartbeat's JSON body (docs/specs/net-master.md 1) of s into out. */
uint32_t host_status_json(const host_status_t *s, char *out, uint32_t capacity);
/* The master's URL: B64_NET_MASTER when set (empty: none), else the
 * build's B64_MASTER_URL (empty until the Worker has a hostname). */
const char *host_master_url(void);

/* A child process (curl, or B64_CURL) whose standard output is collected
 * into buf (plat/host/fetch.c); never blocks. */
typedef struct {
 int pid, fd, status;
 char *buf;
 uint32_t cap, len;
} host_fetch_t;
/* Starts `curl -s -4 -m SECONDS -w '\n%{http_code}' ARGS... URL`: 0, or
 * -1 (no curl). post: a JSON body to POST, or NULL for GET. */
int host_fetch_start(host_fetch_t *f, const char *url, const char *post, unsigned seconds, char *buf, uint32_t cap);
/* 1 still running; 0 done: buf holds the body (NUL-terminated) and the
 * HTTP status is returned in *http (0: no answer). */
int host_fetch_step(host_fetch_t *f, int *http);
void host_fetch_stop(host_fetch_t *f);

/* The server browser's search (plat/host/browse.c, the PC's in-process
 * bridge; tools/net/bridge.py does the same for the cart): the master's
 * list (host_master_url) and the LAN's servers (STATUS broadcast to
 * B64_NET_LAN, default 255.255.255.255 and every interface's broadcast
 * address, on ports B64_NET_LAN_PORT, default B64_NET_PORT, and the next
 * B64_NET_LAN_PORTS - 1), one entry per address, each asked its status
 * (2 s, else unreachable); `first` (HOST:PORT or empty) is entry 0, the
 * rest by state then ping. */
int host_browse_start(const char *first);
/* 1 while searching; 0 done. */
int host_browse_step(void);
const b64_net_server_t *host_browse_result(uint32_t *count);

/* Port mapping for a public server (plat/host/portmap.c): a child process
 * maps UDP `port` on the gateway (UPnP-IGD, else NAT-PMP, else PCP), logs
 * the result (`portmap:` lines), renews it and removes it when stopped. */
void host_portmap_start(unsigned port);
void host_portmap_stop(void);
#endif
