/* SPDX-License-Identifier: MIT */
/* The transport under the online link (docs/design/net.md section 2): one
 * frame at a time each way, as SummerCart64 USB moves them. plat/n64/net.c
 * drives the SC64 registers and buffer; plat/host/net.c speaks the same
 * byte stream as the SC64's USB side over a local socket to the bridge.
 * All of it is code unit `net`, called by engine/net/net_link.c only. */
#ifndef B64_NET_LINK_H
#define B64_NET_LINK_H
#include <stdint.h>
#include "b64/net.h"
/* Resident state the unit sets (engine/net/net.c). */
extern uint8_t b64_net_on;
/* 0: present; frames land in `rx` (4-byte aligned, B64_NET_FRAME_MAX
 * bytes). The transport counts its commands and step costs into `stats`. */
int sys_net_open(uint8_t *rx, b64_net_stats_t *stats);
/* One step of work; never waits on a command (cart: nothing while a ROM
 * piece is in flight, and the PI left idle). */
void sys_net_step(void);
/* Arm the one receive-status poll of this tick. */
void sys_net_poll(void);
/* A frame may be handed over: the previous one has been taken. */
int sys_net_tx_ready(void);
/* Send `bytes` of `frame` (4-byte aligned, kept unchanged until
 * sys_net_tx_ready). */
void sys_net_tx(const uint8_t *frame, uint32_t bytes);
/* Bytes of the frame received into `rx`, 0 none; the frame stays there
 * until sys_net_rx_done, and the transport takes no other meanwhile. */
uint32_t sys_net_rx(void);
void sys_net_rx_done(void);
/* The frame in `rx` failed its check: copy it again from where it came
 * (1), or not possible (0: the host's frames come from a socket). */
int sys_net_rx_again(void);
/* Close: the command in flight finished (cart), the socket closed (host);
 * sys_net_open may follow. */
void sys_net_close(void);
/* The client's status words (net.md 3.7), once a second and at its end:
 * the SC64 keeps them where the bridge reads them over USB; the host
 * ignores them. */
#define B64_NET_STATUS_WORDS 43u
void sys_net_status(const uint32_t *words, uint32_t count);
/* The custom-map slot this client offers the bridge in its HELLO
 * (docs/formats/n64-custom.md 4): ROM offset and *bytes (0: none). Cart:
 * sys_slot; host: a cart's slot behind the ROM file (B64_SLOT_BYTES sets
 * its size, a smaller cart's for tests). */
uint32_t sys_net_slot(uint32_t *bytes);
void net_link_pump(void);
/* Leaving online play: staged messages flushed (bounded), transport
 * closed, link forgotten (b64_net_on 0). */
void b64_net_close(void);
/* The QW client's operations (engine/net/qw_client.c), op >> 24 >= 0x10. */
uint32_t b64_qw_unit(uint32_t op);
#endif
