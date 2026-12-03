/* SPDX-License-Identifier: MIT */
/* The resident side of include/b64/save.h: each call fills the call block
 * and dispatches into code unit `save` (engine/save/save_entry.c). The
 * unit must be loaded (engine/ui loads it); an unloaded call is fatal,
 * naming the unit. */
#include <string.h>
#include "b64/save.h"
#include "b64/code.h"
#include "engine/save/call.h"
save_call_t save_call;
static int32_t call(uint32_t op)
{
 (void)code_call("save",op);
 return save_call.result;
}
int b64_save_mount(void) { memset(&save_call,0,sizeof(save_call)); return (int)call(SAVE_OP_MOUNT); }
uint32_t b64_save_payload_max(void) { memset(&save_call,0,sizeof(save_call)); return (uint32_t)call(SAVE_OP_MAX); }
void b64_save_slots(b64_save_slot_t out[B64_SAVE_SLOTS])
{ memset(&save_call,0,sizeof(save_call)); save_call.slots=out; (void)call(SAVE_OP_SLOTS); }
int b64_save_write_begin(uint32_t slot,const uint8_t info[B64_SAVE_INFO_BYTES],const uint8_t *payload,uint32_t bytes)
{
 memset(&save_call,0,sizeof(save_call));
 save_call.slot=slot; save_call.info=info; save_call.src=payload; save_call.bytes=bytes;
 return (int)call(SAVE_OP_WRITE);
}
int b64_save_pump(uint32_t budget_us)
{ memset(&save_call,0,sizeof(save_call)); save_call.budget=budget_us; return (int)call(SAVE_OP_PUMP); }
int32_t b64_save_read(uint32_t slot,uint8_t *dst,uint32_t capacity)
{
 memset(&save_call,0,sizeof(save_call));
 save_call.slot=slot; save_call.dst=dst; save_call.capacity=capacity;
 return call(SAVE_OP_READ);
}
void b64_save_test_cut(uint32_t operations)
{ memset(&save_call,0,sizeof(save_call)); save_call.bytes=operations; (void)call(SAVE_OP_CUT); }
int b64_save_test_corrupt(uint32_t slot,uint32_t offset)
{ memset(&save_call,0,sizeof(save_call)); save_call.slot=slot; save_call.bytes=offset; return (int)call(SAVE_OP_CORRUPT); }
int32_t b64_save_encode(const uint8_t *src,uint32_t bytes,uint8_t *dst,uint32_t capacity,uint8_t *work)
{
 memset(&save_call,0,sizeof(save_call));
 save_call.src=src; save_call.bytes=bytes; save_call.dst=dst; save_call.capacity=capacity; save_call.work=work;
 return call(SAVE_OP_ENCODE);
}
int32_t b64_save_decode(const uint8_t *src,uint32_t bytes,uint8_t *dst,uint32_t capacity)
{
 memset(&save_call,0,sizeof(save_call));
 save_call.src=src; save_call.bytes=bytes; save_call.dst=dst; save_call.capacity=capacity;
 return call(SAVE_OP_DECODE);
}
