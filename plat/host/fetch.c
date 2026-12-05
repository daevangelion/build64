/* SPDX-License-Identifier: MIT */
/* HTTP(S) requests to the master (docs/specs/net-master.md) without
 * blocking the caller's loop: curl (B64_CURL, default `curl` on the PATH)
 * as a child process, its standard output read through a non-blocking
 * pipe. curl brings TLS and IPv4 forcing (-4: the master lists the
 * address the request came from, and the game is IPv4). */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "plat/host/host.h"
extern char **environ;
int host_fetch_start(host_fetch_t *f, const char *url, const char *post, unsigned seconds, char *buf, uint32_t cap)
{
 const char *curl=getenv("B64_CURL"); char secs[16]; const char *argv[16]; int p[2],k=0; pid_t pid;
 posix_spawn_file_actions_t fa;
 memset(f,0,sizeof(*f)); f->pid=-1; f->fd=-1; f->buf=buf; f->cap=cap;
 if(cap)buf[0]=0;
 if(!curl || !*curl)curl="curl";
 snprintf(secs,sizeof(secs),"%u",seconds);
 argv[k++]=curl; argv[k++]="-s"; argv[k++]="-4"; argv[k++]="-m"; argv[k++]=secs; argv[k++]="-w"; argv[k++]="\n%{http_code}";
 if(post) {
  argv[k++]="-H"; argv[k++]="content-type: application/json"; argv[k++]="--data-binary"; argv[k++]=post;
 }
 argv[k++]="--"; argv[k++]=url; argv[k]=NULL;
 if(pipe(p))return -1;
 posix_spawn_file_actions_init(&fa);
 posix_spawn_file_actions_adddup2(&fa,p[1],1);
 posix_spawn_file_actions_addclose(&fa,p[0]);
 posix_spawn_file_actions_addclose(&fa,p[1]);
 posix_spawn_file_actions_addopen(&fa,2,"/dev/null",O_WRONLY,0);
 k=posix_spawnp(&pid,curl,&fa,NULL,(char *const *)argv,environ);
 posix_spawn_file_actions_destroy(&fa);
 close(p[1]);
 if(k) { close(p[0]); return -1; }
 fcntl(p[0],F_SETFL,O_NONBLOCK);
 fcntl(p[0],F_SETFD,FD_CLOEXEC);
 f->pid=(int)pid; f->fd=p[0];
 return 0;
}
int host_fetch_step(host_fetch_t *f, int *http)
{
 char tail[8]; ssize_t got; int st; char *nl;
 *http=0;
 if(f->fd<0)return 0;
 for(;;) {
  char *to=f->len+1u<f->cap ? f->buf+f->len : tail;
  size_t room=f->len+1u<f->cap ? f->cap-1u-f->len : sizeof(tail);
  got=read(f->fd,to,room);
  if(got>0) { if(to!=tail)f->len+=(uint32_t)got; continue; }
  if(got<0 && (errno==EAGAIN || errno==EWOULDBLOCK))return 1;
  if(got<0 && errno==EINTR)continue;
  break;   /* EOF: curl is done */
 }
 close(f->fd); f->fd=-1;
 if(waitpid((pid_t)f->pid,&st,0)==(pid_t)f->pid)f->status=WIFEXITED(st) ? WEXITSTATUS(st) : -1;
 f->pid=-1;
 if(f->cap)f->buf[f->len]=0;
 /* -w puts the HTTP status on its own last line */
 nl=f->cap ? strrchr(f->buf,'\n') : NULL;
 if(nl) { *http=atoi(nl+1); *nl=0; f->len=(uint32_t)(nl-f->buf); }
 return 0;
}
void host_fetch_stop(host_fetch_t *f)
{
 if(f->pid>0) { kill((pid_t)f->pid,SIGTERM); (void)waitpid((pid_t)f->pid,NULL,0); }
 if(f->fd>=0)close(f->fd);
 f->pid=-1; f->fd=-1;
}
