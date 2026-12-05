/* SPDX-License-Identifier: MIT */
/* Test builds only (plat/n64/rspbench.c): the clipper of the baked
 * static-sector path (architecture D25, gate 1). plat/n64/rsp_bake.S
 * draws the triangles that need no clip and writes the others, in view
 * space with their colours, to a list in RDRAM; this overlay cuts each by
 * the planes its vertices are outside (near plane, guard band) and at the
 * depth band edges (64 and 512 units) it spans (Sutherland-Hodgman), and
 * writes every piece as a polygon record of plat/n64/rsp_gpu.S's batch
 * (one depth band each), which the existing projection path draws.
 *
 * List: 16-byte header (triangle count), then 64 bytes a triangle: three
 * b64_gpu_vertex_t (side, up, depth, s, t, r, g, b, a), the planes crossed
 * (rsp_bake.S's flags, or of the three). Output: 16-byte header (bytes of
 * polygon records), the records. Cut points are made from the edge's end
 * of least depth (then side), so polygons sharing an edge get the same
 * point; s, t and the colour are interpolated along the edge (the colour
 * is linear in depth but where the shade level clamps or the fog starts).
 * Written for build64. */
#include <rsp_queue.inc>

#define CREC      32           /* side, up, depth, s, t, r, g, b as words */
#define CLIP_MAX  10
#define OBUF_BYTES 512
#define REC_MAX   (8 + 20 * CLIP_MAX)

    .data

    RSPQ_BeginOverlayHeader
        RSPQ_DefineCommand ClipCmd_Run, 12   # 0: list, output, counters out
    RSPQ_EndOverlayHeader

    RSPQ_BeginSavedState
    .word 0
    RSPQ_EndSavedState

    .align 4
    /* clip planes: per plane 8 words: xS, mS, xU, mU, kD (shift), xD, e, exact depth (-1: none) */
PLANES:
    .word 0, 0, 0, 0, 0, 0, -128, 128           # 0 near: depth - 128
    .word 0, -1, 0, 0, 3, 0, 0, -1               # 1 left: side + 8 depth
    .word -1, -1, 0, 0, 3, 0, 0, -1              # 2 right: 8 depth - side
    .word 0, 0, -1, -1, 3, 0, 0, -1              # 3 top: 8 depth - up
    .word 0, 0, 0, -1, 3, 0, 0, -1               # 4 bottom: up + 8 depth
    .word 0, 0, 0, 0, 0, 0, -1024, 1024          # 5 depth >= 1024
    .word 0, 0, 0, 0, 0, -1, 1024, 1024          # 6 depth <= 1024
    .word 0, 0, 0, 0, 0, 0, -8192, 8192          # 7 depth >= 8192
    .word 0, 0, 0, 0, 0, -1, 8192, 8192          # 8 depth <= 8192

    .bss
    .align 4
DIFF:   .ds.b 32                /* 2 (B - A): lo row, hi row */
FRAC:   .ds.b 16
HEAD:   .ds.b 16
REMAIN: .ds.b 16
REC:    .ds.b 64
CBUF0:  .ds.b CREC * 12
CBUF1:  .ds.b CREC * 12
CDIST:  .ds.b 4 * 12
OBUF:   .ds.b OBUF_BYTES
    /* 0 cycles, 4 triangles, 8 pieces, 12 vertices out, 16 bytes out, 20 dropped */
STATS:  .ds.b 32

    .text

    /* Registers: s0 triangles left, s1 list read address, s2 polygon,
     * t9 its vertex count, s6 plane, s7 output RDRAM address, k1 OBUF fill
     * position, k0 bytes written, t8 the start clock, fp the counters'
     * RDRAM address, s5 the triangle's planes. */
    .func ClipCmd_Run
ClipCmd_Run:
    mfc0 t8, COP0_DP_CLOCK
    li t0, %lo(STATS)
    sw zero, 8(t0)
    sw zero, 12(t0)
    sw zero, 16(t0)
    sw zero, 20(t0)
    move fp, a2
    addiu s7, a1, 16
    li k1, %lo(OBUF)
    li k0, 0
    lui t0, 0xFF
    ori t0, 0xFFFF
    and s1, a0, t0
    move s0, s1
    li s4, %lo(HEAD)
    jal DMAIn
    li t0, 15
    addiu s1, 16
    lw s0, %lo(HEAD)
    sw s0, %lo(STATS) + 4
    sw s0, %lo(REMAIN)
tri_next:
    lw s0, %lo(REMAIN)
    beqz s0, run_end
    nop
    move s0, s1
    li s4, %lo(REC)
    jal DMAIn
    li t0, 63
    addiu s1, 64
    # three clip records from the list's vertices
    li t2, %lo(REC)
    li t3, %lo(CBUF0)
    li t4, 3
1:  lw t0, 0(t2)
    sw t0, 0(t3)
    lw t0, 4(t2)
    sw t0, 4(t3)
    lw t0, 8(t2)
    sw t0, 8(t3)
    lh t0, 12(t2)
    sw t0, 12(t3)
    lh t0, 14(t2)
    sw t0, 16(t3)
    lbu t0, 16(t2)
    sw t0, 20(t3)
    lbu t0, 17(t2)
    sw t0, 24(t3)
    lbu t0, 18(t2)
    sw t0, 28(t3)
    addiu t2, 20
    addiu t4, -1
    bnez t4, 1b
    addiu t3, CREC
    lw s5, %lo(REC) + 60
    li s2, %lo(CBUF0)
    li t9, 3
    li s6, 0
clip_planes:
    andi t0, s5, 1
    beqz t0, 2f
    nop
    jal clip_poly
    nop
    slti t0, t9, 3
    bnez t0, tri_done
    nop
2:  srl s5, 1
    addiu s6, 1
    slti t0, s6, 5
    bnez t0, clip_planes
    nop
    # the band edges it spans: 1024, then 8192 (planes 5/6, 7/8)
    li s6, 5
clip_bands:
    jal depth_range
    nop
    sll t2, s6, 5
    lw t2, %lo(PLANES) + 28(t2)
    slt t3, t0, t2
    slt t4, t2, t1
    and t3, t4
    beqz t3, 3f
    nop
    sw s2, %lo(CDIST) + 44           # the polygon (clip_poly writes the other buffer)
    sw t9, %lo(CDIST) + 40
    addiu s6, 1
    jal clip_poly                    # depth <= edge: a piece
    nop
    jal emit
    nop
    lw t9, %lo(CDIST) + 40
    lw s2, %lo(CDIST) + 44
    addiu s6, -1
    jal clip_poly                    # depth >= edge: kept
    nop
    slti t0, t9, 3
    bnez t0, tri_done
    nop
3:  addiu s6, 2
    slti t0, s6, 9
    bnez t0, clip_bands
    nop
    jal emit
    nop
tri_done:
    lw s0, %lo(REMAIN)
    addiu s0, -1
    j tri_next
    sw s0, %lo(REMAIN)

run_end:
    jal flush
    nop
    sw k0, %lo(HEAD)
    addiu s0, s7, -16
    subu s0, k0
    li s4, %lo(HEAD)
    jal DMAOut
    li t0, 15
    lw t0, %lo(HEAD) + 0
    sw t0, %lo(STATS) + 16
    mfc0 t1, COP0_DP_CLOCK
    subu t1, t8
    sll t1, 8
    srl t1, 8
    sw t1, %lo(STATS) + 0
    move s0, fp
    li s4, %lo(STATS)
    jal DMAOut
    li t0, 31
    j RSPQ_Loop
    nop
    .endfunc

    /* flush: OBUF to RDRAM at s7. */
flush:
    li t0, %lo(OBUF)
    subu t0, k1, t0
    beqz t0, 1f
    move a3, ra
    addu k0, t0
    move s0, s7
    addu s7, t0
    li s4, %lo(OBUF)
    jal DMAOut
    addiu t0, -1
    li k1, %lo(OBUF)
1:  jr a3
    nop

    /* depth_range: t0, t1 = least and greatest depth of the t9 records at s2. */
depth_range:
    lw t0, 8(s2)
    move t1, t0
    move t2, s2
    move t3, t9
1:  lw t4, 8(t2)
    slt t5, t4, t0
    beqz t5, 2f
    slt t5, t1, t4
    move t0, t4
2:  beqz t5, 3f
    addiu t3, -1
    move t1, t4
3:  bnez t3, 1b
    addiu t2, CREC
    jr ra
    nop

    /* pdist: t0 = plane s6's distance of the record at t2. Clobbers t1, t3, t4. */
pdist:
    sll t4, s6, 5
    lw t0, 0(t2)                     # side
    lw t1, %lo(PLANES) + 0(t4)
    xor t0, t1
    subu t0, t1
    lw t1, %lo(PLANES) + 4(t4)
    and t0, t1
    lw t3, 4(t2)                     # up
    lw t1, %lo(PLANES) + 8(t4)
    xor t3, t1
    subu t3, t1
    lw t1, %lo(PLANES) + 12(t4)
    and t3, t1
    addu t0, t3
    lw t3, 8(t2)                     # depth
    lw t1, %lo(PLANES) + 16(t4)
    sllv t3, t3, t1
    lw t1, %lo(PLANES) + 20(t4)
    xor t3, t1
    subu t3, t1
    addu t0, t3
    lw t1, %lo(PLANES) + 24(t4)
    jr ra
    addu t0, t1

    /* clip_poly: the t9 records at s2 cut by plane s6 (keep distance >= 0)
     * into the other buffer; s2 and t9 then describe the result (more than
     * CLIP_MAX vertices is counted and dropped). Clobbers t0-t6, a0-a3,
     * v0, sp. */
clip_poly:
    move sp, ra
    move t2, s2
    li a0, %lo(CDIST)
    move a1, t9
1:  jal pdist
    addiu a1, -1
    sw t0, 0(a0)
    addiu a0, 4
    bnez a1, 1b
    addiu t2, CREC
    li a2, %lo(CBUF0)
    li t0, %lo(CBUF1)
    addu a2, t0
    subu a2, s2                      # output
    move a3, a2
    li a0, 0
    li a1, CREC
cp_loop:
    sll t0, a0, 2
    lw t5, %lo(CDIST)(t0)            # d(P)
    addiu t1, a0, 1
    bne t1, t9, 1f
    nop
    li t1, 0
1:  sll t0, t1, 2
    lw t6, %lo(CDIST)(t0)            # d(Q)
    sll t2, a0, 5
    addu t2, s2                      # P
    sll t3, t1, 5
    addu t3, s2                      # Q
    bltz t5, 2f
    nop
    li t0, 0                         # P kept
3:  addu t1, t2, t0
    lw t4, 0(t1)
    addu t1, a3, t0
    addiu t0, 4
    bne t0, a1, 3b
    sw t4, 0(t1)
    addiu a3, CREC
2:  xor t0, t5, t6                   # the edge crosses: signs differ
    bgez t0, cp_next
    nop
    jal cut
    nop
cp_next:
    addiu a0, 1
    bne a0, t9, cp_loop
    nop
    subu t9, a3, a2
    srl t9, 5
    slti t0, t9, CLIP_MAX + 1
    bnez t0, 4f
    move s2, a2
    lw t0, %lo(STATS) + 20
    addiu t0, 1
    sw t0, %lo(STATS) + 20
    li t9, 0
4:  jr sp
    nop

    /* cut: the point of edge t2-t3 (distances t5, t6 of opposite signs) on
     * plane s6, appended at a3 (a1 = CREC). Clobbers t0, t1, t4-t6, v0. */
cut:
    lw t0, 8(t2)
    lw t1, 8(t3)
    bne t0, t1, 1f
    slt t4, t1, t0
    lw t0, 0(t2)
    lw t1, 0(t3)
    slt t4, t1, t0
1:  beqz t4, 2f
    nop
    move t0, t2                      # t2 is the end of least depth (A)
    move t2, t3
    move t3, t0
    move t0, t5
    move t5, t6
    move t6, t0
2:  sra t0, t5, 31                   # num = |d(A)|, den = |d(A)| + |d(B)|
    xor t5, t0
    subu t5, t0
    sra t0, t6, 31
    xor t6, t0
    subu t6, t0
    addu t6, t5
    li v0, 0                         # frac = num 2^24 / den
    li t4, 24
3:  sll t5, 1
    sltu t0, t5, t6
    addiu t0, -1
    and t1, t6, t0
    subu t5, t1
    sll v0, 1
    subu v0, t0
    addiu t4, -1
    bnez t4, 3b
    nop
    sll v0, 7                        # 0.31
    sh v0, %lo(FRAC) + 2
    srl v0, 16
    sh v0, %lo(FRAC) + 0
    li t1, 0                         # 2 (B - A) per lane
4:  addu t4, t2, t1
    lw t5, 0(t4)
    addu t4, t3, t1
    lw t6, 0(t4)
    subu t6, t5
    sll t6, 1
    srl t0, t1, 1
    sh t6, %lo(DIFF)(t0)
    srl t6, 16
    sh t6, %lo(DIFF) + 16(t0)
    addiu t1, 4
    bne t1, a1, 4b
    nop
    li t0, %lo(DIFF)
    lqv $v02, 0,t0
    lqv $v03, 16,t0
    lqv $v04, 32,t0                  # FRAC: e0 hi, e1 lo
    vmudl $v05, $v02, $v04.e1
    vmadm $v05, $v03, $v04.e1
    vmadn $v05, $v02, $v04.e0
    vmadh $v05, $v03, $v04.e0
    vsar $v06, COP2_ACC_MD
    vsar $v07, COP2_ACC_HI
    sqv $v06, 0,t0
    sqv $v07, 16,t0
    li t1, 0                         # A + frac (B - A)
5:  srl t0, t1, 1
    lhu t5, %lo(DIFF)(t0)
    lh t6, %lo(DIFF) + 16(t0)
    sll t6, 16
    or t6, t5
    addu t4, t2, t1
    lw t5, 0(t4)
    addu t5, t6
    addu t4, a3, t1
    addiu t1, 4
    bne t1, a1, 5b
    sw t5, 0(t4)
    sll t0, s6, 5                    # the plane's own depth exactly
    lw t0, %lo(PLANES) + 28(t0)
    bltz t0, 6f
    nop
    sw t0, 8(a3)
6:  jr ra
    addiu a3, CREC

    /* emit: the t9 records at s2 (a convex piece within one depth band) as
     * a polygon record of rsp_gpu.S's batch: count and band, the nearest
     * depth, the vertices. */
emit:
    slti t0, t9, 3
    bnez t0, 9f
    move v1, ra
    li t0, %lo(OBUF) + OBUF_BYTES - REC_MAX
    slt t0, t0, k1
    beqz t0, 1f
    nop
    jal flush
    nop
1:  jal depth_range
    nop
    slti t1, t0, 1024                # band of the nearest depth
    xori t1, 1
    slti t2, t0, 8192
    xori t2, 1
    addu t1, t2
    sll t1, 16
    or t1, t9
    sw t1, 0(k1)
    sw t0, 4(k1)
    addiu t4, k1, 8
    move t2, s2
    move t5, t9
2:  lw t0, 0(t2)
    sw t0, 0(t4)
    lw t0, 4(t2)
    sw t0, 4(t4)
    lw t0, 8(t2)
    sw t0, 8(t4)
    lw t0, 12(t2)
    sh t0, 12(t4)
    lw t0, 16(t2)
    sh t0, 14(t4)
    lw t0, 20(t2)
    sb t0, 16(t4)
    lw t0, 24(t2)
    sb t0, 17(t4)
    lw t0, 28(t2)
    sb t0, 18(t4)
    li t0, 255
    sb t0, 19(t4)
    addiu t4, 20
    addiu t5, -1
    bnez t5, 2b
    addiu t2, CREC
    addiu t4, 7
    li t0, ~7
    and k1, t4, t0
    lw t0, %lo(STATS) + 8
    addiu t0, 1
    sw t0, %lo(STATS) + 8
    lw t0, %lo(STATS) + 12
    addu t0, t9
    sw t0, %lo(STATS) + 12
9:  jr v1
    nop
