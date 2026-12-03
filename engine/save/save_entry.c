/* SPDX-License-Identifier: MIT */
/* Code unit `save`: the entry engine/code dispatches to (code_call("save",
 * op)), with its arguments in the resident call block (engine/save/call.h). */
#include "b64/save.h"
#include "engine/save/call.h"
#include "engine/save/store.h"
uint32_t b64_unit_save(uint32_t op);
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
 case SAVE_OP_CUT: store_test_cut(c->bytes); c->result=0; break;
 case SAVE_OP_CORRUPT: c->result=store_test_corrupt(c->slot,c->bytes); break;
 case SAVE_OP_ENCODE: c->result=codec_encode(c->src,c->bytes,c->dst,c->capacity,c->work); break;
 case SAVE_OP_DECODE: c->result=codec_decode(c->src,c->bytes,c->dst,c->capacity); break;
 default: c->result=-1; break;
 }
 return (uint32_t)c->result;
}
