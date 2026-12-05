/* SPDX-License-Identifier: MIT */
/* The online link's transport on the host (docs/design/net.md sections 3.4
 * and 4). Two back ends, chosen at open:
 *
 * B64_NET_SOCKET=PATH: the SummerCart64's USB byte stream over a local
 * socket to the bridge (tools/net/bridge.py --listen PATH), so that a host
 * client runs the same link code, bridge and server path as the cart.
 * Upstream frames go out as the SC64 sends them (`PKT` 'U', datatype and
 * 24-bit length, the frame); downstream frames arrive as the bridge writes
 * them to the SC64 (`CMD` 'U', datatype, length).
 *
 * B64_NET_UDP=HOST:PORT: the bridge's job in-process (the PC client and the
 * host test clients): the server's UDP protocol (12-byte header; HELLO with
 * the session token every 1 s until WELCOME, and at once (at most every
 * 200 ms) when the server's DATA arrives meanwhile; an empty DATA after
 * 1 s without traffic; HELLO with the token again after 3 s of server
 * silence; BYE at exit), and towards engine/net/net_link.c exactly the frames the
 * bridge would deliver: LINK messages on the client's HELLO and on every
 * link state change, the server's messages queued (512, the oldest dropped)
 * and packed into downstream frames, one outstanding until an upstream
 * frame acknowledges it (resent after 1.5 s unacknowledged); upstream
 * frames' messages go out as DATA, one message per datagram at most
 * B64_NET_MSG_MAX.
 * The server browser (docs/specs/net-master.md 3), as the bridge's: an
 * empty B64_NET_UDP (the PC's SERVER BROWSER) or B64_NET_BROWSE opens the
 * link with no server or with B64_NET_UDP as the list's first entry; the
 * client's LIST_REQ leaves any server and starts the search
 * (plat/host/browse.c), whose entries go down as LIST_ENTRY and LIST_END;
 * its CONNECT joins the server it names.
 *
 * Either way, as on the cart, one downstream frame is taken per armed poll
 * and none while the previous one is still in `rx`. */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include "b64/net.h"
#include "b64/res.h"
#include "engine/net/link.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#include "engine/net/custom.h"
#include "plat/host/host.h"
#include "plat/host/net.h"
#define CMD_HEADER 12u
static struct {
 int fd, poll, rx_ready, udp;
 uint32_t rx_len, have;
 uint8_t *rx; b64_net_stats_t *st;
 uint8_t in[CMD_HEADER + 8192u];
 /* a MEMORY_WRITE (`CMD` 'M', the custom-map slot) still streaming in */
 uint32_t m_left, m_at; int m_on, m_bad;
} n = { .fd = -1 };
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3]; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8 | p[1]; }
static void put16(uint8_t *p, uint32_t v) { p[0]=(uint8_t)(v>>8); p[1]=(uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16); p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v; }

/* ---- B64_NET_UDP: the bridge in-process (tools/net/bridge.py Bridge) ---- */
#define UDP_HEADER 12u
#define QUEUE_MAX 512u
#define HELLO_EVERY_US 1000000u
#define KEEPALIVE_EVERY_US 1000000u
#define SERVER_SILENT_US 3000000u
#define RESEND_AFTER_US 1500000u
#define HELLO_AGAIN_US 200000u
enum { T_HELLO = 1, T_WELCOME = 2, T_DATA = 3, T_BYE = 4 };
static struct {
 struct sockaddr_in server;
 int client_up, link, have_server, browsing;
 char first[64];   /* B64_NET_UDP: the list's first entry */
 uint16_t client_id, down_seq, up_seq;
 uint32_t token, seq, ack;
 uint64_t last_hello, last_to, last_from;
 /* The outstanding downstream frame: built, taken into rx at `at`. */
 int out_have, out_taken; uint16_t out_seq; uint32_t out_len; uint64_t out_at;
 uint8_t out[B64_NET_FRAME_MAX];
 /* Server messages waiting for the client, each with its BE16 length. */
 uint32_t q_head, q_count; uint16_t q_len[QUEUE_MAX]; uint8_t q[QUEUE_MAX][2u + B64_NET_MSG_MAX];
 /* Send times of recent datagrams by seq, for the round trip. */
 uint32_t sent_seq[256]; uint64_t sent_at[256];
 uint32_t up_frames, up_hello, down_frames, down_resent, msgs_up, msgs_down, dropped_unjoined, dropped_queue, dropped_size,
  udp_out, udp_in, seq_gaps, bad_up, reconnects;
 uint64_t usb_rtt_sum, udp_rtt_sum; uint32_t usb_rtt_n, usb_rtt_max, udp_rtt_n, udp_rtt_max;
} u;
static uint64_t now_us(void)
{
 struct timespec t;
 clock_gettime(CLOCK_MONOTONIC,&t);
 return (uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u;
}
static void udp_send(unsigned kind, const uint8_t *payload, uint32_t bytes)
{
 uint8_t d[UDP_HEADER+2u+B64_NET_MSG_MAX];
 uint64_t now=now_us();
 if(bytes>sizeof(d)-UDP_HEADER)sys_error("net: udp datagram of %lu bytes",(unsigned long)bytes);
 ++u.seq;
 d[0]=B64_NET_VERSION; d[1]=(uint8_t)kind; put16(d+2,u.client_id); put32(d+4,u.seq); put32(d+8,u.ack);
 if(bytes)memcpy(d+UDP_HEADER,payload,bytes);
 u.sent_seq[u.seq&255u]=u.seq; u.sent_at[u.seq&255u]=now;
 if(sendto(n.fd,d,UDP_HEADER+bytes,0,(const struct sockaddr *)&u.server,sizeof(u.server))>=0)++u.udp_out;
 else if(errno!=ECONNREFUSED && errno!=ENETUNREACH && errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR)
  sys_error("net: udp send: %s",strerror(errno));
 u.last_to=now;
}
static void queue_message(const uint8_t *m, uint32_t bytes)
{
 uint32_t k;
 if(u.q_count>=QUEUE_MAX) { u.q_head=(u.q_head+1u)%QUEUE_MAX; --u.q_count; ++u.dropped_queue; }
 k=(u.q_head+u.q_count++)%QUEUE_MAX;
 memcpy(u.q[k],m,bytes); u.q_len[k]=(uint16_t)bytes;
}
static void link_message(void)
{
 uint8_t m[10];
 put16(m,8); m[2]=B64_NET_MSG_LINK; m[3]=(uint8_t)u.link; put16(m+4,u.client_id); put32(m+6,u.token);
 queue_message(m,sizeof(m));
}
static void set_link(int state)
{
 if(state==u.link)return;
 u.link=state;
 log_printf("net: udp link %s client=%u\n",state==B64_NET_LINK_JOINED ? "joined" : state==B64_NET_LINK_CONNECTING ?
            "connecting" : "none",(unsigned)u.client_id);
 if(u.client_up)link_message();
}
/* A (re)started client, or one heard for the first time: it joins again
 * (a new slot, or its old one by the token) and gets the link state first. */
static void client_hello(void)
{
 u.client_up=1; u.out_have=0; u.up_seq=0; u.q_head=u.q_count=0;
 u.link=u.have_server ? B64_NET_LINK_CONNECTING : B64_NET_LINK_NONE; u.last_hello=0;
 host_dl_reset();
 link_message();
}
/* The custom-map download's messages (plat/host/net.h). */
void host_net_to_client(const uint8_t *msg, uint32_t bytes)
{
 uint8_t m[2u+B64_NET_MSG_MAX];
 if(!bytes || bytes>B64_NET_MSG_MAX)return;
 put16(m,bytes); memcpy(m+2,msg,bytes);
 queue_message(m,2u+bytes);
}
void host_net_to_server(const uint8_t *msg, uint32_t bytes)
{
 uint8_t d[2u+B64_NET_MSG_MAX];
 if(u.link!=B64_NET_LINK_JOINED || !bytes || bytes>B64_NET_MSG_MAX)return;
 put16(d,bytes); memcpy(d+2,msg,bytes);
 udp_send(T_DATA,d,2u+bytes);
}
/* LIST_REQ: any server left (BYE when joined), the search started. */
static void list_request(void)
{
 if(u.link==B64_NET_LINK_JOINED)udp_send(T_BYE,NULL,0);
 u.have_server=0; u.token=0; u.q_head=u.q_count=0;
 set_link(B64_NET_LINK_NONE);
 host_dl_reset();   /* the server left: its map's download too */
 u.browsing=!host_browse_start(u.first);
 if(!u.browsing) { uint8_t m[4]; put16(m,2); m[2]=B64_NET_MSG_LIST_END; m[3]=0; queue_message(m,sizeof(m)); }
}
/* The search done: one LIST_ENTRY per entry (include/b64/net.h), LIST_END. */
static void list_send(void)
{
 uint32_t count,i; const b64_net_server_t *e=host_browse_result(&count);
 for(i=0;i<count;++i,++e) {
  uint8_t m[2u+1u+B64_NET_LIST_ENTRY_FIXED+B64_NET_STATUS_NAME_MAX+B64_NET_STATUS_MAP_MAX];
  uint32_t nl=(uint32_t)strlen(e->name),ml=(uint32_t)strlen(e->map),k=1u+B64_NET_LIST_ENTRY_FIXED+nl+ml;
  put16(m,k); m[2]=B64_NET_MSG_LIST_ENTRY; m[3]=(uint8_t)i; m[4]=e->state; put16(m+5,e->ping_ms); put32(m+7,e->ip);
  put16(m+11,e->port); m[13]=e->players; m[14]=e->bots; m[15]=e->slots; m[16]=e->flags; m[17]=(uint8_t)nl; m[18]=(uint8_t)ml;
  memcpy(m+19,e->name,nl); memcpy(m+19+nl,e->map,ml);
  queue_message(m,2u+k);
 }
 { uint8_t m[4]; put16(m,2); m[2]=B64_NET_MSG_LIST_END; m[3]=(uint8_t)count; queue_message(m,sizeof(m)); }
}
/* CONNECT: index u8, IPv4 BE32, port BE16: a new session with that server. */
static void connect_to(const uint8_t *m)
{
 memset(&u.server,0,sizeof(u.server));
 u.server.sin_family=AF_INET; u.server.sin_addr.s_addr=htonl(be32(m+2)); u.server.sin_port=htons((uint16_t)be16(m+6));
 u.have_server=1; u.token=0; u.client_id=0; u.ack=0; u.last_hello=0;
 log_printf("net: udp connect %lu.%lu.%lu.%lu:%lu (entry %u)\n",(unsigned long)(be32(m+2)>>24),(unsigned long)(be32(m+2)>>16&255u),
            (unsigned long)(be32(m+2)>>8&255u),(unsigned long)(be32(m+2)&255u),(unsigned long)be16(m+6),m[1]);
 set_link(B64_NET_LINK_CONNECTING);
}
static void frame_up(const uint8_t *f, uint32_t bytes)
{
 uint32_t at, payload=0, k; uint8_t d[2u+B64_NET_MSG_MAX];
 if(bytes<B64_NET_FRAME_HEADER+B64_NET_FRAME_CRC || f[0]!=B64_NET_FRAME_VERSION ||
    be32(f+bytes-B64_NET_FRAME_CRC)!=b64_crc32(0,f,bytes-B64_NET_FRAME_CRC)) { ++u.bad_up; return; }
 bytes-=B64_NET_FRAME_CRC;
 if(f[1]==B64_NET_FRAME_HELLO) { ++u.up_hello; client_hello(); return; }
 if(f[1]!=B64_NET_FRAME_DATA || B64_NET_FRAME_HEADER+be16(f+6)!=bytes) { ++u.bad_up; return; }
 if(!u.client_up)client_hello();
 ++u.up_frames;
 u.up_seq=(uint16_t)be16(f+2);
 if(u.out_have && u.out_taken && be16(f+4)==u.out_seq) {
  uint32_t ms_us=(uint32_t)(now_us()-u.out_at);
  u.usb_rtt_sum+=ms_us; ++u.usb_rtt_n; if(ms_us>u.usb_rtt_max)u.usb_rtt_max=ms_us;
  u.out_have=0;
 }
 for(at=B64_NET_FRAME_HEADER;at+2u<=bytes;at+=2u+k) {
  k=be16(f+at);
  if(!k || at+2u+k>bytes)break;
  ++u.msgs_up;
  /* the browser's messages are the bridge's own */
  if(f[at+2]==B64_NET_MSG_LIST_REQ) { if(payload)udp_send(T_DATA,d,payload); payload=0; list_request(); continue; }
  if(f[at+2]==B64_NET_MSG_CONNECT) { if(k>=8u)connect_to(f+at+2); continue; }
  if(u.link!=B64_NET_LINK_JOINED) { ++u.dropped_unjoined; continue; }
  if(payload+2u+k>sizeof(d)) { udp_send(T_DATA,d,payload); payload=0; }
  memcpy(d+payload,f+at,2u+k); payload+=2u+k;
 }
 if(payload)udp_send(T_DATA,d,payload);
}
static void udp_receive(void)
{
 uint8_t d[65536]; ssize_t got; uint32_t seq, ack, at, k; struct sockaddr_in from; socklen_t fl;
 for(;;) {
  uint64_t now;
  fl=sizeof(from);
  got=recvfrom(n.fd,d,sizeof(d),0,(struct sockaddr *)&from,&fl);
  if(got<0) {
   if(errno==EAGAIN || errno==EWOULDBLOCK || errno==ECONNREFUSED || errno==EINTR)return;
   sys_error("net: udp receive: %s",strerror(errno));
  }
  if((uint32_t)got<UDP_HEADER || d[0]!=B64_NET_VERSION)continue;
  /* only the server of this session (a server left for the browser may still send) */
  if(!u.have_server || from.sin_addr.s_addr!=u.server.sin_addr.s_addr || from.sin_port!=u.server.sin_port)continue;
  now=now_us(); seq=be32(d+4); ack=be32(d+8);
  ++u.udp_in; u.last_from=now;
  if(u.ack && seq>u.ack+1u)u.seq_gaps+=seq-u.ack-1u;
  if(seq>u.ack)u.ack=seq;
  if(ack && u.sent_seq[ack&255u]==ack) {
   uint32_t us=(uint32_t)(now-u.sent_at[ack&255u]);
   u.udp_rtt_sum+=us; ++u.udp_rtt_n; if(us>u.udp_rtt_max)u.udp_rtt_max=us;
   u.sent_seq[ack&255u]=0;
  }
  if(d[1]==T_WELCOME && (uint32_t)got>=UDP_HEADER+10u) {
   u.token=be32(d+UDP_HEADER); u.client_id=(uint16_t)be16(d+2);
   log_printf("net: udp welcome client=%u server_tick=%lu\n",(unsigned)u.client_id,(unsigned long)be32(d+UDP_HEADER+4u));
   set_link(B64_NET_LINK_JOINED);
  } else if(d[1]==T_BYE) {
   log_printf("net: udp server refused or ended the session\n");
   u.token=0;
   set_link(B64_NET_LINK_CONNECTING);
  } else if(d[1]==T_DATA && u.link==B64_NET_LINK_CONNECTING) {
   /* The server is heard again while we rejoin (a cut link restored):
    * the next HELLO goes now, not up to a second later. */
   if(u.client_up && now-u.last_hello>HELLO_AGAIN_US)u.last_hello=0;
  } else if(d[1]==T_DATA && u.link==B64_NET_LINK_JOINED) {
   for(at=UDP_HEADER;at+2u<=(uint32_t)got;at+=2u+k) {
    k=be16(d+at);
    if(!k || at+2u+k>(uint32_t)got)break;
    if(k>B64_NET_MSG_MAX) { ++u.dropped_size; continue; }
    /* a custom map's chunks are this bridge's, its MAPINFO starts the download */
    if(d[at+2u]==B64_QW_MAPCHUNK) { (void)host_dl_chunk(d+at+2u,k); continue; }
    if(d[at+2u]==B64_QW_MAPINFO)host_dl_mapinfo(d+at+2u,k);
    queue_message(d+at,2u+k); ++u.msgs_down;
   }
  }
 }
}
static void udp_timers(void)
{
 uint64_t now=now_us(); uint8_t t[4];
 if(!u.client_up)return;
 if(u.link==B64_NET_LINK_JOINED && now-u.last_from>SERVER_SILENT_US) {
  log_printf("net: udp server silent: reconnecting\n");
  ++u.reconnects;
  set_link(B64_NET_LINK_CONNECTING);
 }
 if(u.link==B64_NET_LINK_CONNECTING && now-u.last_hello>HELLO_EVERY_US) {
  u.last_hello=u.last_from=now;
  put32(t,u.token); udp_send(T_HELLO,t,4);
 } else if(u.link==B64_NET_LINK_JOINED && now-u.last_to>KEEPALIVE_EVERY_US) udp_send(T_DATA,NULL,0);
}
static void udp_down(void)
{
 if(u.out_have && u.out_taken && now_us()-u.out_at>RESEND_AFTER_US) { u.out_taken=0; ++u.down_resent; }
 if(!u.out_have && u.client_up && u.q_count) {
  uint32_t len=0;
  while(u.q_count && B64_NET_FRAME_HEADER+len+u.q_len[u.q_head]+B64_NET_FRAME_CRC<=B64_NET_FRAME_MAX) {
   memcpy(u.out+B64_NET_FRAME_HEADER+len,u.q[u.q_head],u.q_len[u.q_head]);
   len+=u.q_len[u.q_head]; u.q_head=(u.q_head+1u)%QUEUE_MAX; --u.q_count;
  }
  u.out_seq=++u.down_seq;
  u.out[0]=B64_NET_FRAME_VERSION; u.out[1]=B64_NET_FRAME_DATA; put16(u.out+2,u.out_seq); put16(u.out+4,u.up_seq); put16(u.out+6,len);
  u.out_len=B64_NET_FRAME_HEADER+len;
  put32(u.out+u.out_len,b64_crc32(0,u.out,u.out_len)); u.out_len+=B64_NET_FRAME_CRC;
  u.out_have=1; u.out_taken=0;
 }
 if(u.out_have && !u.out_taken && n.poll && !n.rx_ready) {
  memcpy(n.rx,u.out,u.out_len); n.rx_len=u.out_len; n.rx_ready=1; n.poll=0;
  u.out_taken=1; u.out_at=now_us(); ++u.down_frames;
 }
}
static void udp_close(void)
{
 if(n.fd<0 || !n.udp)return;
 host_dl_reset();
 if(u.link==B64_NET_LINK_JOINED)udp_send(T_BYE,NULL,0);
 log_printf("net: udp summary up_frames=%lu up_hello=%lu down_frames=%lu down_resent=%lu msgs_up=%lu msgs_down=%lu "
            "msgs_dropped_unjoined=%lu msgs_dropped_queue=%lu msgs_dropped_size=%lu udp_out=%lu udp_in=%lu server_seq_gaps=%lu bad_up=%lu "
            "reconnects=%lu usb_rtt_us_avg=%lu usb_rtt_us_max=%lu udp_rtt_us_avg=%lu udp_rtt_us_max=%lu\n",
  (unsigned long)u.up_frames,(unsigned long)u.up_hello,(unsigned long)u.down_frames,(unsigned long)u.down_resent,
  (unsigned long)u.msgs_up,(unsigned long)u.msgs_down,(unsigned long)u.dropped_unjoined,(unsigned long)u.dropped_queue,
  (unsigned long)u.dropped_size,
  (unsigned long)u.udp_out,(unsigned long)u.udp_in,(unsigned long)u.seq_gaps,(unsigned long)u.bad_up,
  (unsigned long)u.reconnects,(unsigned long)(u.usb_rtt_n ? u.usb_rtt_sum/u.usb_rtt_n : 0),(unsigned long)u.usb_rtt_max,
  (unsigned long)(u.udp_rtt_n ? u.udp_rtt_sum/u.udp_rtt_n : 0),(unsigned long)u.udp_rtt_max);
 log_flush();
 close(n.fd); n.fd=-1;
}
static int udp_open(const char *where)
{
 char host[256]; const char *colon=strrchr(where,':'); struct addrinfo hint, *res=NULL; long port; char *end;
 static int registered;
 memset(&u,0,sizeof(u));   /* a session after a closed one starts afresh */
 if(*where) {
  if(!colon || (size_t)(colon-where)>=sizeof(host) || strlen(where)>=sizeof(u.first))sys_error("net: B64_NET_UDP=%s: HOST:PORT",where);
  port=strtol(colon+1,&end,10);
  if(*end || port<1 || port>65535)sys_error("net: B64_NET_UDP=%s: port",where);
  memcpy(host,where,(size_t)(colon-where)); host[colon-where]=0;
  memset(&hint,0,sizeof(hint)); hint.ai_family=AF_INET; hint.ai_socktype=SOCK_DGRAM;
  if(getaddrinfo(*host ? host : "127.0.0.1",NULL,&hint,&res) || !res)sys_error("net: B64_NET_UDP=%s: unknown host",where);
  memcpy(&u.server,res->ai_addr,sizeof(u.server)); u.server.sin_port=htons((uint16_t)port);
  freeaddrinfo(res);
  u.have_server=1; strcpy(u.first,where);
 }
 n.fd=socket(AF_INET,SOCK_DGRAM,0);
 if(n.fd<0) { log_printf("net: udp socket: %s\n",strerror(errno)); return -1; }
 fcntl(n.fd,F_SETFL,O_NONBLOCK);
 n.udp=1;
 /* The downstream numbering starts anywhere (bridge.py): a frame of an
  * earlier session never carries the seq a new one is given. */
 u.down_seq=(uint16_t)(now_us()^(uint64_t)getpid()*40503u);
 if(!registered && atexit(udp_close))sys_error("net: exit registration");
 registered=1;
 log_printf("net: udp server %s\n",*where ? where : "none (server browser)");
 return 0;
}

/* ---- the transport ---- */
/* B64_NET_SOCKET: as the SC64, the link is there before any bridge is: a
 * bridge not yet listening is tried again every 500 ms, and frames wait
 * (sys_net_tx_ready 0) until it is (net.md 7.2, start orders). */
static struct sockaddr_un sock_at;
static uint64_t sock_tried;
static int sock_connect(void)
{
 int fd;
 if(sock_tried && now_us()-sock_tried<500000u)return -1;
 sock_tried=now_us();
 fd=socket(AF_UNIX,SOCK_STREAM,0);
 if(fd<0)return -1;
 if(connect(fd,(const struct sockaddr *)&sock_at,sizeof(sock_at))) { close(fd); return -1; }
 fcntl(fd,F_SETFL,O_NONBLOCK);
 log_printf("net: host socket %s connected\n",sock_at.sun_path);
 n.fd=fd;
 return 0;
}
int sys_net_open(uint8_t *rx, b64_net_stats_t *stats)
{
 const char *path=getenv("B64_NET_SOCKET"), *udp=getenv("B64_NET_UDP");
 n.poll=n.rx_ready=n.udp=0; n.rx_len=n.have=0;
 n.rx=rx; n.st=stats;
 /* B64_NET_UDP empty (the PC's browser) or B64_NET_BROWSE: no server yet */
 if(udp && (*udp || !path || !*path))return udp_open(udp);
 if(getenv("B64_NET_BROWSE"))return udp_open("");
 if(!path || !*path || strlen(path)>=sizeof(sock_at.sun_path))return -1;
 memset(&sock_at,0,sizeof(sock_at)); sock_at.sun_family=AF_UNIX; strcpy(sock_at.sun_path,path);
 n.fd=-1; sock_tried=0;
 if(sock_connect())log_printf("net: host socket %s: no bridge yet, trying every 500 ms\n",path);
 return 0;
}
void sys_net_step(void)
{
 ssize_t got; uint32_t len;
 if(n.fd<0) { if(!n.udp && sock_at.sun_path[0])(void)sock_connect(); return; }
 if(n.udp) {
  udp_receive(); udp_timers();
  if(u.client_up)host_dl_step();
  if(u.browsing && !host_browse_step()) { u.browsing=0; list_send(); }
  udp_down();
  return;
 }
 if(n.have<sizeof(n.in)) {
  got=recv(n.fd,n.in+n.have,sizeof(n.in)-n.have,0);
  if(got>0)n.have+=(uint32_t)got;
  else if(got==0 || (errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR))sys_error("net: bridge socket closed");
 }
 /* The SC64's MEMORY_WRITE (docs/formats/n64-custom.md 4): the bridge
  * writes the custom-map slot; answered CMP 'M' when all of it is in. */
 for(;;) {
  if(n.m_on) {
   static const uint8_t ok[8]={'C','M','P','M',0,0,0,0},err[8]={'E','R','R','M',0,0,0,0};
   uint32_t k=n.have<n.m_left ? n.have : n.m_left,done=0; const uint8_t *a;
   if(k && host_slot_write(n.m_at,n.in,k))n.m_bad=1;
   n.m_at+=k; n.m_left-=k; n.have-=k; memmove(n.in,n.in+k,n.have);
   if(n.m_left) {   /* all of n.in taken: read on while the socket has more */
    got=recv(n.fd,n.in,sizeof(n.in),0);
    if(got>0) { n.have=(uint32_t)got; continue; }
    if(got==0 || (errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR))sys_error("net: bridge socket closed");
    return;
   }
   n.m_on=0; a=n.m_bad ? err : ok;
   while(done<8u) {
    ssize_t put=send(n.fd,a+done,8u-done,MSG_NOSIGNAL);
    if(put>0)done+=(uint32_t)put;
    else if(put<0 && errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR)sys_error("net: bridge socket write");
   }
   log_printf("net: slot write %s\n",n.m_bad ? "refused" : "done");
  }
  if(n.have<CMD_HEADER || memcmp(n.in,"CMDM",4))break;
  n.m_at=be32(n.in+4); n.m_left=be32(n.in+8); n.m_on=1; n.m_bad=0;
  n.have-=CMD_HEADER; memmove(n.in,n.in+CMD_HEADER,n.have);
 }
 if(!n.poll || n.rx_ready || n.have<CMD_HEADER)return;
 if(memcmp(n.in,"CMDU",4) || (len=be32(n.in+8))>8192u)sys_error("net: bridge stream out of step");
 if(n.have<CMD_HEADER+len)return;
 n.poll=0;
 if(be32(n.in+4)!=B64_NET_USB_TYPE || len>B64_NET_FRAME_MAX) ++n.st->bad_in;
 else { memcpy(n.rx,n.in+CMD_HEADER,len); n.rx_len=len; n.rx_ready=1; }
 n.have-=CMD_HEADER+len;
 memmove(n.in,n.in+CMD_HEADER+len,n.have);
}
void sys_net_poll(void) { n.poll=n.fd>=0; }
int sys_net_tx_ready(void) { return n.fd>=0; }
void sys_net_tx(const uint8_t *frame, uint32_t bytes)
{
 uint8_t h[12]={'P','K','T','U',0,0,0,0,(uint8_t)B64_NET_USB_TYPE,(uint8_t)(bytes>>16),(uint8_t)(bytes>>8),(uint8_t)bytes};
 const uint8_t *parts[2]={h,frame}; uint32_t sizes[2]={sizeof(h),bytes},k,done;
 if(n.udp) { frame_up(frame,bytes); return; }
 h[4]=(uint8_t)((bytes+4u)>>24); h[5]=(uint8_t)((bytes+4u)>>16); h[6]=(uint8_t)((bytes+4u)>>8); h[7]=(uint8_t)(bytes+4u);
 for(k=0;k<2;++k)for(done=0;done<sizes[k];) {
  ssize_t put=send(n.fd,parts[k]+done,sizes[k]-done,MSG_NOSIGNAL);
  if(put>0)done+=(uint32_t)put;
  else if(put<0 && errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR)sys_error("net: bridge socket write");
 }
}
uint32_t sys_net_rx(void) { return n.rx_ready ? n.rx_len : 0; }
void sys_net_rx_done(void) { n.rx_ready=0; }
int sys_net_rx_again(void) { return 0; }
void sys_net_close(void)
{
 if(n.udp) { udp_close(); return; }
 if(n.fd>=0)close(n.fd);
 n.fd=-1; sock_at.sun_path[0]=0;
}
/* The host logs its stats itself. */
void sys_net_status(const uint32_t *words, uint32_t count) { (void)words; (void)count; }
/* A cart's slot behind the ROM file (B64_SLOT_BYTES: a smaller one). */
uint32_t sys_net_slot(uint32_t *bytes)
{
 const char *e=getenv("B64_SLOT_BYTES"); uint32_t mem,at=sys_slot(&mem);
 *bytes=0;
 if(!at)return 0;
 if(e && *e)*bytes=(uint32_t)strtoul(e,NULL,0);
 else if(at<B64_SLOT_END)*bytes=B64_SLOT_END-at;
 if(*bytes>mem)*bytes=mem;
 return *bytes ? at : 0u;
}
