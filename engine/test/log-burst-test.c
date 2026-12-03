/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054. */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "b64/limits.h"
#include "engine/core/log.h"
static char output[32768];static uint32_t used;
void sys_log_write(const char *p,uint32_t n)
{
 if(n>sizeof(output)-used) { fputs("logger test sink overflow\n",stderr);exit(1); }
 memcpy(output+used,p,n);used+=n;
}
void sys_error(const char *fmt,...)
{
 va_list ap;va_start(ap,fmt);vfprintf(stderr,fmt,ap);va_end(ap);exit(1);
}
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"log burst FAIL line%d: %s\n",__LINE__,#x);return 1; } } while(0)
int main(void)
{
 char line[B64_LOG_LINE_MAX];log_stats_t stats;
 memset(line,'q',sizeof(line)-1);line[sizeof(line)-1]=0;
 for(unsigned i=0;i<8;++i)log_printf("%s",line);
 log_stats(&stats);CHECK(stats.peak_pending==8u*(sizeof(line)-1) && !stats.dropped && !used);
 log_report();CHECK(used<112 && used && !memcmp(output,"log-ring:",9));
 used=0;log_flush();CHECK(used==8u*(sizeof(line)-1));
 for(uint32_t i=0;i<used;++i)CHECK(output[i]=='q');
 used=0;uint32_t count=B64_LOG_RING_BYTES/(sizeof(line)-1)+2;
 for(uint32_t i=0;i<count;++i)log_printf("%s",line);
 uint32_t lost=count*(sizeof(line)-1)-B64_LOG_RING_BYTES;
 log_stats(&stats);CHECK(stats.dropped==lost && stats.peak_pending>B64_LOG_RING_BYTES);
 log_flush();CHECK(used>B64_LOG_RING_BYTES);
 CHECK(!memcmp(output,"log: ",5));
 for(uint32_t i=used-B64_LOG_RING_BYTES;i<used;++i)CHECK(output[i]=='q');
 /* Frame lines (300 bytes, a digit each) yield: after a 200-byte line,
  * two are kept (the pending bytes within a quarter of the ring), ten
  * refused; six 500-byte lines then fill the ring to 3800 bytes without a
  * drop, a frame line is refused, and the flush counts the eleven first. */
 used=0;memset(line,'e',199);line[199]=0;
 log_printf("%s\n",line);
 memset(line,' ',298);line[298]=0;
 for(uint32_t i=0;i<12;++i)log_frame_printf("%c%s\n",'0'+(int)i,line);
 log_stats(&stats);CHECK(stats.suppressed==10 && !used);
 memset(line,'e',499);line[499]=0;
 for(uint32_t i=0;i<6;++i)log_printf("%s\n",line);
 log_frame_printf("late\n");
 log_stats(&stats);CHECK(stats.suppressed==11 && stats.dropped==lost && !used);
 log_flush();
 static const char note[]="log: 0 bytes dropped, 11 frame lines suppressed\n";
 const char *p=output+sizeof(note)-1;
 CHECK(used==sizeof(note)-1+3800 && !memcmp(output,note,sizeof(note)-1));
 for(uint32_t i=0;i<200;++i)CHECK(p[i]==(i==199 ? '\n' : 'e'));
 for(uint32_t i=0;i<600;++i)CHECK(p[200+i]==(i%300==0 ? (char)('0'+i/300) : i%300==299 ? '\n' : ' '));
 for(uint32_t i=0;i<3000;++i)CHECK(p[800+i]==(i%500==499 ? '\n' : 'e'));
 log_stats(&stats);CHECK(!stats.suppressed && stats.dropped==lost);
 printf("log burst PASS: near4KiB=%u loss0; report does not flush; intentionaloverflow detected lost=%u peak=%u ring=%u; "
        "frame lines kept within a quarter of the ring, 11 refused and counted, other lines whole\n",
        8u*(unsigned)(sizeof(line)-1),lost,stats.peak_pending,B64_LOG_RING_BYTES);
 return 0;
}
