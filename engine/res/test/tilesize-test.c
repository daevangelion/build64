/* SPDX-License-Identifier: MIT */
/* The tile directory's size codes: the engine's decoder (engine/res/
 * tilesize.h, as engine/res/tilecache.c uses it) on codes written by the
 * cook's encoder (tools/cook/sizecode_tests.py drives it):
 *   tilesize-test CASES   CASES holds lines `code source cooked`; prints
 *                         the number of lines checked and exits 0 when
 *                         every code decodes to its cooked size, 1 at the
 *                         first that does not, 2 on a malformed file */
#include <stdio.h>
#include "engine/res/tilesize.h"
int main(int argc,char **argv)
{
 FILE *f=argc==2 ? fopen(argv[1],"r") : NULL; unsigned code,source,cooked; unsigned long lines=0; int n;
 if(!f) { fprintf(stderr,"usage: tilesize-test CASES\n"); return 2; }
 while((n=fscanf(f,"%u %u %u",&code,&source,&cooked))==3) {
  unsigned got=b64_tile_size(code,source);
  ++lines;
  if(got!=cooked) {
   printf("tilesize-test: FAIL line %lu: code 0x%02x of source %u decodes to %u, the cook stored %u\n",lines,code,source,got,cooked);
   return 1;
  }
 }
 if(n!=EOF || !lines) { fprintf(stderr,"tilesize-test: malformed cases\n"); return 2; }
 printf("tilesize-test: %lu codes decode to the cooked size\n",lines);
 return 0;
}
