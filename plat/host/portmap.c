/* SPDX-License-Identifier: MIT */
/* A public server's UDP port mapped on the gateway (docs/specs/net-master.md
 * 2): a child process, so that the server's loop never waits on the
 * network, tries in turn
 *   UPnP-IGD   SSDP M-SEARCH (239.255.255.250:1900, or B64_UPNP_SSDP=IP:PORT)
 *              for an InternetGatewayDevice, its description's
 *              WANIPConnection (or WANPPPConnection) control URL, SOAP
 *              AddPortMapping (lease 3600 s, 0 when the gateway takes only
 *              permanent ones), GetExternalIPAddress for the log;
 *   NAT-PMP    (RFC 6886) to the default gateway (/proc/net/route, or
 *              B64_PORTMAP_GATEWAY=IP[:PORT]) port 5351: external address,
 *              then a UDP mapping for 7200 s;
 *   PCP        (RFC 6887) MAP to the same gateway, 7200 s;
 * and logs the outcome (`portmap:` lines). A failure is logged, never
 * fatal. The child renews the mapping at half its lifetime and removes it
 * when the server stops it (SIGTERM) or exits (PR_SET_PDEATHSIG). */
#define _DEFAULT_SOURCE 1
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "engine/core/log.h"
#include "plat/host/host.h"
#define LIFETIME_S 7200u
#define UPNP_LEASE_S 3600u
static pid_t child=-1;
static volatile sig_atomic_t quit;
static void say(const char *fmt, ...)
{
 va_list a;
 fputs("portmap: ",stdout);
 va_start(a,fmt); vprintf(fmt,a); va_end(a);
 fputc('\n',stdout); fflush(stdout);
}
static void on_term(int s) { (void)s; quit=1; }
static uint32_t ip_of(const char *s) { struct in_addr a; return inet_aton(s,&a) ? ntohl(a.s_addr) : 0u; }
static void ip_text(uint32_t ip, char *out) { snprintf(out,16,"%u.%u.%u.%u",ip>>24,ip>>16&255u,ip>>8&255u,ip&255u); }
static struct sockaddr_in sin_of(uint32_t ip, unsigned port)
{
 struct sockaddr_in a; memset(&a,0,sizeof(a)); a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(ip); a.sin_port=htons((uint16_t)port);
 return a;
}
/* This host's address towards ip (the route's source address). */
static uint32_t local_to(uint32_t ip)
{
 struct sockaddr_in a=sin_of(ip,9),me; socklen_t l=sizeof(me); int fd=socket(AF_INET,SOCK_DGRAM,0); uint32_t r=0;
 if(fd<0)return 0;
 if(!connect(fd,(const struct sockaddr *)&a,sizeof(a)) && !getsockname(fd,(struct sockaddr *)&me,&l))r=ntohl(me.sin_addr.s_addr);
 close(fd);
 return r;
}
/* One datagram to ip:port, the answer within ms: its length, or -1. */
static int ask(uint32_t ip, unsigned port, const void *q, size_t qn, uint8_t *r, size_t rn, int ms)
{
 struct sockaddr_in a=sin_of(ip,port); struct pollfd p; int fd=socket(AF_INET,SOCK_DGRAM,0),got=-1;
 if(fd<0)return -1;
 if(connect(fd,(const struct sockaddr *)&a,sizeof(a))==0 && send(fd,q,qn,0)==(ssize_t)qn) {
  p.fd=fd; p.events=POLLIN; p.revents=0;
  if(poll(&p,1,ms)==1)got=(int)recv(fd,r,rn,0);
 }
 close(fd);
 return got;
}

/* ---- UPnP-IGD ---- */
static struct { char host[64]; unsigned port; char control[256], service[128]; uint32_t local; int lease; } igd;
/* An HTTP/1.0-style exchange with the gateway (Connection: close): the
 * whole answer into out; its status code, or -1. */
static int http(const char *head, const char *body, char *out, size_t cap)
{
 struct sockaddr_in a=sin_of(ip_of(igd.host),igd.port),me; socklen_t ml=sizeof(me);
 struct timeval tv={3,0}; int fd=socket(AF_INET,SOCK_STREAM,0),code=-1; size_t n=0; ssize_t got;
 if(fd<0)return -1;
 setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv)); setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof(tv));
 if(!connect(fd,(const struct sockaddr *)&a,sizeof(a))) {
  if(!getsockname(fd,(struct sockaddr *)&me,&ml))igd.local=ntohl(me.sin_addr.s_addr);
  if(send(fd,head,strlen(head),MSG_NOSIGNAL)>=0 && (!body || send(fd,body,strlen(body),MSG_NOSIGNAL)>=0)) {
   while(n+1<cap && (got=recv(fd,out+n,cap-1-n,0))>0)n+=(size_t)got;
   out[n]=0;
   if(!strncmp(out,"HTTP/",5) && strchr(out,' '))code=atoi(strchr(out,' ')+1);
  }
 }
 close(fd);
 return code;
}
/* "http://host[:port]/path" into igd.host, igd.port and path. */
static int url_split(const char *u, char *path, size_t cap)
{
 const char *h=u,*s,*c; size_t hl;
 if(!strncasecmp(h,"http://",7))h+=7; else return -1;
 s=strchr(h,'/'); if(!s)s=h+strlen(h);
 c=memchr(h,':',(size_t)(s-h));
 hl=(size_t)((c ? c : s)-h);
 if(!hl || hl>=sizeof(igd.host))return -1;
 memcpy(igd.host,h,hl); igd.host[hl]=0;
 igd.port=c ? (unsigned)atoi(c+1) : 80u;
 snprintf(path,cap,"%s",*s ? s : "/");
 return ip_of(igd.host) ? 0 : -1;
}
/* The text of <tag>...</tag> at or after p. */
static int tag(const char *p, const char *name, char *out, size_t cap, const char **after)
{
 char open[64]; const char *b,*e; size_t n;
 snprintf(open,sizeof(open),"<%s>",name);
 if(!(b=strstr(p,open)))return -1;
 b+=strlen(open);
 if(!(e=strstr(b,"</")))return -1;
 n=(size_t)(e-b); if(n>=cap)n=cap-1;
 memcpy(out,b,n); out[n]=0;
 while(n && (out[n-1]==' ' || out[n-1]=='\r' || out[n-1]=='\n'))out[--n]=0;
 if(after)*after=e;
 return 0;
}
static int soap(const char *action, const char *args, char *out, size_t cap)
{
 char body[1024],head[768];
 snprintf(body,sizeof(body),"<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
          "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:%s xmlns:u=\"%s\">%s</u:%s></s:Body>"
          "</s:Envelope>",action,igd.service,args,action);
 snprintf(head,sizeof(head),"POST %s HTTP/1.1\r\nHost: %s:%u\r\nContent-Type: text/xml; charset=\"utf-8\"\r\n"
          "SOAPAction: \"%s#%s\"\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",igd.control,igd.host,igd.port,
          igd.service,action,(unsigned)strlen(body));
 return http(head,body,out,cap);
}
static int upnp_add(unsigned port)
{
 char args[512],local[16],out[4096]; int code;
 ip_text(igd.local,local);
 snprintf(args,sizeof(args),"<NewRemoteHost></NewRemoteHost><NewExternalPort>%u</NewExternalPort><NewProtocol>UDP</NewProtocol>"
          "<NewInternalPort>%u</NewInternalPort><NewInternalClient>%s</NewInternalClient><NewEnabled>1</NewEnabled>"
          "<NewPortMappingDescription>build64</NewPortMappingDescription><NewLeaseDuration>%d</NewLeaseDuration>",
          port,port,local,igd.lease);
 code=soap("AddPortMapping",args,out,sizeof(out));
 if(code!=200 && igd.lease && strstr(out,"725")) {   /* OnlyPermanentLeasesSupported */
  igd.lease=0;
  return upnp_add(port);
 }
 if(code!=200) {
  char err[64]="";
  (void)tag(out,"errorDescription",err,sizeof(err),NULL);
  say("upnp AddPortMapping: HTTP %d %s",code,err);
 }
 return code==200 ? 0 : -1;
}
static int upnp(unsigned port)
{
 const char *ssdp=getenv("B64_UPNP_SSDP"); char host[64]="239.255.255.250",msg[512],path[256],buf[16384],*loc,*p;
 unsigned sport=1900; uint8_t r[2048]; struct sockaddr_in a; struct pollfd pf; int fd,got=-1,k; unsigned char ttl=2;
 uint64_t until; struct timespec t;
 if(ssdp) { const char *c=strrchr(ssdp,':'); size_t n=c ? (size_t)(c-ssdp) : strlen(ssdp);
  if(n<sizeof(host)) { memcpy(host,ssdp,n); host[n]=0; } if(c)sport=(unsigned)atoi(c+1); }
 fd=socket(AF_INET,SOCK_DGRAM,0);
 if(fd<0)return -1;
 setsockopt(fd,IPPROTO_IP,IP_MULTICAST_TTL,&ttl,sizeof(ttl));
 a=sin_of(ip_of(host),sport);
 for(k=1;k<=2;++k) {
  snprintf(msg,sizeof(msg),"M-SEARCH * HTTP/1.1\r\nHOST: %s:%u\r\nMAN: \"ssdp:discover\"\r\nMX: 1\r\n"
           "ST: urn:schemas-upnp-org:device:InternetGatewayDevice:%d\r\n\r\n",host,sport,k);
  (void)sendto(fd,msg,strlen(msg),0,(const struct sockaddr *)&a,sizeof(a));
 }
 clock_gettime(CLOCK_MONOTONIC,&t); until=(uint64_t)t.tv_sec*1000u+(uint64_t)t.tv_nsec/1000000u+1500u;
 for(;;) {
  uint64_t now; clock_gettime(CLOCK_MONOTONIC,&t); now=(uint64_t)t.tv_sec*1000u+(uint64_t)t.tv_nsec/1000000u;
  if(now>=until)break;
  pf.fd=fd; pf.events=POLLIN; pf.revents=0;
  if(poll(&pf,1,(int)(until-now))!=1)break;
  got=(int)recv(fd,r,sizeof(r)-1,0);
  if(got<=0)continue;
  r[got]=0;
  for(loc=(char *)r;(loc=strchr(loc,'\n'))!=NULL;)if(!strncasecmp(++loc,"location:",9))break;
  if(loc)break;
  got=-1;
 }
 close(fd);
 if(got<=0 || !loc) { say("upnp: no gateway answered"); return -1; }
 loc+=9; while(*loc==' ')++loc;
 for(p=loc;*p && *p!='\r' && *p!='\n';++p) { } *p=0;
 if(url_split(loc,path,sizeof(path))) { say("upnp: description URL %s not usable",loc); return -1; }
 snprintf(msg,sizeof(msg),"GET %s HTTP/1.1\r\nHost: %s:%u\r\nConnection: close\r\n\r\n",path,igd.host,igd.port);
 if(http(msg,NULL,buf,sizeof(buf))!=200) { say("upnp: description %s not read",loc); return -1; }
 /* the WAN connection service and its control URL */
 igd.service[0]=0;
 for(p=buf;!igd.service[0] && (p=strstr(p,"<serviceType>"))!=NULL;++p) {
  char type[128]; const char *after;
  if(tag(p,"serviceType",type,sizeof(type),&after))break;
  if((strstr(type,"WANIPConnection:") || strstr(type,"WANPPPConnection:")) &&
     !tag(after,"controlURL",igd.control,sizeof(igd.control),NULL))snprintf(igd.service,sizeof(igd.service),"%s",type);
 }
 if(!igd.service[0]) { say("upnp: %s has no WAN connection service",loc); return -1; }
 if(!strncasecmp(igd.control,"http://",7)) { char cp[256]; if(url_split(igd.control,cp,sizeof(cp)))return -1; snprintf(igd.control,sizeof(igd.control),"%s",cp); }
 igd.lease=UPNP_LEASE_S;
 if(upnp_add(port))return -1;
 {
  char out[4096],ext[32]="?",local[16];
  if(soap("GetExternalIPAddress","",out,sizeof(out))==200)(void)tag(out,"NewExternalIPAddress",ext,sizeof(ext),NULL);
  ip_text(igd.local,local);
  say("upnp mapped UDP %u -> %s:%u (gateway %s:%u, %s, lease %d s)",port,local,port,igd.host,igd.port,ext,igd.lease);
 }
 return 0;
}
static void upnp_delete(unsigned port)
{
 char args[256],out[2048];
 snprintf(args,sizeof(args),"<NewRemoteHost></NewRemoteHost><NewExternalPort>%u</NewExternalPort><NewProtocol>UDP</NewProtocol>",port);
 say("upnp DeletePortMapping UDP %u: HTTP %d",port,soap("DeletePortMapping",args,out,sizeof(out)));
}

/* ---- NAT-PMP and PCP ---- */
static uint32_t gateway(unsigned *port)
{
 const char *e=getenv("B64_PORTMAP_GATEWAY"); FILE *f; char line[256]; uint32_t gw=0;
 *port=5351u;
 if(e) {
  char h[32]; const char *c=strrchr(e,':'); size_t n=c ? (size_t)(c-e) : strlen(e);
  if(n>=sizeof(h))return 0;
  memcpy(h,e,n); h[n]=0;
  if(c)*port=(unsigned)atoi(c+1);
  return ip_of(h);
 }
 if(!(f=fopen("/proc/net/route","r")))return 0;
 while(fgets(line,sizeof(line),f)) {
  char ifn[32]; unsigned long dst,g; unsigned flags;
  if(sscanf(line,"%31s %lx %lx %x",ifn,&dst,&g,&flags)==4 && !dst && (flags&2u) && g) {
   gw=ntohl((uint32_t)g);   /* the file holds it in network order, printed as a host word */
   break;
  }
 }
 fclose(f);
 return gw;
}
/* NAT-PMP / PCP answers: up to 4 tries, 250 ms doubling (RFC 6886 3.1, shortened). */
static int ask_tries(uint32_t gw, unsigned port, const void *q, size_t qn, uint8_t *r, size_t rn)
{
 int k,got,ms=250;
 for(k=0;k<4 && !quit;++k,ms*=2)if((got=ask(gw,port,q,qn,r,rn,ms))>0)return got;
 return -1;
}
static int natpmp(uint32_t gw, unsigned gport, unsigned port, uint32_t life)
{
 uint8_t q[12]={0,1,0,0},r[16],e[2]={0,0}; char ext[16]="?",gwt[16]; int got;
 ip_text(gw,gwt);
 if(life && ask_tries(gw,gport,e,2,r,sizeof(r))>=12 && r[1]==128 && !r[2] && !r[3])
  ip_text((uint32_t)r[8]<<24 | (uint32_t)r[9]<<16 | (uint32_t)r[10]<<8 | r[11],ext);
 q[4]=(uint8_t)(port>>8); q[5]=(uint8_t)port; q[6]=(uint8_t)(life ? port>>8 : 0); q[7]=(uint8_t)(life ? port : 0);
 q[8]=(uint8_t)(life>>24); q[9]=(uint8_t)(life>>16); q[10]=(uint8_t)(life>>8); q[11]=(uint8_t)life;
 got=ask_tries(gw,gport,q,sizeof(q),r,sizeof(r));
 if(got<16 || r[0]!=0 || r[1]!=129) { if(life)say("nat-pmp: gateway %s:%u did not answer",gwt,gport); return -1; }
 if(r[2] || r[3]) { say("nat-pmp: gateway %s refused (result %u)",gwt,(unsigned)(r[2]<<8 | r[3])); return -1; }
 if(life)say("nat-pmp mapped UDP %u -> external %s:%u (gateway %s, %u s)",port,ext,(unsigned)(r[10]<<8 | r[11]),gwt,
            (unsigned)((uint32_t)r[12]<<24 | (uint32_t)r[13]<<16 | (uint32_t)r[14]<<8 | r[15]));
 else say("nat-pmp removed UDP %u",port);
 return 0;
}
static uint8_t pcp_nonce[12];
static int pcp(uint32_t gw, unsigned gport, unsigned port, uint32_t life)
{
 uint8_t q[60],r[1100]; uint32_t me=local_to(gw); char gwt[16],ext[16]; int got;
 ip_text(gw,gwt);
 memset(q,0,sizeof(q));
 q[0]=2; q[1]=1;   /* version 2, MAP request */
 q[4]=(uint8_t)(life>>24); q[5]=(uint8_t)(life>>16); q[6]=(uint8_t)(life>>8); q[7]=(uint8_t)life;
 q[18]=0xff; q[19]=0xff; q[20]=(uint8_t)(me>>24); q[21]=(uint8_t)(me>>16); q[22]=(uint8_t)(me>>8); q[23]=(uint8_t)me;
 memcpy(q+24,pcp_nonce,12);
 q[36]=17;   /* UDP */
 q[40]=(uint8_t)(port>>8); q[41]=(uint8_t)port; q[42]=(uint8_t)(port>>8); q[43]=(uint8_t)port;
 q[54]=0xff; q[55]=0xff;   /* suggested external address ::ffff:0.0.0.0 */
 got=ask_tries(gw,gport,q,sizeof(q),r,sizeof(r));
 if(got<60 || r[0]!=2 || r[1]!=0x81) { if(life)say("pcp: gateway %s:%u did not answer",gwt,gport); return -1; }
 if(r[3]) { say("pcp: gateway %s refused (result %u)",gwt,r[3]); return -1; }
 ip_text((uint32_t)r[56]<<24 | (uint32_t)r[57]<<16 | (uint32_t)r[58]<<8 | r[59],ext);
 if(life)say("pcp mapped UDP %u -> external %s:%u (gateway %s, %u s)",port,ext,(unsigned)(r[42]<<8 | r[43]),gwt,
            (unsigned)((uint32_t)r[4]<<24 | (uint32_t)r[5]<<16 | (uint32_t)r[6]<<8 | r[7]));
 else say("pcp removed UDP %u",port);
 return 0;
}

/* ---- the child ---- */
enum { NONE, UPNP, NATPMP, PCP };
static int map_once(unsigned port, int *how, uint32_t *gw, unsigned *gport)
{
 if(upnp(port)==0) { *how=UPNP; return 0; }
 *gw=gateway(gport);
 if(!*gw) { say("no default gateway: not mapped (the server works on the LAN and with a forwarded port)"); return -1; }
 if(natpmp(*gw,*gport,port,LIFETIME_S)==0) { *how=NATPMP; return 0; }
 if(pcp(*gw,*gport,port,LIFETIME_S)==0) { *how=PCP; return 0; }
 say("UDP %u not mapped: forward it on the router to be reachable from the internet",port);
 return -1;
}
static void run(unsigned port)
{
 int how=NONE; uint32_t gw=0; unsigned gport=5351u,k; time_t renew;
 for(k=0;k<12u;++k)pcp_nonce[k]=(uint8_t)(rand()>>3);
 if(map_once(port,&how,&gw,&gport))_exit(0);
 renew=time(NULL)+(how==UPNP ? (igd.lease ? (time_t)igd.lease/2 : (time_t)1<<30) : (time_t)LIFETIME_S/2);
 while(!quit) {
  sleep(1);
  if(quit || time(NULL)<renew)continue;
  if(how==UPNP)(void)upnp_add(port);
  else if(how==NATPMP)(void)natpmp(gw,gport,port,LIFETIME_S);
  else (void)pcp(gw,gport,port,LIFETIME_S);
  renew=time(NULL)+(how==UPNP ? (time_t)UPNP_LEASE_S/2 : (time_t)LIFETIME_S/2);
 }
 quit=0;   /* the removal's own waits */
 if(how==UPNP)upnp_delete(port);
 else if(how==NATPMP)(void)natpmp(gw,gport,port,0);
 else (void)pcp(gw,gport,port,0);
 _exit(0);
}
void host_portmap_start(unsigned port)
{
 pid_t parent=getpid();
 log_flush(); fflush(stdout); fflush(stderr);
 child=fork();
 if(child<0) { log_printf("portmap: fork: %s: not mapped\n",strerror(errno)); return; }
 if(child)return;
 prctl(PR_SET_PDEATHSIG,SIGTERM);
 signal(SIGTERM,on_term); signal(SIGINT,SIG_IGN);
 if(getppid()!=parent)_exit(0);
 srand((unsigned)getpid()^(unsigned)time(NULL));
 run(port);
}
void host_portmap_stop(void)
{
 int k;
 if(child<=0)return;
 kill(child,SIGTERM);
 for(k=0;k<50 && waitpid(child,NULL,WNOHANG)==0;++k)usleep(100000);
 if(k==50) { kill(child,SIGKILL); (void)waitpid(child,NULL,0); }
 child=-1;
}
