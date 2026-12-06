/* SPDX-License-Identifier: MIT */
/* Code unit `init` (engine/code/boot.h): b64_msg_begin (engine/ui/msg.c),
 * run at boot: the message lines' look from the UI section's style MESSAGE
 * and layout MSG_* (docs/formats/n64-ui.md), checked. */
#include <string.h>
#include "b64/ui.h"
#include "engine/ui/front.h"
#include "engine/ui/msg.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/code/boot.h"
#define FONT 104u
#define GLYPHS 96u
#define STYLE 8u
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8|p[1]; }
void init_msg_begin(void)
{
 msg_queue_t *const q=msg_queue();
 const uint8_t *s=b64_ui.section; uint32_t bytes,fonts,styles,layout; const uint8_t *st,*lay;
 q->font=NULL;
 if(!s) { log_printf("msg: the pack has no UI section: messages are logged, not drawn\n"); return; }
 bytes=be16(s+6); fonts=be16(s+10); styles=be16(s+18); layout=be16(s+22);
 if(memcmp(s,"B64U",4) || (be16(s+4)!=1u && (!B64_UI_EXT || be16(s+4)!=2u)) || bytes>b64_ui.section_bytes ||
    styles<=ST_MESSAGE || layout<=L_MSG_SHADE_SPREAD ||
    be16(s+16)+STYLE*styles>bytes || be16(s+20)+2u*layout>bytes || be16(s+8)+FONT*fonts>bytes)
  sys_error("msg: bad UI section for messages");
 st=s+be16(s+16)+STYLE*ST_MESSAGE; lay=s+be16(s+20);
 if(st[0]>=fonts)sys_error("msg: bad UI section for messages");
 q->font=s+be16(s+8)+FONT*st[0];
 if(q->font[2]>GLYPHS)sys_error("msg: bad UI section for messages");
#define L(id) ((int32_t)(int16_t)be16(lay+2u*(id)))
 q->x=L(L_MSG_X); q->y=L(L_MSG_Y); q->lines=L(L_MSG_LINES); q->time=L(L_MSG_TIME);
 q->top=L(L_MSG_SHADE_TOP); q->step=L(L_MSG_SHADE_STEP); q->spread=L(L_MSG_SHADE_SPREAD);
#if B64_UI_EXT
 q->align=layout>LX_MSG_ALIGN && be16(lay+2u*LX_MSG_ALIGN)==1u;
#endif
#undef L
 if(q->lines<1 || q->lines>(int32_t)MSG_LINES_MAX || q->time<1 || q->spread<0)sys_error("msg: bad UI section for messages");
 log_printf("msg: font first=%lu lines=%ld time=%ld at %ld,%ld\n",(unsigned long)be16(q->font),(long)q->lines,(long)q->time,
            (long)q->x,(long)q->y);
}
