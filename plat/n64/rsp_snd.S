/* SPDX-License-Identifier: MIT */
/* Audio decode and mix on the RSP (docs/formats/n64-snd.md section 6.1): the
 * executor of the jobs engine/snd/snd.c plans (engine/snd/snd_sys.h), with
 * the arithmetic of its C executor, bit for bit. Written for build64;
 * studied: the rspq overlay rules in the SDK's rsp_queue.inc and the
 * vector unit's multiply-accumulate behaviour as the ares emulator
 * implements it.
 *
 * Command 0 (16 bytes): frames (bits 0-9), job (RDRAM), out (RDRAM), done
 * (RDRAM). The job: header {seq, ops, frames, bytes}, then ops of 32 bytes,
 * each followed by its segments of 16 (snd_sys.h). The output, `frames`
 * stereo int16 pairs, goes to `out`; then the job's first 8 bytes (seq)
 * go to `done`.
 *
 * Decode of one B64A 4-bit frame (header filter << 4 | shift, 8 bytes of
 * residuals, high nibble first), per sample, as the C decoder:
 *   x = clamp16((r << 12 >> shift) + ((h1 k0 + h2 k1 + 32) >> 6))
 * The accumulator takes 2 x h1 (k0 << 8) twice and 2 x h2 (k1 << 8) twice
 * after VMULF's rounding 0x8000: 1024 (h1 k0 + h2 k1 + 32), whose bits
 * 47..16 are the prediction floored; VMADH adds the residual at bit 16 and
 * clamps bits 47..16 to 16 bits. Lane 0 carries the recurrence (every lane
 * computes the same); the residuals of a frame are two vectors (high and
 * low nibbles, << 12, then >> shift by VMUDM with 2^(16-shift)), used one
 * element at a time.
 *
 * Mix: four 32-bit sums per frame (left and right, as high and low
 * halves); each op adds sample x gain (gain < 2^15, VMADM's unsigned
 * operand) to frames out..out+count-1; the output is clamp16(sum >> 13),
 * the C mixer's (centre + difference) >> 13 = sum of sample x right gain
 * >> 13. */
#include <rsp_queue.inc>

#define NMAX        224           /* frames per job (plat/n64/snd.c: the AI buffer) */
#define SUM_BYTES   (2 * (NMAX + 16))
#define RUN_SAMPLES 448           /* decode run (B64_SND_OP_SAMPLES + reach); the output after the ops */
#define OP_BYTES    32
#define SEG_BYTES   16
#define SEG_MAX     8
#define OPB_BYTES   (OP_BYTES + SEG_MAX * SEG_BYTES)
#define IN_BYTES    224           /* one segment: at most (368 + 15) / 16 = 23 frames, from any alignment */
#define DEC_BYTES   80            /* b64_snd_dec_t */

    .data

    RSPQ_BeginOverlayHeader
        RSPQ_DefineCommand SndCmd_Mix, 16
    RSPQ_EndOverlayHeader

    RSPQ_EmptySavedState

    .align 4
    /* e0 1, e1 16, e2 0xF000, e3 8 */
CONST:  .half 1, 16, 0xF000, 8, 0, 0, 0, 0
ONES:   .half 1, 1, 1, 1, 1, 1, 1, 1
LANES:  .half 0, 1, 2, 3, 4, 5, 6, 7
    /* k0 << 8, k1 << 8 per filter (0-4; 5-15 repeat 4: the cook writes 0-4) */
#if B64_SND_RSP_FAULT
KTAB0:  .half 0, 15104, 29440, 25088, 31232, 31232, 31232, 31232
#else
KTAB0:  .half 0, 15360, 29440, 25088, 31232, 31232, 31232, 31232
#endif
        .half 31232, 31232, 31232, 31232, 31232, 31232, 31232, 31232
KTAB1:  .half 0, 0, -13312, -14080, -15360, -15360, -15360, -15360
        .half -15360, -15360, -15360, -15360, -15360, -15360, -15360, -15360
    /* 2^(16 - shift), shift 1..15 (shift 0 skips the multiply) */
STAB:   .half 0, 32768, 16384, 8192, 4096, 2048, 1024, 512
        .half 256, 128, 64, 32, 16, 8, 4, 2

    .bss
    .align 4
SUMLH:  .ds.b SUM_BYTES
SUMLL:  .ds.b SUM_BYTES
SUMRH:  .ds.b SUM_BYTES
SUMRL:  .ds.b SUM_BYTES
SUMEND:
RUN:    .ds.b RUN_SAMPLES * 2
TMP16:  .ds.b 64
STAGE:  .ds.b 16
STATE:  .ds.b DEC_BYTES
OPB:    .ds.b OPB_BYTES
HDR:    .ds.b 16
    .align 3
IN:     .ds.b IN_BYTES

    #define vC     $v01
    #define vK     $v02
    #define vA     $v03
    #define vB     $v04
    #define vT     $v05
    #define vX     $v06
    #define vH     $v07
    #define vL     $v08
    #define vOnes  $v09
    #define vLanes $v10
    #define vS     $v11
    #define vG     $v12
    #define vR     $v13
    #define vHi    $v14
    #define vLo    $v15
    #define vOutL  $v16
    #define vOutR  $v17
    #define vP0    $v18
    #define vP1    $v19
    #define vP2    $v20
    #define vP3    $v21

    .text

    /* One sample: h1, h2 in lanes 0; the result over h2 (the next h1). */
    .macro STEP dst, h1, h2, res, el, off
    vmulf vT, \h1, vK.e0
    vmacf vT, \h1, vK.e0
    vmacf vT, \h2, vK.e1
    vmacf vT, \h2, vK.e1
    vmadh \dst, vOnes, \res\().e\el
    ssv \dst\().e0, \off,k0
    .endm

    /* Registers: s7 frames, a1 job, a2 out, a3 done, k1 address mask,
     * s5 next op (RDRAM), s6 ops left, s3 have, s2 segment, s1 segments
     * left; decode: s4 frame, k0 destination, t7 frames left. The DMA
     * helpers clobber t2 and at. */
    .func SndCmd_Mix
SndCmd_Mix:
    andi s7, a0, 0x3FF
    lui k1, 0xFF
    ori k1, 0xFFFF
    and a1, k1
    and a2, k1
    and a3, k1
    li t0, %lo(CONST)
    lqv vC, 0,t0
    lqv vOnes, 16,t0
    lqv vLanes, 32,t0
    vsub vT, vzero, vzero          # clears VCO for VLT's compare
    # sums to zero
    li t0, %lo(SUMLH)
    li t1, %lo(SUMEND)
1:  sqv vzero, 0,t0
    addiu t0, 16
    bne t0, t1, 1b
    nop
    # the job's header
    move s0, a1
    li s4, %lo(HDR)
    jal DMAIn
    li t0, DMA_SIZE(16, 1)
    lw s6, %lo(HDR) + 4
    addiu s5, a1, 16

op_loop:
    beqz s6, ops_done
    move s0, s5
    li s4, %lo(OPB)
    jal DMAIn
    li t0, DMA_SIZE(OPB_BYTES, 1)
    lhu t3, %lo(OPB) + 22          # nseg
    sll t4, t3, 4
    addiu t4, OP_BYTES
    addu s5, t4
    addiu s6, -1
    lhu t5, %lo(OPB) + 28          # flags
    andi t6, t5, 1
    beqz t6, 1f
    lw s0, %lo(OPB) + 0
    and s0, k1
    li s4, %lo(STATE)
    jal DMAIn
    li t0, DMA_SIZE(DEC_BYTES, 1)
1:  # the held samples to the start of the run
    li t0, %lo(STATE) + 16
    lqv vP0, 0,t0
    lqv vP1, 16,t0
    lqv vP2, 32,t0
    lqv vP3, 48,t0
    li t0, %lo(RUN)
    sqv vP0, 0,t0
    sqv vP1, 16,t0
    sqv vP2, 32,t0
    sqv vP3, 48,t0
    lhu s3, %lo(OPB) + 20          # have = npend
    lhu s1, %lo(OPB) + 22
    li s2, %lo(OPB) + OP_BYTES

seg_loop:
    beqz s1, segs_done
    lw s0, 0(s2)
    and s0, k1
    lhu t7, 4(s2)                  # frames
    lhu t6, 10(s2)                 # sethist
    beqz t6, 2f
    lh t0, 12(s2)
    sh t0, %lo(STATE) + 0
    lh t0, 14(s2)
    sh t0, %lo(STATE) + 2
2:  # frames x 9 bytes from s0 (any alignment)
    sll t0, t7, 3
    addu t0, t7
    andi t1, s0, 7
    addu t0, t1
    addiu t0, -1
    li s4, %lo(IN)
    jal DMAIn
    li t1, 0
    li t0, %lo(STATE)
    lsv vB.e0, 0,t0                # h1
    lsv vA.e0, 2,t0                # h2
    lhu t9, 8(s2)                  # skip
    bnez t9, 3f
    sll t0, s3, 1
    jal decode
    addiu k0, t0, %lo(RUN)
    b 4f
    nop
3:  # a loop start inside a frame: decode it apart, keep take samples from skip
    jal decode
    li k0, %lo(TMP16)
    sll t0, t9, 1
    addiu t0, %lo(TMP16)
    lqv vP0, 0,t0
    lrv vP0, 16,t0
    lqv vP1, 16,t0
    lrv vP1, 32,t0
    sll t1, s3, 1
    addiu t1, %lo(RUN)
    sqv vP0, 0,t1
    srv vP0, 16,t1
    sqv vP1, 16,t1
    srv vP1, 32,t1
4:  li t0, %lo(STATE)
    ssv vB.e0, 0,t0
    ssv vA.e0, 2,t0
    lhu t0, 6(s2)                  # take
    addu s3, t0
    addiu s2, SEG_BYTES
    b seg_loop
    addiu s1, -1

segs_done:
    # mix: count frames from out, gains gl, gr (both 0: not mixed)
    lhu s1, %lo(OPB) + 4           # count
    lhu t0, %lo(OPB) + 16
    lhu t1, %lo(OPB) + 18
    or t0, t1
    beqz t0, hold
    nop
    beqz s1, hold
    li t0, %lo(OPB)
    lsv vG.e0, 16,t0
    lsv vG.e1, 18,t0
    lw t8, %lo(OPB) + 8            # position (16.16)
    lw t9, %lo(OPB) + 12           # step
    lhu k0, %lo(OPB) + 6           # out
    sll k0, 1                      # byte offset in the sums
    lui v1, 1                      # step 1

grp:
    bne t9, v1, gen
    srl t1, t8, 16
    # step 1: eight consecutive samples
    sll t1, 1
    addiu t1, %lo(RUN)
    lqv vS, 0,t1
    lrv vS, 16,t1
    sll t0, t9, 3
    b got
    addu t8, t0
gen:
    # any other step: the nearest sample of each frame
    .irp k, 0, 2, 4, 6, 8, 10, 12, 14
    srl t1, t8, 16
    sll t1, 1
    lh t0, %lo(RUN)(t1)
    sh t0, %lo(STAGE) + \k
    addu t8, t9
    .endr
    li t1, %lo(STAGE)
    lqv vS, 0,t1
got:
    # lanes at or past the op's last frame add nothing
    sltiu t0, s1, 8
    beqz t0, 5f
    mtc2 s1, vR.e0
    vlt vT, vLanes, vR.e0
    vmrg vS, vS, vzero
5:  addiu t1, k0, %lo(SUMLH)
    addiu t2, k0, %lo(SUMLL)
    lqv vHi, 0,t1
    lrv vHi, 16,t1
    lqv vLo, 0,t2
    lrv vLo, 16,t2
    vmudh vT, vOnes, vHi
    vmadn vT, vLo, vOnes
    vmadm vT, vS, vG.e0
    vsar vHi, COP2_ACC_MD
    vsar vLo, COP2_ACC_LO
    sqv vHi, 0,t1
    srv vHi, 16,t1
    sqv vLo, 0,t2
    srv vLo, 16,t2
    addiu t1, k0, %lo(SUMRH)
    addiu t2, k0, %lo(SUMRL)
    lqv vHi, 0,t1
    lrv vHi, 16,t1
    lqv vLo, 0,t2
    lrv vLo, 16,t2
    vmudh vT, vOnes, vHi
    vmadn vT, vLo, vOnes
    vmadm vT, vS, vG.e1
    vsar vHi, COP2_ACC_MD
    vsar vLo, COP2_ACC_LO
    sqv vHi, 0,t1
    srv vHi, 16,t1
    sqv vLo, 0,t2
    srv vLo, 16,t2
    addiu s1, -8
    bgtz s1, grp
    addiu k0, 16

hold:
    # samples used..used+31 are held for the stream's next op
    lhu t0, %lo(OPB) + 24          # used
    sll t0, 1
    addiu t0, %lo(RUN)
    lqv vP0, 0,t0
    lrv vP0, 16,t0
    lqv vP1, 16,t0
    lrv vP1, 32,t0
    lqv vP2, 32,t0
    lrv vP2, 48,t0
    lqv vP3, 48,t0
    lrv vP3, 64,t0
    li t0, %lo(STATE) + 16
    sqv vP0, 0,t0
    sqv vP1, 16,t0
    sqv vP2, 32,t0
    sqv vP3, 48,t0
    lhu t5, %lo(OPB) + 28
    andi t6, t5, 2
    beqz t6, op_loop
    lw s0, %lo(OPB) + 0
    and s0, k1
    li s4, %lo(STATE)
    jal DMAOut
    li t0, DMA_SIZE(DEC_BYTES, 1)
    j op_loop
    nop

ops_done:
    # out[i] = clamp16(sum >> 13), left and right interleaved, over the run
    li k0, 0
    li t9, %lo(RUN)
    sll t8, s7, 1
6:  addiu t1, k0, %lo(SUMLH)
    lqv vHi, 0,t1
    lqv vLo, SUM_BYTES,t1
    vmudh vT, vHi, vC.e3
    vmadn vT, vLo, vC.e3
    vmadh vOutL, vzero, vzero
    addiu t1, 2 * SUM_BYTES
    lqv vHi, 0,t1
    lqv vLo, SUM_BYTES,t1
    vmudh vT, vHi, vC.e3
    vmadn vT, vLo, vC.e3
    vmadh vOutR, vzero, vzero
    .irp k, 0, 1, 2, 3, 4, 5, 6, 7
    ssv vOutL.e\k, (\k * 4),t9
    ssv vOutR.e\k, (\k * 4 + 2),t9
    .endr
    addiu k0, 16
    blt k0, t8, 6b
    addiu t9, 32
    move s0, a2
    li s4, %lo(RUN)
    sll t0, s7, 2
    jal DMAOut
    addiu t0, -1
    move s0, a3
    li s4, %lo(HDR)
    jal DMAOut
    li t0, DMA_SIZE(8, 1)
    j RSPQ_Loop
    nop
    .endfunc

    /* decode: t7 frames from s4 (IN) to k0, history vB (h1) and vA (h2)
     * in lanes 0 and back. Clobbers t0-t4. */
    .func decode
decode:
    lbu t0, 0(s4)
    srl t1, t0, 4
    sll t1, 1
    addiu t1, %lo(KTAB0)
    lsv vK.e0, 0,t1
    lsv vK.e1, 32,t1
    andi t2, t0, 15
    sll t3, t2, 1
    addiu t3, %lo(STAB)
    lsv vK.e2, 0,t3
    addiu t4, s4, 1
    lpv vX.e0, 0,t4
    vand vH, vX, vC.e2             # high nibbles << 12
    vmudn vL, vX, vC.e1            # << 4, low 16 bits
    vand vL, vL, vC.e2             # low nibbles << 12
    beqz t2, 7f
    nop
    vmudm vH, vH, vK.e2            # >> shift
    vmudm vL, vL, vK.e2
7:  STEP vA, vB, vA, vH, 0, 0
    STEP vB, vA, vB, vL, 0, 2
    STEP vA, vB, vA, vH, 1, 4
    STEP vB, vA, vB, vL, 1, 6
    STEP vA, vB, vA, vH, 2, 8
    STEP vB, vA, vB, vL, 2, 10
    STEP vA, vB, vA, vH, 3, 12
    STEP vB, vA, vB, vL, 3, 14
    STEP vA, vB, vA, vH, 4, 16
    STEP vB, vA, vB, vL, 4, 18
    STEP vA, vB, vA, vH, 5, 20
    STEP vB, vA, vB, vL, 5, 22
    STEP vA, vB, vA, vH, 6, 24
    STEP vB, vA, vB, vL, 6, 26
    STEP vA, vB, vA, vH, 7, 28
    STEP vB, vA, vB, vL, 7, 30
    addiu t7, -1
    addiu s4, 9
    bnez t7, decode
    addiu k0, 32
    jr ra
    nop
    .endfunc
