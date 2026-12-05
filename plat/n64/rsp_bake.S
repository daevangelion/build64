/* SPDX-License-Identifier: MIT */
/* Test builds only (plat/n64/rspbench.c, B64_SCENE_TEST_SOURCES): the RSP
 * half of a baked static-sector path (architecture D25, gate 1), measured,
 * not shipped. A chunk of a sector's baked list (up to 32 vertices as
 * 16-bit offsets from a chunk origin, up to 32 triangles as vertex
 * indices) is read by DMA; the CPU gives per chunk the origin less the
 * camera, already turned by the camera (32-bit, as quotient and remainder
 * of the Q14 product), and per frame the rotation. Per vertex: the view
 * space position (side, up, depth) with the CPU's integer arithmetic
 * (exact), the planes it is outside, the distance shade and fog level
 * (docs/design/render.md 5, 10) and colour, and the projection of
 * plat/n64/rsp_gpu.S (screen x, y, depth z in the vertex's own depth band;
 * no W normalisation: w = depth, 1/w = 2^32 / depth, the triangle setup
 * normalises per triangle). Per triangle: rejected when all three
 * vertices are outside one plane (near, guard band, reach); written to a
 * clip list (plat/n64/rsp_bakeclip.S cuts it) when one is outside the near
 * plane or the guard band or the three lie in different depth bands; else
 * handed to libdragon's triangle setup (rsp_rdpq_tri.inc, included from
 * the SDK, not copied), which culls back faces. The clipper does not fit
 * here (with it this overlay's text is 6,172 bytes). Written for build64;
 * the projection is rsp_gpu.S's.
 *
 * Chunk (RDRAM, 8-byte aligned): 16-byte header (vertex count n, triangle
 * count m, 14 bytes for the CPU), ceil(n / 8) blocks of 8 vertices as rows
 * of 8 halves (x, y offsets in map units; z offset lo, hi; shade; s, t),
 * m triangles as 3 bytes of vertex index. Cycle counts are the RDP clock (62.5 MHz) read by
 * the RSP. */
#include <rsp_queue.inc>
#include <rdpq_macros.h>

#define MAXV       32
#define BLOCK      112
#define HDR        16
#define IN_BYTES   (HDR + 4 * BLOCK + 96)
#define VTX_BYTES  24
#define STAGE_BYTES 0xB0

/* vertex flags, in the triangle routine's clip-flag half of the vertex
 * (byte 6: its clip planes, all clear for a vertex of a drawn triangle;
 * byte 7: its trivial-reject planes, bits 0-5 always set): */
#define F_N  0x0100            /* depth < 8 units */
#define F_L  0x0200            /* side < -8 depth */
#define F_R  0x0400            /* side > 8 depth */
#define F_T  0x0800            /* up > 8 depth */
#define F_B  0x1000            /* up < -8 depth */
#define F_F  0x0040            /* past the reach */
#define F_B1 0x4000            /* depth >= 64 units */
#define F_B2 0x8000            /* depth >= 512 units (with F_B1) */

/* STATS words */
#define S_VERTS   0
#define S_TRIS    4
#define S_DRAWN   8
#define S_CULLED  12
#define S_REJECT  16
#define S_CLIPPED 20
#define S_CVERT   28
#define S_CTOTAL  48

    .data

    RSPQ_BeginOverlayHeader
    /* 32-bit uniforms come with their halves swapped (lo << 16 | hi: the
     * order of the halves in a row) */
        RSPQ_DefineCommand BakeCmd_View,  20   # 0: horizon, c|s, reach + 1, fog start, fog k
        RSPQ_DefineCommand BakeCmd_Draw,  36   # 1: chunk, bytes|mode, colours, check out, Qd, Qs, Rd/16|Rs/16, U0, 2 V
        RSPQ_DefineCommand BakeCmd_Stats, 8    # 2: counters to RDRAM, then zeroed (from 64 zero bytes in RDRAM)
        RSPQ_DefineCommand BakeCmd_Stamp, 4    # 3: the clock to RDRAM (0: nothing, for overlay switch costs)
        RSPQ_DefineCommand BakeCmd_Clip,  4    # 4: clip list address (0: none); the previous list's count written
    RSPQ_EndOverlayHeader

    RSPQ_BeginSavedState
    /* e0 c, e1 s, e2 -s, e3 Rd, e4 Rs, e5 2 V, e6 fog k, e7 horizon */
UNI0:   .half 0, 0, 0, 0, 0, 0, 0, 0
    /* e0:e1 Qd, e2:e3 Qs, e4:e5 U0 (lo, hi), e6:e7 reach + 1 */
UNI1:   .half 0, 0, 0, 0, 0, 0, 0, 0
    /* e0:e1 fog start */
UNI2:   .half 0, 0, 0, 0, 0, 0, 0, 0
CLIP_BASE: .word 0
CLIP_PTR:  .word 0
CLIP_N:    .word 0
    .word 0
    RSPQ_EndSavedState

    /* RDRAM address of the colours in BRIGHT (reloaded with the overlay:
     * BRIGHT does not survive another overlay's turn) */
BRIGHT_ADDR: .word -1
    .align 4
    /* e0 near, e1 band 1, e2 band 2, e3 63, e4 2^14, e5 -1, e6 -B2/16 hi, e7 128 */
KS:     .half 128, 1024, 8192, 63, 16384, -1, -129, 128
KF:     .half F_N, F_L, F_R, F_T, F_B, F_F, F_B1, -32768
    /* rsp_gpu.S's: e0 x's -640/128, e1 x's 640, e4 -2^14, e5 2^14, e7 8 */
KC0:    .half -5, 640, 4, -32, -16384, 16384, 1, 8
    /* e0:e1 614.4 / 128 as 4:52429, e2 -32767 */
KC1:    .half 4, 52429, -32767, 0, 0, 0, 0, 0
    /* per band (b64/gpu.h): A - 2^14 (e0-e2), -B/16 lo (e3-e5), -B/16 hi (e6, e7; band 2 in KS.e6) */
KBND:   .half -11703, 1755, 16400, 0x6DB7, 0x4925, 0xE000, -1, -14
    /* depth normalisation steps: below this high half, times this */
NSTEP:  .half 64, 64, 64, 64, 64, 64, 64, 64
        .half 256, 256, 256, 256, 256, 256, 256, 256
        .half 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024
        .half 16, 16, 16, 16, 16, 16, 16, 16
        .half 4096, 4096, 4096, 4096, 4096, 4096, 4096, 4096
        .half 4, 4, 4, 4, 4, 4, 4, 4
        .half 8192, 8192, 8192, 8192, 8192, 8192, 8192, 8192
        .half 2, 2, 2, 2, 2, 2, 2, 2

    .bss
    .align 4
IN:     .ds.b IN_BYTES
    .align 4
DSU:    .ds.b 4 * 96            /* per block: depth lo, hi, side lo, hi, up lo, hi rows */
SCR:    .ds.b 176               /* stage_b: x, y, z, colour offset, s, t, w hi, lo, 1/w hi, lo, flags rows */
    .align 3
VOUT:   .ds.b VTX_BYTES * MAXV
CLREC:  .ds.b 64
STAGE0: .ds.b STAGE_BYTES
STAGE1: .ds.b STAGE_BYTES
BRIGHT: .ds.b 256
STATS:  .ds.b 64

    .text

    /* Vector registers of stage_a and stage_b (the triangle routine
     * clobbers all of them; nothing is kept across it). */
    #define vone  $v01
    #define vt    $v02
    #define vt2   $v03
    #define vdl   $v04
    #define vdh   $v05
    #define vsl   $v06
    #define vsh   $v07
    #define vul   $v08
    #define vuh   $v09
    #define v8l   $v10
    #define v8h   $v11
    #define vwl   $v12
    #define vwh   $v13
    #define vfl   $v14
    #define vA    $v15
    #define vbl   $v16
    #define vbh   $v17
    #define vlv   $v18
    #define vE    $v19
    #define vm    $v20
    #define vks   $v21
    #define vkf   $v22
    #define vk0   $v23
    #define vk1   $v24
    #define vkb   $v25
    #define vu0   $v26
    #define vu1   $v27
    #define vu2   $v28
    #define vx    $v29

    .func BakeCmd_View
BakeCmd_View:
    sh a0, %lo(UNI0) + 14            # horizon (quarter pixels)
    sra t0, a1, 16
    sh t0, %lo(UNI0) + 0             # c
    sh a1, %lo(UNI0) + 2             # s
    sub t1, zero, a1
    sh t1, %lo(UNI0) + 4             # -s
    sw a2, %lo(UNI1) + 12            # reach + 1
    sw a3, %lo(UNI2) + 0             # fog start
    lw t0, CMD_ADDR(16, 20)
    j RSPQ_Loop
    sh t0, %lo(UNI0) + 12            # fog k
    .endfunc

    .func BakeCmd_Stamp
BakeCmd_Stamp:
    sll s0, a0, 8
    beqz s0, 1f
    mfc0 t0, COP0_DP_CLOCK
    srl s0, 8
    sw t0, %lo(CLREC)
    li s4, %lo(CLREC)
    jal DMAOut
    li t0, 7
1:  j RSPQ_Loop
    nop
    .endfunc

    .func BakeCmd_Stats
BakeCmd_Stats:
    sll s0, a0, 8
    srl s0, 8
    li s4, %lo(STATS)
    jal DMAOut
    li t0, 63
    move s0, a1                      # 64 zero bytes in RDRAM
    li s4, %lo(STATS)
    jal DMAIn
    li t0, 63
    j RSPQ_Loop
    nop
    .endfunc

    /* The clip list: the open one's count to its header, then a new one
     * (its triangles from 16 bytes past the address). */
    .func BakeCmd_Clip
BakeCmd_Clip:
    lw s0, %lo(CLIP_BASE)
    beqz s0, 1f
    li s4, %lo(CLIP_N)
    jal DMAOut
    li t0, 7
1:  sll a0, 8
    srl a0, 8
    sw a0, %lo(CLIP_BASE)
    beqz a0, 2f
    nop
    addiu a0, 16
2:  sw a0, %lo(CLIP_PTR)
    j RSPQ_Loop
    sw zero, %lo(CLIP_N)
    .endfunc

    /* stat_add: STATS[t5] += t6. Clobbers t4. */
stat_add:
    lw t4, %lo(STATS)(t5)
    addu t4, t6
    jr ra
    sw t4, %lo(STATS)(t5)

    /* Registers kept by BakeCmd_Draw across the triangle routine (which
     * clobbers t0-t6, a0-a3, v0, s3 and sp) and stage_b (t0, t1, t9, a2):
     *   s2 triangle, s1 triangles' end, s5 where a culled triangle
     *   continues, s7 mode, s8 (fp) n, k0 the triangle's start clock,
     *   k1 check address, v1 staging, t8 the command's start; the
     *   triangle's vertex indices t7, k0, t9. */
    .func BakeCmd_Draw
BakeCmd_Draw:
    mfc0 t8, COP0_DP_CLOCK
    lw t0, CMD_ADDR(16, 36)          # Qd
    sw t0, %lo(UNI1) + 0
    lw t0, CMD_ADDR(20, 36)          # Qs
    sw t0, %lo(UNI1) + 4
    lw t0, CMD_ADDR(24, 36)          # Rd / 16 << 16 | Rs / 16
    sh t0, %lo(UNI0) + 8
    srl t0, 16
    sh t0, %lo(UNI0) + 6
    lw t0, CMD_ADDR(28, 36)          # U0
    sw t0, %lo(UNI1) + 8
    lw t0, CMD_ADDR(32, 36)          # 2 V
    sh t0, %lo(UNI0) + 10
    srl s7, a1, 16                   # mode: bit 0 check, bits 1-2 the triangle routine's cull (v0), bit 4 cull back faces first, bit 3 flips them
    move k1, a3
    # the colours of the 64 shade levels, when they changed
    lw t1, %lo(BRIGHT_ADDR)
    beq t1, a2, 1f
    sw a2, %lo(BRIGHT_ADDR)
    move s0, a2
    li s4, %lo(BRIGHT)
    jal DMAInAsync
    li t0, 255
1:  sll s0, a0, 8
    srl s0, 8
    li s4, %lo(IN)
    andi t0, a1, 0xFFFF
    jal DMAIn
    addiu t0, -1
    lbu fp, %lo(IN) + 0              # n
    # vertex pass, 8 at a time
    li s0, %lo(IN) + HDR             # block
    li s1, %lo(DSU)
    li s2, %lo(VOUT)
    move s6, fp                      # vertices left
vblock:
    move a0, s0
    jal stage_a
    move a1, s1
    move a0, s1
    addiu a1, s0, 64
    move a2, s2
    sltiu t0, s6, 8
    beqz t0, 1f
    li t9, 8
    move t9, s6
1:  jal stage_b
    nop
    addiu s0, BLOCK
    addiu s1, 96
    addiu s2, 8 * VTX_BYTES
    addiu s6, -8
    bgtz s6, vblock
    nop
    li t5, S_CVERT
    jal clock_add
    move k0, t8
    andi t0, s7, 1
    beqz t0, triangles
    nop
    # check: vertices and view-space rows to RDRAM, no triangles
    move s0, k1
    li s4, %lo(VOUT)
    jal DMAOut
    li t0, VTX_BYTES * MAXV - 1
    addiu s0, k1, VTX_BYTES * MAXV
    li s4, %lo(DSU)
    jal DMAOut
    li t0, 4 * 96 - 1
    j draw_end
    nop

triangles:
    # triangles follow the vertex blocks
    addiu t0, fp, 7
    srl t0, 3
    sll t1, t0, 6
    sll t2, t0, 5
    sll t0, 4
    addu t0, t1
    addu t0, t2                      # blocks * 112
    addiu s2, t0, %lo(IN) + HDR
    lbu t0, %lo(IN) + 1
    sll t1, t0, 1
    addu t0, t1
    addu s1, s2, t0
    li v1, %lo(STAGE0)
    la s5, tri_culled
tri_loop:
    beq s2, s1, tri_done
    lbu t7, 0(s2)
    lbu k0, 1(s2)
    lbu t9, 2(s2)
    sll t0, t7, 3                    # VOUT + 24 i
    sll a1, t7, 4
    addu a1, t0
    addiu a1, %lo(VOUT)
    sll t0, k0, 3
    sll a2, k0, 4
    addu a2, t0
    addiu a2, %lo(VOUT)
    sll t0, t9, 3
    sll a3, t9, 4
    addu a3, t0
    addiu a3, %lo(VOUT)
    lhu t3, 6(a1)
    lhu t4, 6(a2)
    lhu t5, 6(a3)
    and t6, t3, t4
    and t6, t5
    andi t0, t6, F_N | F_L | F_R | F_T | F_B | F_F
    bnez t0, tri_reject
    or t1, t3, t4
    or t1, t5
    andi t0, t1, F_N | F_L | F_R | F_T | F_B
    bnez t0, tri_clip
    xor t0, t1, t6
    andi t0, F_B1 | F_B2
    bnez t0, tri_clip
    andi t2, s7, 16
    beqz t2, 2f
    # back faces: the sign of (P1 - P0) x (P2 - P0) on the screen (mode bit 3 flips it)
    llv $v01.e0, 0,a1
    llv $v02.e0, 0,a2
    llv $v03.e0, 0,a3
    vsub $v02, $v02, $v01
    vsub $v03, $v03, $v01
    vsub $v04, vzero, $v02
    vmudh $v05, $v02, $v03.e1
    vmadh $v05, $v03, $v04.e1
    mfc2 t0, $v05.e0
    andi t2, s7, 8
    beqz t2, 1f
    nop
    sub t0, zero, t0
1:  blez t0, tri_culled
    nop
2:  srl v0, s7, 1
    andi v0, 3
    move s3, v1
    jal RDPQ_Triangle_Send_Async
    li a0, 0xC000 | ((0x08 | 7) << 8)  # triangle with shade, texture, depth
    li t0, %lo(STAGE0)
    li t1, %lo(STAGE1)
    addu t0, t1
    subu v1, t0, v1
    b tri_count
    li t5, S_DRAWN
tri_culled:
    b tri_count
    li t5, S_CULLED
tri_reject:
    b tri_count
    li t5, S_REJECT
    # the clip list: three b64_gpu_vertex_t and the planes crossed
tri_clip:
    srl t1, 8
    andi t1, 0x1F
    sw t1, %lo(CLREC) + 60
    li t2, %lo(CLREC)
    jal crec_load
    move t3, t7
    jal crec_load
    move t3, k0
    jal crec_load
    move t3, t9
    lw s0, %lo(CLIP_PTR)
    beqz s0, 2f
    li s4, %lo(CLREC)
    jal DMAOut
    li t0, 63
    addiu s0, 64
    sw s0, %lo(CLIP_PTR)
    lw t0, %lo(CLIP_N)
    addiu t0, 1
    sw t0, %lo(CLIP_N)
2:  li t5, S_CLIPPED
tri_count:
    jal stat_add
    li t6, 1
    j tri_loop
    addiu s2, 3

tri_done:
    jal RDPQ_Triangle_Send_End
    nop
draw_end:
    li t5, S_CTOTAL
    jal clock_add
    move k0, t8
    j RSPQ_Loop
    nop
    .endfunc

    /* clock_add: STATS[t5] += clock - k0 (24 bits). */
clock_add:
    mfc0 t6, COP0_DP_CLOCK
    subu t6, k0
    sll t6, 8
    j stat_add
    srl t6, 8

    /* crec_load: b64_gpu_vertex_t of vertex t3 at t2 (DSU's view space,
     * IN's s, t, VOUT's colour); t2 += 20. Clobbers t0, t1, t4, t5. */
crec_load:
    srl t0, t3, 3
    sll t1, t0, 6
    sll t0, 5
    addu t0, t1                      # block * 96
    andi t1, t3, 7
    sll t1, 1
    addu t0, t1
    srl t1, t3, 3
    sll t1, 4
    addu t5, t0, t1                  # block * 112 + lane * 2
    lhu t1, %lo(DSU) + 32(t0)        # side
    lh t4, %lo(DSU) + 48(t0)
    sll t4, 16
    or t1, t4
    sw t1, 0(t2)
    lhu t1, %lo(DSU) + 64(t0)        # up
    lh t4, %lo(DSU) + 80(t0)
    sll t4, 16
    or t1, t4
    sw t1, 4(t2)
    lhu t1, %lo(DSU) + 0(t0)         # depth
    lh t4, %lo(DSU) + 16(t0)
    sll t4, 16
    or t1, t4
    sw t1, 8(t2)
    lh t1, %lo(IN) + HDR + 80(t5)    # s
    sh t1, 12(t2)
    lh t1, %lo(IN) + HDR + 96(t5)    # t
    sh t1, 14(t2)
    sll t0, t3, 3
    sll t1, t3, 4
    addu t0, t1
    lw t1, %lo(VOUT) + 8(t0)         # colour
    sw t1, 16(t2)
    jr ra
    addiu t2, 20

    /* The triangle routine jumps here for a triangle it culls (a back
     * face; the clip flags it tests are never set). */
RDPQ_Triangle_Clip:
RDPQ_Triangle_Cull:
    jr s5
    nop

    /* stage_a: the view-space rows (depth, side, up as lo, hi rows) at a1
     * of the 8 vertices of the block at a0 (x, y in map units, z in z
     * units as lo and hi rows), the CPU's integer arithmetic: with the chunk origin's
     * c X + s Y = 2^14 Qd + Rd (X, Y = 16 (origin - camera)),
     *   depth = floor((c 16 (X + 16 x) ...) / 2^14) = Qd + floor((c x + s y + Rd / 16) / 2^10)
     * (Rd mod 16 cannot change the floor: c x + s y is an integer), the
     * CPU passing Rd / 16; side alike with c y - s x; up = U0 - z. */
    .func stage_a
stage_a:
    li t0, %lo(UNI0)
    lqv vu0, 0,t0
    lqv vu1, 16,t0
    lqv vsl, 0,a0                    # x
    lqv vsh, 16,a0                   # y
    lqv vul, 32,a0                   # z lo
    lqv vuh, 48,a0                   # z hi
    vor vone, vzero, K1
    vmudh vt, vsl, vu0.e0
    vmadh vt, vsh, vu0.e1
    vmadh vt, vone, vu0.e3
    vsar vdh, COP2_ACC_HI
    vsar vdl, COP2_ACC_MD
    vmudh vt, vsh, vu0.e0
    vmadh vt, vsl, vu0.e2
    vmadh vt, vone, vu0.e4
    vsar vwh, COP2_ACC_HI
    vsar vwl, COP2_ACC_MD
    vmudn vt, vdl, K64
    vmadh vt, vdh, K64
    vsar vdh, COP2_ACC_HI
    vsar vdl, COP2_ACC_MD
    vmudn vt, vwl, K64
    vmadh vt, vwh, K64
    vsar vwh, COP2_ACC_HI
    vsar vwl, COP2_ACC_MD
    vsubc vt, vul, vu1.e4            # z - U0
    vsub vt2, vuh, vu1.e5
    vaddc vdl, vdl, vu1.e0
    vadd vdh, vdh, vu1.e1
    vsubc vul, vzero, vt
    vsub vuh, vzero, vt2
    vaddc vwl, vwl, vu1.e2
    vadd vwh, vwh, vu1.e3
    sqv vdl, 0,a1
    sqv vdh, 16,a1
    sqv vwl, 32,a1
    sqv vwh, 48,a1
    sqv vul, 64,a1
    jr ra
    sqv vuh, 80,a1
    .endfunc

    /* stage_b: t9 (1..8) vertices from the view-space rows at a0 and the
     * shade, s, t rows at a1: the triangle routine's vertices at a2 (24
     * bytes each; the flags in its clip-flag half). Clobbers t0-t6, t9, a2. */
    .func stage_b
stage_b:
    li t0, %lo(KS)
    lqv vks, 0,t0
    lqv vkf, 16,t0
    lqv vk0, 32,t0
    lqv vk1, 48,t0
    lqv vkb, 64,t0
    li t1, %lo(UNI0)
    lqv vu0, 0,t1
    lqv vu1, 16,t1
    lqv vu2, 32,t1
    lqv vdl, 0,a0
    lqv vdh, 16,a0
    lqv vsl, 32,a0
    lqv vsh, 48,a0
    lqv vul, 64,a0
    lqv vuh, 80,a0
    vor vone, vzero, K1
    # 8 depth; w = depth; the flags, two planes at a time (independent
    # chains interleaved: fewer pipeline stalls)
    vmudn vt, vdl, K8
    vmadh vt, vdh, K8
    vsar v8l, COP2_ACC_LO            # before any other vector op: they all write the accumulator
    vsar v8h, COP2_ACC_MD
    vor vwl, vzero, vdl
    vor vwh, vzero, vdh
    vor vlv, vzero, vks.e0           # 128
    # near: in front when depth - 128 >= 0
    vsubc vt, vdl, vks.e0
    vsub vt2, vdh, vzero
    vor vA, vzero, vkb.e0            # band 0's A and -B/16
    vor vbl, vzero, vkb.e3
    vor vbh, vzero, vkb.e6
    vge vt2, vt2, vzero
    vmrg vfl, vzero, vkf.e0
    vmrg vdl, vdl, vlv               # a safe depth for the projection
    vmrg vdh, vdh, vzero
    # left: side + 8 depth >= 0; right: 8 depth - side >= 0
    vaddc vt, vsl, v8l
    vadd vt2, vsh, v8h
    vsubc vx, v8l, vsl
    vsub vm, v8h, vsh
    vge vt2, vt2, vzero
    vmrg vE, vzero, vkf.e1
    vge vm, vm, vzero
    vmrg vlv, vzero, vkf.e2
    # top: 8 depth - up >= 0; bottom: up + 8 depth >= 0
    vsubc vt, v8l, vul
    vsub vt2, v8h, vuh
    vaddc vx, vul, v8l
    vadd vm, vuh, v8h
    vor vfl, vfl, vE
    vge vt2, vt2, vzero
    vmrg vE, vzero, vkf.e3
    vor vfl, vfl, vlv
    vge vm, vm, vzero
    vmrg vlv, vzero, vkf.e4
    # reach: depth - (reach + 1) < 0; band: depth < 1024
    vsubc vt, vwl, vu1.e6
    vsub vt2, vwh, vu1.e7
    vsubc vx, vwl, vks.e1
    vsub vm, vwh, vzero
    vor vfl, vfl, vE
    vlt vt2, vt2, vzero
    vmrg vE, vzero, vkf.e5
    vor vfl, vfl, vlv
    vlt vm, vm, vzero
    vmrg vlv, vzero, vkf.e6
    vmrg vA, vA, vkb.e1
    vmrg vbl, vbl, vkb.e4
    vmrg vbh, vbh, vkb.e7
    # band: depth < 8192
    vsubc vt, vwl, vks.e2
    vsub vt2, vwh, vzero
    vor vfl, vfl, vE
    vor vfl, vfl, vlv
    vlt vt2, vt2, vzero
    vmrg vE, vzero, vkf.e7
    vmrg vA, vA, vkb.e2
    vmrg vbl, vbl, vkb.e5
    vmrg vbh, vbh, vks.e6
    vor vfl, vfl, vE
    vor vkf, vzero, vbl              # -B/16 kept in vkf (lo), vkb (hi)
    vor vkb, vzero, vbh
    # shade level (render.md 5, 10): (256 shade + max(0, depth V / 2^15 - 128)
    # + 128 + max(0, (depth - fog) k / 2^16)) / 256, held within 0..63
    lqv vm, 0,a1                     # shade
    vmudn vt, vdl, vu0.e5
    vmadh vlv, vdh, vu0.e5           # min(32767, depth 2V / 2^16)
    vmudh vx, vm, K256               # 256 shade
    vsubc vt, vwl, vu2.e0
    vsub vt2, vwh, vu2.e1
    vmudn vt, vt, vu0.e6
    vmadh vt2, vt2, vu0.e6           # (depth - fog) k / 2^16
    vsub vlv, vlv, vks.e7
    vge vlv, vlv, vzero
    vge vt2, vt2, vzero
    vadd vlv, vlv, vx
    vadd vlv, vlv, vks.e7
    vadd vlv, vlv, vt2
    vmudm vlv, vlv, K256             # / 256
    vge vlv, vlv, vzero
    vlt vlv, vlv, vks.e3
    vmudn vlv, vlv, K4               # byte offset of its colour
    # depth to [2^29, 2^30): x 2^7 (side, up x 2^3), then x 2^8, 2^4, 2^2,
    # 2^1 where it is still below; E = 2^(shift - 7)
    vmudn vt, vdl, K128
    vmadh vt, vdh, K128
    vsar vdl, COP2_ACC_LO
    vsar vdh, COP2_ACC_MD
    vmudn vt, vsl, K8
    vmadh vt, vsh, K8
    vsar vsl, COP2_ACC_LO
    vsar vsh, COP2_ACC_MD
    vmudn vt, vul, K8
    vmadh vt, vuh, K8
    vsar vul, COP2_ACC_LO
    vsar vuh, COP2_ACC_MD
    vor vE, vzero, K1
    li t0, %lo(NSTEP)
    li t1, %lo(NSTEP) + 128
1:  lqv vu1, 0,t0
    lqv vu2, 16,t0
    vge vt, vdh, vu1
    vmrg vm, vone, vu2
    vmudn vt, vdl, vm
    vmadh vt, vdh, vm
    vsar vdl, COP2_ACC_LO
    vsar vdh, COP2_ACC_MD
    vmudn vt, vsl, vm
    vmadh vt, vsh, vm
    vsar vsl, COP2_ACC_LO
    vsar vsh, COP2_ACC_MD
    vmudn vt, vul, vm
    vmadh vt, vuh, vm
    vsar vul, COP2_ACC_LO
    vsar vuh, COP2_ACC_MD
    vmudn vt, vE, vm
    addiu t0, 32
    bne t0, t1, 1b
    vsar vE, COP2_ACC_LO
    # rsp_gpu.S's inputs: A_DX = depth' >> 15, A_DN = depth' >> 1
    vmudl vt, vdl, K2
    vmadn vt, vdh, K2
    vsar vt2, COP2_ACC_LO            # A_DX
    vmudl vt, vdl, K32768
    vmadm vt, vdh, K32768
    vsar vdl, COP2_ACC_LO            # A_DN lo
    vsar vdh, COP2_ACC_MD            # A_DN hi
    # y0 = 2^31 / A_DX (rsp_gpu.S project8)
    vrcp  vx.e0, vt2.e0
    vrcph vm.e0, vzero.e0
    vrcp  vx.e1, vt2.e1
    vrcph vm.e1, vzero.e0
    vrcp  vx.e2, vt2.e2
    vrcph vm.e2, vzero.e0
    vrcp  vx.e3, vt2.e3
    vrcph vm.e3, vzero.e0
    vrcp  vx.e4, vt2.e4
    vrcph vm.e4, vzero.e0
    vrcp  vx.e5, vt2.e5
    vrcph vm.e5, vzero.e0
    vrcp  vx.e6, vt2.e6
    vrcph vm.e6, vzero.e0
    vrcp  vx.e7, vt2.e7
    vrcph vm.e7, vzero.e0
    # -F = A_DN y0 / 2^16 - 2^30
    vmudl vt, vdl, vx
    vmadm vt, vdh, vx
    vmadn vt, vdl, vm
    vmadh vt, vdh, vm
    vmadh vt, vone, vk0.e4
    vsar vbl, COP2_ACC_LO
    vsar vbh, COP2_ACC_MD
    # -r1 = -F y0 / 2^16
    vmudl vt, vbl, vx
    vmadm vt, vbh, vx
    vmadn vt, vbl, vm
    vmadh vt, vbh, vm
    vsar vbl, COP2_ACC_LO
    vsar vbh, COP2_ACC_MD
    # -y1 = -r1 >> 13
    vmudn vt, vbl, vk0.e7
    vmadh vt, vbh, vk0.e7
    vsar vx, COP2_ACC_MD
    vsar vm, COP2_ACC_HI
    # F' = 2^30 - A_DN y1 / 2^16
    vmudl vt, vdl, vx
    vmadm vt, vdh, vx
    vmadn vt, vdl, vm
    vmadh vt, vdh, vm
    vmadh vt, vone, vk0.e5
    vsar vbl, COP2_ACC_LO
    vsar vbh, COP2_ACC_MD
    # -r2 = -y1 F' / 2^16 = -2^59 / depth'
    vmudl vt, vx, vbl
    vmadm vt, vm, vbl
    vmadn vt, vx, vbh
    vmadh vt, vm, vbh
    vsar vdl, COP2_ACC_LO            # -r2 lo
    vsar vdh, COP2_ACC_MD            # -r2 hi
    # x: q = side' (-r2) / 2^32; x = 640 - 5 q / 2^16
    vmudl vt, vsl, vdl
    vmadm vt, vsh, vdl
    vmadn vt, vsl, vdh
    vmadh vt, vsh, vdh
    vsar vbl, COP2_ACC_MD
    vsar vbh, COP2_ACC_HI
    vmudn vt, vbl, vk0.e0
    vmadh vt, vbh, vk0.e0
    vmadh vsl, vone, vk0.e1
    vaddc vt, vzero, vzero
    vge vsl, vsl, vk1.e2             # x
    # y: q = up' (-r2) / 2^32; y = horizon + 4.8 q / 2^16
    vmudl vt, vul, vdl
    vmadm vt, vuh, vdl
    vmadn vt, vul, vdh
    vmadh vt, vuh, vdh
    vsar vbl, COP2_ACC_MD
    vsar vbh, COP2_ACC_HI
    vmudl vt, vbl, vk1.e1
    vmadm vt, vbh, vk1.e1
    vmadn vt, vbl, vk1.e0
    vmadh vt, vbh, vk1.e0
    vmadh vsh, vone, vu0.e7
    vaddc vt, vzero, vzero
    vge vsh, vsh, vk1.e2             # y
    # Q = 2^36 / depth = r2 E / 2^16; 1/w = Q / 16 = 2^32 / depth
    vsubc vdl, vzero, vdl
    vsub vdh, vzero, vdh
    vmudl vt, vdl, vE
    vmadm vt, vdh, vE
    vsar vul, COP2_ACC_LO
    vsar vuh, COP2_ACC_MD
    vmudl vt, vul, K4096
    vmadm vt, vuh, K4096
    vsar v8l, COP2_ACC_LO            # 1/w lo
    vsar v8h, COP2_ACC_MD            # 1/w hi
    # z = A - B / depth = A + (-B/16) Q / 2^32, at least 0
    vmudl vt, vkf, vul
    vmadm vt, vkb, vul
    vmadn vt, vkf, vuh
    vmadh vt, vkb, vuh
    vmadh vt, vone, vks.e4
    vmadh vx, vone, vA
    vaddc vt, vzero, vzero
    vge vx, vx, vzero                # z
    lqv vdl, 16,a1                   # s
    lqv vdh, 32,a1                   # t
    vor vfl, vfl, vks.e3             # the triangle routine's reject planes: all inside
    li t0, %lo(SCR)
    sqv vfl, 160,t0
    sqv vsl, 0,t0
    sqv vsh, 16,t0
    sqv vx, 32,t0
    sqv vlv, 48,t0
    sqv vdl, 64,t0
    sqv vdh, 80,t0
    sqv vwh, 96,t0
    sqv vwl, 112,t0
    sqv v8h, 128,t0
    sqv v8l, 144,t0
    # the triangle routine's vertices, a lane at a time
1:  lh t1, 0(t0)
    lh t3, 16(t0)
    lh t4, 32(t0)
    lhu t5, 48(t0)
    sh t1, 0(a2)
    sh t3, 2(a2)
    sh t4, 4(a2)
    lw t6, %lo(BRIGHT)(t5)
    lh t1, 64(t0)
    lh t3, 80(t0)
    lh t4, 96(t0)
    lh t5, 112(t0)
    lhu t2, 160(t0)
    sw t6, 8(a2)
    sh t2, 6(a2)
    sh t1, 12(a2)
    lh t1, 128(t0)
    lh t6, 144(t0)
    sh t3, 14(a2)
    sh t4, 16(a2)
    sh t5, 18(a2)
    sh t1, 20(a2)
    sh t6, 22(a2)
    addiu t9, -1
    addiu t0, 2
    bnez t9, 1b
    addiu a2, VTX_BYTES
    jr ra
    nop
    .endfunc
    #undef vone
    #undef vt
    #undef vt2
    #undef vdl
    #undef vdh
    #undef vsl
    #undef vsh
    #undef vul
    #undef vuh
    #undef v8l
    #undef v8h
    #undef vwl
    #undef vwh
    #undef vfl
    #undef vA
    #undef vbl
    #undef vbh
    #undef vlv
    #undef vE
    #undef vm
    #undef vks
    #undef vkf
    #undef vk0
    #undef vk1
    #undef vkb
    #undef vu0
    #undef vu1
    #undef vu2
    #undef vx

/* libdragon's triangle setup (RDPQ_Triangle_Send_Async, _Send_End), from the SDK. */
#include <rsp_rdpq_tri.inc>
