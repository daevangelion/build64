/* SPDX-License-Identifier: MIT */
/* Test builds only (B64_BAKE=1, engine/render/bake.c): the draw overlay of
 * the baked static-sector prototype (architecture D25, gate 2), measured,
 * not shipped; plat/n64/rsp_bake.S (gate 1, RspBench) less its check
 * mode, clock stamps and clip list, plus per-draw uniforms. A chunk of a
 * sector's baked list (up to 32 vertices as 16-bit offsets from the
 * sector's origin, up to 32 triangles as vertex indices) is read by DMA;
 * the CPU gives per chunk the origin less the camera, already turned by
 * the camera (32-bit, as quotient and remainder of the Q14 product), the
 * live shade, texture offsets (panning) and V of its sub-list, and per
 * view the rotation, reach, fog and viewport (screen scale and offset).
 * Per vertex: the view space position (side, up, depth) with the CPU's
 * integer arithmetic (exact), the planes it is outside, the distance shade
 * and fog level (docs/design/render.md 5, 10) and colour, and the
 * projection of plat/n64/rsp_gpu.S (screen x, y, depth z in the vertex's
 * own depth band; no W normalisation: w = depth, 1/w = 2^32 / depth, the
 * triangle setup normalises per triangle). Per triangle: rejected when all
 * three vertices are outside one plane (near, guard band, reach); counted
 * and dropped when it would need a clip (the CPU sends only sub-lists whose
 * bounds lie within one depth band and the guard band: it never happens);
 * culled when its screen area is not positive (mode bit 3 flips the sign);
 * else handed to libdragon's triangle setup (rsp_rdpq_tri.inc, included
 * from the SDK, not copied). Written for build64; the projection is
 * rsp_gpu.S's.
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
/* A vertex's room: the triangle routine's 24 bytes, padded to 32 so that
 * a vertex is a shift from its index and two quadwords to copy. */
#define VTX_BYTES  32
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
#define S_DRAWS   52

    .data

    RSPQ_BeginOverlayHeader
    /* 32-bit uniforms come with their halves swapped (lo << 16 | hi: the
     * order of the halves in a row) */
        RSPQ_DefineCommand BakeCmd_View,  32   # 0: horizon, c|s, reach + 1, fog start, fog k, x scale hi|lo, y scale hi|lo, x offset
        RSPQ_DefineCommand BakeCmd_Draw,  40   # 1: chunk, bytes|mode, colours, shade, Qd, Qs, Rd/16|Rs/16, U0, 2 V, s|t offsets
        RSPQ_DefineCommand BakeCmd_Stats, 8    # 2: counters to RDRAM, then zeroed (from 64 zero bytes in RDRAM)
    RSPQ_EndOverlayHeader

    RSPQ_BeginSavedState
    /* e0 c, e1 s, e2 -s, e3 Rd, e4 Rs, e5 2 V, e6 fog k, e7 horizon */
UNI0:   .half 0, 0, 0, 0, 0, 0, 0, 0
    /* e0:e1 Qd, e2:e3 Qs, e4:e5 U0 (lo, hi), e6:e7 reach + 1 */
UNI1:   .half 0, 0, 0, 0, 0, 0, 0, 0
    /* e0:e1 fog start, e2 shade, e3 s offset, e4 t offset */
UNI2:   .half 0, 0, 0, 0, 0, 0, 0, 0
    /* rsp_gpu.S's: e0 x scale hi (-640/128 for the whole screen), e1 x
     * offset (640), e4 -2^14, e5 2^14, e7 8; per view (viewports) */
KC0:    .half -5, 640, 4, -32, -16384, 16384, 1, 8
    /* e0:e1 y scale (614.4 / 128 as 4:52429), e2 -32767, e3 x scale lo */
KC1:    .half 4, 52429, -32767, 0, 0, 0, 0, 0
    /* the counters (STATS words): saved state, so that they survive the
     * other overlays' turns between draws */
STATS:  .word 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    RSPQ_EndSavedState

    /* RDRAM address of the colours in BRIGHT (reloaded with the overlay:
     * BRIGHT does not survive another overlay's turn) */
BRIGHT_ADDR: .word -1
    .align 4
    /* e0 near, e1 band 1, e2 band 2, e3 63, e4 2^14, e5 -1, e6 -B2/16 hi, e7 128 */
KS:     .half 128, 1024, 8192, 63, 16384, -1, -129, 128
KF:     .half F_N, F_L, F_R, F_T, F_B, F_F, F_B1, -32768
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
    .align 4
VOUT:   .ds.b VTX_BYTES * MAXV
STAGE0: .ds.b STAGE_BYTES
STAGE1: .ds.b STAGE_BYTES
    .align 4
PTV:    .ds.b 3 * VTX_BYTES     /* point_shift: the triangle's vertices with s, t moved */
BRIGHT: .ds.b 256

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
    lw t0, CMD_ADDR(20, 32)          # x scale hi << 16 | lo
    sh t0, %lo(KC1) + 6
    srl t0, 16
    sh t0, %lo(KC0) + 0
    lw t0, CMD_ADDR(24, 32)          # y scale hi << 16 | lo
    sh t0, %lo(KC1) + 2
    srl t0, 16
    sh t0, %lo(KC1) + 0
    lw t0, CMD_ADDR(28, 32)          # x offset
    sh t0, %lo(KC0) + 2
    lw t0, CMD_ADDR(16, 32)
    j RSPQ_Loop
    sh t0, %lo(UNI0) + 12            # fog k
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
     *   v1 staging, t8 the command's start; the
     *   triangle's vertex indices t7, k0, t9. */
    .func BakeCmd_Draw
BakeCmd_Draw:
    mfc0 t8, COP0_DP_CLOCK
    lw t0, CMD_ADDR(16, 40)          # Qd
    sw t0, %lo(UNI1) + 0
    lw t0, CMD_ADDR(20, 40)          # Qs
    sw t0, %lo(UNI1) + 4
    lw t0, CMD_ADDR(24, 40)          # Rd / 16 << 16 | Rs / 16
    sh t0, %lo(UNI0) + 8
    srl t0, 16
    sh t0, %lo(UNI0) + 6
    lw t0, CMD_ADDR(28, 40)          # U0
    sw t0, %lo(UNI1) + 8
    lw t0, CMD_ADDR(32, 40)          # 2 V
    sh t0, %lo(UNI0) + 10
    lw t0, CMD_ADDR(36, 40)          # s offset << 16 | t offset
    sh t0, %lo(UNI2) + 8
    srl t0, 16
    sh t0, %lo(UNI2) + 6
    sh a3, %lo(UNI2) + 4             # shade
    srl s7, a1, 16                   # mode: bits 1-2 the triangle routine's cull (v0), bit 4 cull back faces first, bit 3 flips them
                                     # bit 5: point sampled (point_shift)
                                     # bit 6: a stand-in's flat colour (no texture)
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
    sll a1, t7, 5                    # VOUT + 32 i
    addiu a1, %lo(VOUT)
    sll a2, k0, 5
    addiu a2, %lo(VOUT)
    sll a3, t9, 5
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
2:  andi t2, s7, 64
    bnez t2, tri_flat
    andi t2, s7, 32
    bnez t2, point_shift
    nop
tri_send:
    srl v0, s7, 1
    andi v0, 3
    move s3, v1
    jal RDPQ_Triangle_Send_Async
    li a0, 0xC000 | ((0x08 | 7) << 8)  # triangle with shade, texture, depth
tri_sent:
    li t0, %lo(STAGE0)
    li t1, %lo(STAGE1)
    addu t0, t1
    subu v1, t0, v1
    b tri_count
    li t5, S_DRAWN
    /* A stand-in's material (no texels: the tile's flat colour, geom.c
     * bind): a triangle with shade and depth only. A textured triangle
     * under its flat combiner samples whatever TMEM and the tile
     * descriptors hold from the material before. */
tri_flat:
    srl v0, s7, 1
    andi v0, 3
    move s3, v1
    jal RDPQ_Triangle_Send_Async
    li a0, 0xC000 | ((0x08 | 5) << 8)  # triangle with shade, depth
    b tri_sent
    nop
tri_culled:
    b tri_count
    li t5, S_CULLED
tri_reject:
    b tri_count
    li t5, S_REJECT
    # a triangle that would need a clip: counted, not drawn (the CPU's
    # bounds test keeps such sub-lists on today's path)
tri_clip:
    li t5, S_CLIPPED
tri_count:
    jal stat_add
    li t6, 1
    j tri_loop
    addiu s2, 3

tri_done:
    jal RDPQ_Triangle_Send_End
    nop
    li t5, S_DRAWS
    jal stat_add
    li t6, 1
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

    /* The triangle routine jumps here for a triangle it culls (a back
     * face; the clip flags it tests are never set). */
RDPQ_Triangle_Clip:
RDPQ_Triangle_Cull:
    jr s5
    nop

    /* point_shift (mode bit 5, a point-sampled material: TEXTURES SHARP):
     * the RDP takes s, t at a pixel's corner, the host at its centre
     * (plat/n64/gpu.c point_poly does the same for the CPU's polygons).
     * The triangle's vertices a1, a2, a3 are copied to PTV with s and t
     * moved by half of (d/dx + d/dy) on the screen, the triangle's affine
     * gradient: with A = P2 - P1, B = P3 - P1 (x, y in quarter pixels; s,
     * t in 1/32 texels) and area = Ax By - Bx Ay, the move is 2 N / area,
     * N = As (By - Bx) + Bs (Ax - Ay) (and alike for t; the same sum gives
     * the area in the x lane). 1 / area: the RSP's reciprocal, 2^31 /
     * area; then (N 2^31 / area) >> 30. The move is cut so that no corner's
     * s, t passes the s10.5 range: a corner held at a limit changes the
     * triangle's gradient (a sliver's move is a gradient of rounding: one
     * texel row along it). A vertex's first quadword holds x, y, z, flags,
     * colour, s, t (s, t in lanes 6, 7). Uses t0, $v01-$v08 and VCC; back
     * to tri_send with a1-a3 the copies. */
point_shift:
    vsub $v08, vzero, vzero          # VCO clear for the vsubs below
    lqv $v01, 0,a1                   # P1
    lqv $v02, 0,a2                   # P2
    lqv $v03, 0,a3                   # P3
    vsub $v04, $v02, $v01            # A
    vsub $v05, $v03, $v01            # B
    vsub $v06, $v05, $v05.e0         # e1: By - Bx
    vsub $v07, $v04, $v04.e0         # e1: Ay - Ax
    vsub $v07, vzero, $v07           # e1: Ax - Ay
    vmudh $v08, $v04, $v06.e1
    vmadh $v08, $v05, $v07.e1
    vsar $v04, COP2_ACC_MD           # e0 area, e6 Ns, e7 Nt: low halves
    vsar $v05, COP2_ACC_HI           # high halves
    vrcph $v08.e0, $v05.e0
    vrcpl $v06.e0, $v04.e0
    vrcph $v08.e0, vzero.e0          # 2^31 / area: $v08 high, $v06 low
    vmudl $v07, $v04, $v06.e0        # (N 2^31 / area) >> 16 = 2^14 x the move
    vmadm $v07, $v05, $v06.e0
    vmadn $v04, $v04, $v08.e0
    vmadh $v05, $v05, $v08.e0
    vmudn $v07, $v04, K4             # >> 14
    vmadh $v07, $v05, K4             # e6, e7: the move of s, t
    vlt $v04, $v01, $v02
    vlt $v04, $v04, $v03             # the least s, t
    vge $v05, $v01, $v02
    vge $v05, $v05, $v03             # the greatest
    vsub $v06, vzero, KM32768        # 32767
    vsub $v05, $v06, $v05            # 32767 - the greatest: the most the move adds
    vor $v06, vzero, KM32768         # -32768
    vsub $v04, $v06, $v04            # -32768 - the least: the most it takes
    vlt $v07, $v07, $v05
    vge $v07, $v07, $v04
    li t0, 0xC0                      # the move in lanes 6, 7 only
    ctc2 t0, COP2_CTRL_VCC
    vmrg $v07, $v07, vzero
    li t0, %lo(PTV)
    vadd $v01, $v01, $v07
    vadd $v02, $v02, $v07
    vadd $v03, $v03, $v07
    sqv $v01, 0,t0
    sqv $v02, 32,t0
    sqv $v03, 64,t0
    lqv $v04, 16,a1                  # w, 1/w
    lqv $v05, 16,a2
    lqv $v06, 16,a3
    sqv $v04, 16,t0
    sqv $v05, 48,t0
    sqv $v06, 80,t0
    move a1, t0
    addiu a2, t0, 32
    j tri_send
    addiu a3, t0, 64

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
    lqv vkb, 32,t0
    li t1, %lo(UNI0)
    lqv vu0, 0,t1
    lqv vu1, 16,t1
    lqv vu2, 32,t1
    lqv vk0, 48,t1                   # KC0, KC1: the view's screen scale
    lqv vk1, 64,t1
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
    vadd vm, vm, vu2.e2              # + the sub-list's live shade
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
    vmudl vt, vbl, vk1.e3            # x scale lo (0 for the whole screen)
    vmadm vt, vbh, vk1.e3
    vmadn vt, vbl, vk0.e0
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
    li t1, %lo(UNI2)                 # + the sub-list's texture offsets (vu2 held NSTEP's rows)
    lqv vu2, 0,t1
    vadd vdl, vdl, vu2.e3
    vadd vdh, vdh, vu2.e4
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
