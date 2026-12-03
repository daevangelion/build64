# SPDX-License-Identifier: MIT
# The posed play state's snapshot (tools/layout/README.md, "The play snapshot"; RenderPerf,
# 2026-11-18): make a host build of an exported tree write the world tables and camera at the first
# frame whose clock reaches $B64_SNAPDUMP_CLOCK to $B64_SNAPDUMP(.snap, .view), so a host play run
# becomes a posed scene (tools/cook --snapshot). Never applied to a worktree.
# usage: snapdump.py COPYDIR   (patches COPYDIR/engine/render/render.c in place; host build only)
import os, sys
r = os.path.join(sys.argv[1], "engine/render/render.c")
t = open(r).read()
hook = r'''
#if B64_HOST
#include <stdio.h>
#include <stdlib.h>
static void scratch_snapdump(const b64_view_t *v)
{
 const char *p=getenv("B64_SNAPDUMP"),*at=getenv("B64_SNAPDUMP_CLOCK"); char path[512]; FILE *f; int32_t h[20]; int32_t i;
 static int done;
 if(!p || done || (at && v->clock<atoi(at)))return;
 done=1;
 snprintf(path,sizeof path,"%s.snap",p); f=fopen(path,"wb"); if(!f)return;
 memset(h,0,sizeof h); memcpy(h,"B64S",4); h[1]=1; h[3]=numsectors; h[4]=numwalls; h[6]=4096; h[7]=16384;
 h[8]=build_spritepool; h[9]=MAXSTATUS; h[17]=19960925;
 for(i=0;i<build_spritepool;++i)if(sprite[i].statnum<MAXSTATUS)++h[5];
 fwrite(h,4,20,f); fwrite(sector,40,(size_t)numsectors,f); fwrite(wall,32,(size_t)numwalls,f);
 fwrite(sprite,44,(size_t)build_spritepool,f); fclose(f);
 snprintf(path,sizeof path,"%s.view",p); f=fopen(path,"w"); if(!f)return;
 fprintf(f,"clock %ld pose %ld %ld %ld %ld %ld %ld\n",(long)v->clock,(long)v->x,(long)v->y,(long)v->z,(long)v->ang_q16,(long)v->horiz_q16,(long)v->sect);
 fclose(f);
}
#endif
'''
anchor = "void b64_render_frame(const b64_view_t *view,b64_render_stats_t *stats)\n{"
assert t.count(anchor) == 1
t = t.replace(anchor, hook + anchor)
body = " rf.view=*view; rf.stats=stats;\n"
assert t.count(body) == 1
t = t.replace(body, body + "#if B64_HOST\n scratch_snapdump(view);\n#endif\n")
open(r, "w").write(t)
