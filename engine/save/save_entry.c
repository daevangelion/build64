/* SPDX-License-Identifier: MIT */
/* Code unit `save`: the entry engine/code dispatches to (code_call("save",
 * op)), with its arguments in the resident call block (engine/save/call.h). */
#include "b64/save.h"
#include "b64/route.h"
#include "build_id.h" /* B64_TEST: the save controls */
#include "engine/core/log.h"
#include "engine/save/call.h"
#include "engine/save/store.h"
uint32_t b64_unit_save(uint32_t op);
#if B64_TEST
/* b64_save_test_control (include/b64/save.h). */
static int32_t control(const save_call_t *c)
{
 uint32_t probe=c->budget>>16,event=c->budget&0xFFFFu,writes=c->capacity;
 if(probe==B64_PROBE_SAVE_CUT && event==B64_SAVE_CONTROL_ARM && writes==1) {
  log_printf("ui: control power cut armed after 3 operations\n");
  store_test_cut(3); return 1;
 }
 if(probe==B64_PROBE_SAVE_CORRUPT && event==B64_SAVE_CONTROL_DONE && writes==1) {
  int r=store_test_corrupt(c->slot,c->bytes/2u);
  log_printf("ui: control corrupt slot=%lu offset=%lu result=%d; power-on\n",(unsigned long)c->slot,
             (unsigned long)(c->bytes/2u),r);
  return store_mount();
 }
 if(probe==B64_PROBE_SAVE_CUT && event==B64_SAVE_CONTROL_FAILED) {
  log_printf("ui: control power cut during the write of slot %lu; power-on\n",(unsigned long)c->slot);
  return store_mount();
 }
 return 1;
}
#else
static int32_t control(const save_call_t *c) { (void)c; return 1; }
#endif
uint32_t b64_unit_save(uint32_t op)
{
 save_call_t *c=&save_call;
 switch(op) {
 case SAVE_OP_MOUNT: c->result=store_mount(); break;
 case SAVE_OP_MAX: c->result=(int32_t)store_payload_max(); break;
 case SAVE_OP_SLOTS: store_slots(c->slots); c->result=0; break;
 case SAVE_OP_WRITE: c->result=store_write_begin(c->slot,c->info,c->src,c->bytes); break;
 case SAVE_OP_PUMP: c->result=store_pump(c->budget); break;
 case SAVE_OP_READ: c->result=store_read(c->slot,c->dst,c->capacity); break;
 case SAVE_OP_CONTROL: c->result=control(c); break;
 case SAVE_OP_ENCODE: c->result=codec_encode(c->src,c->bytes,c->dst,c->capacity,c->work); break;
 case SAVE_OP_DECODE: c->result=codec_decode(c->src,c->bytes,c->dst,c->capacity); break;
 case SAVE_OP_SETTINGS: c->result=c->bytes ? settings_write(c->slot,c->dst) : settings_read(c->slot,c->dst); break;
 case SAVE_OP_FREE_SCAN: c->result=free_scan(c->bytes,c->work,B64_SAVE_CODEC_WORK); break;
 case SAVE_OP_FREE_APPLY: c->result=free_apply(c->dst,c->bytes,c->work); break;
 default: c->result=-1; break;
 }
 return (uint32_t)c->result;
}
