/* SPDX-License-Identifier: MIT */
/* Cart back end, RSP part (docs/design/render.md 6.2): the projection of
 * b64_gpu_vertex_t polygons and their triangles. plat/n64/gpu.c appends
 * the polygons the renderer draws to a batch in RDRAM and queues one
 * command per batch; this overlay reads the batch, projects every vertex
 * with integer arithmetic and hands each triangle of the fan to
 * libdragon's own triangle setup (rsp_rdpq_tri.inc, included from the SDK,
 * not copied), the routine the rdpq overlay's triangle command runs.
 * Written for build64; studied: the rspq overlay rules in the SDK's
 * rsp_queue.inc, the 32-bit multiply idiom of libdragon's
 * src/GL/rsp_gl_pipeline.S.
 *
 * Batch: polygon records, 8-byte aligned, back to back:
 *   word 0: vertex count n (bits 0-7), decal (bit 8), flat (bit 9: a
 *           material with no texels, triangles with shade and depth
 *           only), depth band (16-17)
 *   word 1: nearest depth N (Q4)
 *   n x 20 bytes: b64_gpu_vertex_t (side, up, depth, s, t, r, g, b, a)
 *   padding to 8 bytes
 * or, with n 0, RDP commands sent as they are (a material's loads and
 * colours, texture rectangles: plat/n64/gpu.c raw_open):
 *   word 0: 0 in bits 0-7, the commands' 64-bit words w in bits 16-23
 *   word 1: unused
 *   w x 8 bytes: the commands
 *
 * Per vertex, as plat/n64/gpu.c's single-precision path computed them on
 * the CPU (screen position in quarter pixels, depth bands of b64/gpu.h):
 *   x = 640 + 640 side / depth, y = horizon - 614.4 up / depth, floored,
 *       held within +-32767
 *       (architecture D27, the Expansion Pak's screens: x doubled on a
 *       640-wide screen, the y scale 1024 (614.4 x 5/3) on the 400-row
 *       one: bits 16 and 17 of the batch's horizon word)
 *   z = A - B / depth (the polygon's band; B x 128/127 for a decal), 0..32767
 *   w = 65536 depth / N (at least 65536), 1/w = 65536 N / depth
 * 1/depth: depth is normalised per lane to [2^29, 2^30) (a shift found on
 * the scalar unit), the RSP's reciprocal (9 bits of table) and two
 * Newton-Raphson steps give it to about 2^-29; the numerators carry the
 * same shift, so every quotient keeps 20 or more significant bits. The
 * results are the exact quotients within 0.001 quarter pixel, not the
 * CPU's single-precision roundings: a coordinate within that of a whole
 * quarter pixel can floor the other way. */
#include <rsp_queue.inc>
#include <rdpq_macros.h>

/* Per-lane arrays in SOA, 32 bytes each (16 lanes), at these offsets:
 *   A_DX depth << s >> 15 (the reciprocal's input); A_DN depth << (s-1);
 *   A_S side << (s-4); A_U up << (s-4); A_B B << (s-13); A_N N << s;
 *   A_W depth << (sN-9); O_X, O_Y, O_Z, O_IW, O_R (-2^59 / (depth << s)), O_W. */
#define A_DX   0
#define A_DNI  32
#define A_DNF  64
#define A_SI   96
#define A_SF   128
#define A_UI   160
#define A_UF   192
#define A_BI   224
#define A_BF   256
#define A_NI   288
#define A_NF   320
#define A_WI   352
#define A_WF   384
#define O_X    416
#define O_Y    448
#define O_Z    480
#define O_IWI  512
#define O_IWF  544
#define O_RI   576
#define O_RF   608
#define O_WI   640
#define O_WF   672
#define SOA_ARRAYS 22
#define IN_BYTES   1024   /* largest batch: GPU_BATCH_MAX in plat/n64/gpu.c */
#define VTX_BYTES  24     /* rsp_rdpq_tri.inc's default vertex layout */
#define STAGE_BYTES 0xB0  /* one RDP triangle with shade, texture and depth */

    .data

    RSPQ_BeginOverlayHeader
        RSPQ_DefineCommand GPUCmd_Init,  4    # 0: RDRAM address of the progress word
        RSPQ_DefineCommand GPUCmd_Polys, 16   # 1: batch, bytes, progress value, horizon | sx << 16 | sy << 17
        RSPQ_DefineCommand GPUCmd_Check, 16   # 2: batch, bytes, result address, horizon | sx << 16 | sy << 17 (vertices out, no triangles)
#ifdef B64_RSP_CLOCK
        /* measurement builds only (B64_BAKE_LOG=1): the RDP clock cycles of
         * every Polys and Check command so far to RDRAM (8 bytes: the
         * progress address, the cycles), then zeroed */
        RSPQ_DefineCommand GPUCmd_Clock, 4    # 3: RDRAM address (8 bytes)
#endif
    RSPQ_EndOverlayHeader

    RSPQ_BeginSavedState
PROGRESS_ADDR: .word 0
CLKSUM:
               .word 0
    RSPQ_EndSavedState

    .align 4
    /* e0 x's -640/128, e1 x's 640 (both per batch: XSCALE), e2 z's 4, e3
     * 1/w's -32, e4 -2^14 (-2^30 and w's scale), e5 2^14 (+2^30, and half
     * of z's A), e6 1, e7 8 */
KC0:    .half -5, 640, 4, -32, -16384, 16384, 1, 8
    /* e0:e1 614.4 / 128 as 4:52429 (16.16; per batch: YSCALE), e2 -32767,
     * e3 horizon (per batch), e4 the band's A - 2^14 (per polygon: A
     * reaches 32784) */
KC1:    .half 4, 52429, -32767, 0, 0, 0, 0, 0
    /* project8 loads KC0, KC1 and ONES as one 48-byte block (a1 + 0, 16,
     * 32): ONES stays right after KC1 */
ONES:   .half 1, 1, 1, 1, 1, 1, 1, 1
    /* KC0 e0:e1 by sx, KC1 e0:e1 by sy (1024 / 128 = 8:0) */
XSCALE: .half -5, 640, -10, 1280
YSCALE: .half 4, 52429, 8, 0
BAND_A: .word 4681, 18139, 32784
    /* 16 B and 16 B 128/127 of each band (b64/gpu.h, plat/n64/gpu.c) */
BAND_B: .word 599184, 603902, 14380464, 14493696, 134348800, 135406665

    .bss
    .align 4
IN:     .ds.b IN_BYTES
    /* Per-lane inputs and outputs of up to 16 vertices (two passes of 8),
     * 32-bit values as a high (I) and a low (F) half per lane. */
    .align 4
SOA:    .ds.b 32 * SOA_ARRAYS
    .align 3
VTX:    .ds.b VTX_BYTES * 16
STAGE0: .ds.b STAGE_BYTES
STAGE1: .ds.b STAGE_BYTES
PROG:   .ds.b 8
#ifdef B64_RSP_CLOCK
CLK0:   .ds.b 4
#endif
TRI_CMD: .ds.b 2   /* the polygon's triangle command: shade, depth, texture unless flat */

    .text

    .func GPUCmd_Init
GPUCmd_Init:
    jr ra
    sw a0, %lo(PROGRESS_ADDR)
    .endfunc

#ifdef B64_RSP_CLOCK
    .func GPUCmd_Clock
GPUCmd_Clock:
    sll s0, a0, 8
    srl s0, 8
    li s4, %lo(PROGRESS_ADDR)
    jal DMAOut
    li t0, 7
    j RSPQ_Loop
    sw zero, %lo(CLKSUM)
    .endfunc
#endif

    /* Registers kept across the triangle routine (which clobbers t0-t6,
     * a0-a3, v0, s3) and the DMA helpers (t2, at):
     *   s1 record, s2 batch end, s5 N, s7 progress value, s8 (= fp) n,
     *   k1 result address (check; 0 draws), k0 sN, t9 B, t7 jN.
     * sp is the SDK's second return address (ra2). */
    .func GPUCmd_Check
GPUCmd_Check:
    j polys
    move k1, a2                  # non-zero: check mode
    .endfunc

    .func GPUCmd_Polys
GPUCmd_Polys:
    move k1, zero
polys:
#ifdef B64_RSP_CLOCK
    mfc0 t0, COP0_DP_CLOCK
    sw t0, %lo(CLK0)
#endif
    move s7, a2
    sh a3, %lo(KC1) + 6          # horizon
    srl t0, a3, 14               # sx at bit 2, sy at bit 3
    andi t1, t0, 4
    lw t1, %lo(XSCALE)(t1)
    sw t1, %lo(KC0) + 0          # x scale, x centre
    andi t1, t0, 8
    srl t1, 1
    lw t1, %lo(YSCALE)(t1)
    sw t1, %lo(KC1) + 0          # y scale
    move s2, a1
    lui t0, 0xFF
    ori t0, 0xFFFF
    and s0, a0, t0
    li s4, %lo(IN)
    li t1, 0
    jal DMAIn
    addiu t0, s2, -1
    li s1, %lo(IN)
    bnez k1, poly_next
    addu s2, s1, s2
    # report the batch read: its space in the ring may be reused
    sw s7, %lo(PROG)
    lw s0, %lo(PROGRESS_ADDR)
    li s4, %lo(PROG)
    jal DMAOutAsync
    li t0, 7
    j poly_next
    nop

poly_loop:
    lw t0, 0(s1)
    lw s5, 4(s1)
    andi s8, t0, 0xFF
    beqz s8, poly_raw
    # flat (bit 9, 0x200): the triangle command without its texture bit
    # (0x200 in RDPQ_CMD_TRI's form): under the flat combiner a textured
    # triangle samples whatever TMEM holds
    andi t1, t0, 0x200
    li t2, 0xC000 | ((0x08 | 7) << 8)
    subu t2, t1
    sh t2, %lo(TRI_CMD)
    # band: A into KC1.e4, B into t9
    srl t1, t0, 16
    andi t1, 3
    sll t2, t1, 2
    lw t3, %lo(BAND_A)(t2)
    sll t2, t1, 3
    srl t4, t0, 6
    andi t4, 4                   # decal: the second word of the band's pair
    addu t2, t4
    lw t9, %lo(BAND_B)(t2)
    addiu t3, -16384
    sh t3, %lo(KC1) + 8
    # sN, the nearest depth's shift
    move t4, s5
    jal norm
    nop
    move k0, t3
    # per vertex: shifts and the per-lane inputs
    addiu v1, s1, 8              # vertex
    li t8, 0                     # lane * 2
    li t7, -1                    # lane of the nearest depth
vert_loop:
    lw t4, 8(v1)                 # depth
    bgez t7, 1f
    nop
    bne t4, s5, 1f
    nop
    srl t7, t8, 1
1:  jal norm
    move t6, t4                  # depth kept in t6
    # t3 = s, t4 = depth << s
    srl t0, t4, 15
    sh t0, %lo(SOA)+A_DX(t8)
    srl t0, t4, 1
    sh t0, %lo(SOA)+A_DNF(t8)
    srl t0, 16
    sh t0, %lo(SOA)+A_DNI(t8)
    # side << (s - 4), saturated
    lw t0, 0(v1)
    jal sat_shl
    addiu t1, t3, -4
    sh t0, %lo(SOA)+A_SF(t8)
    srl t0, 16
    sh t0, %lo(SOA)+A_SI(t8)
    # up << (s - 4), saturated
    lw t0, 4(v1)
    jal sat_shl
    addiu t1, t3, -4
    sh t0, %lo(SOA)+A_UF(t8)
    srl t0, 16
    sh t0, %lo(SOA)+A_UI(t8)
    # B << (s - 13) (B >> (13 - s) for a far vertex)
    addiu t1, t3, -13
    bltz t1, 2f
    sllv t0, t9, t1
    b 3f
    nop
2:  sub t1, zero, t1
    srlv t0, t9, t1
3:  sh t0, %lo(SOA)+A_BF(t8)
    srl t0, 16
    sh t0, %lo(SOA)+A_BI(t8)
    # N << s
    sllv t0, s5, t3
    sh t0, %lo(SOA)+A_NF(t8)
    srl t0, 16
    sh t0, %lo(SOA)+A_NI(t8)
    # depth << (sN - 9), saturated (depth >> (9 - sN) for a far polygon)
    addiu t1, k0, -9
    bltz t1, 4f
    move t0, t6
    jal sat_shl
    nop
    b 5f
    nop
4:  sub t1, zero, t1
    srlv t0, t6, t1
5:  sh t0, %lo(SOA)+A_WF(t8)
    srl t0, 16
    sh t0, %lo(SOA)+A_WI(t8)
    addiu t8, 2
    sll t0, s8, 1
    bne t8, t0, vert_loop
    addiu v1, 20

    # vector part: lanes 0-7, then 8-15
    jal project8
    li t8, 0
    sltiu t0, s8, 9
    bnez t0, 6f
    nop
    jal project8
    li t8, 16
6:  # w from the nearest lane's reciprocal
    sll t0, t7, 1
    addiu t0, %lo(SOA) + O_RI
    lsv $v20.e0, 0,t0
    lsv $v21.e0, O_RF - O_RI,t0
    jal project_w
    li t8, 0
    sltiu t0, s8, 9
    bnez t0, 7f
    nop
    jal project_w
    li t8, 16
7:
    # the triangle routine's vertices
    addiu v1, s1, 8
    li t8, 0                     # lane * 2
    li t6, %lo(VTX)
8:  lh t0, %lo(SOA)+O_X(t8)
    sh t0, 0(t6)
    lh t0, %lo(SOA)+O_Y(t8)
    sh t0, 2(t6)
    lh t0, %lo(SOA)+O_Z(t8)
    sh t0, 4(t6)
    li t0, 0x00FF                # no clip planes crossed, inside every trivial-reject plane
    sh t0, 6(t6)
    lw t0, 16(v1)                # r, g, b, a
    sw t0, 8(t6)
    lw t0, 12(v1)                # s, t
    sw t0, 12(t6)
    lh t0, %lo(SOA)+O_WI(t8)
    sh t0, 16(t6)
    lh t0, %lo(SOA)+O_WF(t8)
    sh t0, 18(t6)
    lh t0, %lo(SOA)+O_IWI(t8)
    sh t0, 20(t6)
    lh t0, %lo(SOA)+O_IWF(t8)
    sh t0, 22(t6)
    addiu t6, VTX_BYTES
    addiu t8, 2
    sll t0, s8, 1
    bne t8, t0, 8b
    addiu v1, 20

    beqz k1, draw
    nop
    # check: the vertices to RDRAM, no triangles
    move s0, k1
    li s4, %lo(VTX)
    # t0 = n * 24 - 1
    sll t1, s8, 4
    sll t2, s8, 3
    addu t0, t1, t2
    addu k1, k1, t0
    li t1, 0
    jal DMAOut
    addiu t0, -1
    j poly_advance
    nop

draw:
    # A fan as plat/n64/gpu.c sent it to rdpq: corner 0 in slot 0, the
    # others alternate between slots 1 and 2; each triangle is (slot 0,
    # slot 1, slot 2), so the triangle routine sees the same vertex order.
    li s4, %lo(VTX) + VTX_BYTES        # slot 1
    li s6, %lo(VTX) + 2 * VTX_BYTES    # slot 2
    li t7, 2                           # vertex index
    li t8, %lo(VTX) + 2 * VTX_BYTES    # vertex t7
    li v1, %lo(STAGE0)                 # the triangle's staging buffer
tri_loop:
    andi t0, t7, 1
    beqz t0, 1f
    nop
    b 2f
    move s4, t8                        # odd: slot 1
1:  move s6, t8                        # even: slot 2
2:  li a1, %lo(VTX)
    move a2, s4
    move a3, s6
    li v0, 2                           # no culling
    move s3, v1
    jal RDPQ_Triangle_Send_Async
    lhu a0, %lo(TRI_CMD)               # RDPQ_CMD_TRI with shade, depth, and texture unless flat
    # the other staging buffer: this one's DMA may still run
    li t0, %lo(STAGE0)
    li t1, %lo(STAGE1)
    addu t0, t1
    subu v1, t0, v1
    addiu t7, 1
    bne t7, s8, tri_loop
    addiu t8, VTX_BYTES
    jal RDPQ_Triangle_Send_End
    nop
poly_advance:
    # the next record: 8 + 20 n bytes, rounded up to 8
    sll t0, s8, 4
    sll t1, s8, 2
    addu t0, t1
    addiu t0, 15
    andi t0, 0xFFF8
    addu s1, t0
poly_next:
    sltu t0, s1, s2
    bnez t0, poly_loop
    nop
#ifdef B64_RSP_CLOCK
    mfc0 t0, COP0_DP_CLOCK
    lw t1, %lo(CLK0)
    subu t0, t1
    sll t0, 8
    srl t0, 8
    lw t1, %lo(CLKSUM)
    addu t1, t0
    sw t1, %lo(CLKSUM)
#endif
    j RSPQ_Loop
    nop
    .endfunc

    /* A raw record (n 0): its commands to the RDP; none in check mode. */
poly_raw:
    srl s3, t0, 13
    andi s3, 0x7F8               # w x 8 bytes
    addiu s4, s1, 8
    addu s3, s4
    bnez k1, poly_next
    move s1, s3                  # the next record
    jal rdp_send
    nop
    j poly_next
    nop

    /* rdp_send: DMEM s4 .. s3 appended to the RDP's dynamic buffer, which
     * then runs it; a full buffer switches to the other one first (the
     * rdpq overlay's send, studied in the SDK's rsp_rdpq.inc RDPQ_Send:
     * the same buffers, sentinel and continuations). Clobbers t0-t5, t7,
     * a0-a2, s0. */
    .func rdp_send
rdp_send:
    move ra2, ra
    subu t7, s3, s4
    lw s0, %lo(RDPQ_CURRENT)
    sll s0, 8
    srl s0, 8
    lw a2, %lo(RDPQ_SENTINEL)
    subu a2, t7
    bge a2, s0, 2f
    li t5, RSPQCmd_RdpAppendBuffer
    # no room: wait until the RDP holds at most one pending buffer (and no
    # SYNC_FULL runs), then the other dynamic buffer
    lbu t3, %lo(RDPQ_SYNCFULL_ONGOING)
    ori t3, DP_STATUS_END_VALID
1:  mfc0 t0, COP0_DP_STATUS
    and t0, t3
    bnez t0, 1b
    nop
    lw s0, %lo(RDPQ_DYNAMIC_BUFFERS) + 4
    lw t1, %lo(RDPQ_DYNAMIC_BUFFERS) + 0
    sw s0, %lo(RDPQ_DYNAMIC_BUFFERS) + 0
    sw t1, %lo(RDPQ_DYNAMIC_BUFFERS) + 4
    add a2, s0, RDPQ_DYNAMIC_BUFFER_SIZE
    move a1, s0
    li t5, RSPQCmd_RdpSetBuffer
2:  addiu t0, t7, -1
    jal DMAOut
    addu a0, s0, t7
    jr t5
    move ra, ra2
    .endfunc

    /* Every triangle of a polygon the renderer clipped lies on the
     * screen's guard band and has its trivial-reject flags set: the
     * triangle routine never takes these, but it needs the labels. */
RDPQ_Triangle_Clip:
RDPQ_Triangle_Cull:
    jr ra
    nop

    /* project8: lanes t8/2 .. t8/2 + 7. x, y, z, 1/w and the negated
     * reciprocal (for w) to the O_ arrays. Every 32-bit product is the
     * four partial products (lo x lo, hi x lo, lo x hi, hi x hi) in the
     * 48-bit accumulator, read back with vsar. */
    .func project8
project8:
    addiu a0, t8, %lo(SOA)
    li a1, %lo(KC0)
    #define vdx   $v01
    #define vdni  $v02
    #define vdnf  $v03
    #define vy0i  $v04
    #define vy0f  $v05
    #define vt    $v06
    #define vff   $v07
    #define vfi   $v08
    #define vrf   $v09
    #define vri   $v10
    #define vy1f  $v11
    #define vy1i  $v12
    #define vai   $v13
    #define vaf   $v14
    #define vqf   $v15
    #define vqi   $v16
    #define vout  $v17
    #define vk1   $v28
    #define vk0   $v29
    #define vone  $v27
    lqv vdx,  A_DX,a0
    lqv vdni, A_DNI,a0
    lqv vdnf, A_DNF,a0
    lqv vk0,  0,a1
    lqv vk1,  16,a1
    lqv vone, 32,a1
    # y0 = 2^31 / (depth << s >> 15) = 2^16 rho, rho = 2^30 / (depth << s)
    vrcp  vy0f.e0, vdx.e0
    vrcph vy0i.e0, vzero.e0
    vrcp  vy0f.e1, vdx.e1
    vrcph vy0i.e1, vzero.e0
    vrcp  vy0f.e2, vdx.e2
    vrcph vy0i.e2, vzero.e0
    vrcp  vy0f.e3, vdx.e3
    vrcph vy0i.e3, vzero.e0
    vrcp  vy0f.e4, vdx.e4
    vrcph vy0i.e4, vzero.e0
    vrcp  vy0f.e5, vdx.e5
    vrcph vy0i.e5, vzero.e0
    vrcp  vy0f.e6, vdx.e6
    vrcph vy0i.e6, vzero.e0
    vrcp  vy0f.e7, vdx.e7
    vrcph vy0i.e7, vzero.e0
    # -F = (depth << (s-1)) y0 / 2^16 - 2^30: F = (2 - delta rho0) 2^29
    vmudl vt, vdnf, vy0f
    vmadm vt, vdni, vy0f
    vmadn vt, vdnf, vy0i
    vmadh vt, vdni, vy0i
    vmadh vt, vone, vk0.e4
    vsar vff, COP2_ACC_LO
    vsar vfi, COP2_ACC_MD
    # -r1 = -F y0 / 2^16 = -rho1 2^29
    vmudl vt, vff, vy0f
    vmadm vt, vfi, vy0f
    vmadn vt, vff, vy0i
    vmadh vt, vfi, vy0i
    vsar vrf, COP2_ACC_LO
    vsar vri, COP2_ACC_MD
    # -y1 = -r1 >> 13 = -rho1 2^16
    vmudn vt, vrf, vk0.e7
    vmadh vt, vri, vk0.e7
    vsar vy1f, COP2_ACC_MD
    vsar vy1i, COP2_ACC_HI
    # F' = 2^30 - (depth << (s-1)) y1 / 2^16 = (2 - delta rho1) 2^29
    vmudl vt, vdnf, vy1f
    vmadm vt, vdni, vy1f
    vmadn vt, vdnf, vy1i
    vmadh vt, vdni, vy1i
    vmadh vt, vone, vk0.e5
    vsar vff, COP2_ACC_LO
    vsar vfi, COP2_ACC_MD
    # -r2 = -y1 F' / 2^16 = -rho2 2^29 = -2^59 / (depth << s)
    vmudl vt, vy1f, vff
    vmadm vt, vy1i, vff
    vmadn vt, vy1f, vfi
    vmadh vt, vy1i, vfi
    vsar vrf, COP2_ACC_LO
    vsar vri, COP2_ACC_MD
    sqv vrf, O_RF,a0
    sqv vri, O_RI,a0
    # x: q = (side << (s-4)) (-r2) / 2^32 = -2^23 side / depth;
    # x 2^16 = 640 2^16 - 5 q, floored and held by the accumulator's clamp
    lqv vai, A_SI,a0
    lqv vaf, A_SF,a0
    vmudl vt, vaf, vrf
    vmadm vt, vai, vrf
    vmadn vt, vaf, vri
    vmadh vt, vai, vri
    vsar vqf, COP2_ACC_MD
    vsar vqi, COP2_ACC_HI
    vmudn vt, vqf, vk0.e0
    vmadh vt, vqi, vk0.e0
    vmadh vout, vone, vk0.e1
    vaddc vt, vzero, vzero
    vge vout, vout, vk1.e2
    sqv vout, O_X,a0
    # y: q = (up << (s-4)) (-r2) / 2^32 = -2^23 up / depth;
    # y 2^16 = horizon 2^16 + 4.8 q
    lqv vai, A_UI,a0
    lqv vaf, A_UF,a0
    vmudl vt, vaf, vrf
    vmadm vt, vai, vrf
    vmadn vt, vaf, vri
    vmadh vt, vai, vri
    vsar vqf, COP2_ACC_MD
    vsar vqi, COP2_ACC_HI
    vmudl vt, vqf, vk1.e1
    vmadm vt, vqi, vk1.e1
    vmadn vt, vqf, vk1.e0
    vmadh vt, vqi, vk1.e0
    vmadh vout, vone, vk1.e3
    vaddc vt, vzero, vzero
    vge vout, vout, vk1.e2
    sqv vout, O_Y,a0
    # z: q = (B << (s-13)) (-r2) / 2^32 = -2^14 B / depth;
    # z 2^16 = A 2^16 + 4 q, at least 0
    lqv vai, A_BI,a0
    lqv vaf, A_BF,a0
    vmudl vt, vaf, vrf
    vmadm vt, vai, vrf
    vmadn vt, vaf, vri
    vmadh vt, vai, vri
    vsar vqf, COP2_ACC_MD
    vsar vqi, COP2_ACC_HI
    vmudn vt, vqf, vk0.e2
    vmadh vt, vqi, vk0.e2
    vmadh vt, vone, vk0.e5
    vmadh vout, vone, vk1.e4
    vaddc vt, vzero, vzero
    vge vout, vout, vzero
    sqv vout, O_Z,a0
    # 1/w: q = (N << s) (-r2) / 2^32 = -2^27 N / depth; 1/w = -32 q / 2^16
    lqv vai, A_NI,a0
    lqv vaf, A_NF,a0
    vmudl vt, vaf, vrf
    vmadm vt, vai, vrf
    vmadn vt, vaf, vri
    vmadh vt, vai, vri
    vsar vqf, COP2_ACC_MD
    vsar vqi, COP2_ACC_HI
    vmudn vt, vqf, vk0.e3
    vmadh vt, vqi, vk0.e3
    vsar vqf, COP2_ACC_MD
    vsar vqi, COP2_ACC_HI
    sqv vqf, O_IWF,a0
    jr ra
    sqv vqi, O_IWI,a0
    .endfunc

    /* project_w: w of lanes t8/2 .. t8/2 + 7 from the nearest depth's
     * negated reciprocal in $v20.e0 (high), $v21.e0 (low): q = (depth <<
     * (sN-9)) (-2^59 / (N << sN)) / 2^32 = -2^18 depth / N, w = -2^14 q /
     * 2^16, at least 65536. Uses project8's constants (still loaded). */
    .func project_w
project_w:
    addiu a0, t8, %lo(SOA)
    lqv vai, A_WI,a0
    lqv vaf, A_WF,a0
    vmudl vt, vaf, $v21.e0
    vmadm vt, vai, $v21.e0
    vmadn vt, vaf, $v20.e0
    vmadh vt, vai, $v20.e0
    vsar vqf, COP2_ACC_MD
    vsar vqi, COP2_ACC_HI
    vmudn vt, vqf, vk0.e4
    vmadh vt, vqi, vk0.e4
    vsar vqf, COP2_ACC_MD
    vsar vqi, COP2_ACC_HI
    vaddc vt, vzero, vzero
    vge vqi, vqi, vone
    vmrg vqf, vqf, vzero
    sqv vqf, O_WF,a0
    jr ra
    sqv vqi, O_WI,a0
    .endfunc
    #undef vdx
    #undef vdni
    #undef vdnf
    #undef vy0i
    #undef vy0f
    #undef vt
    #undef vff
    #undef vfi
    #undef vrf
    #undef vri
    #undef vy1f
    #undef vy1i
    #undef vai
    #undef vaf
    #undef vqf
    #undef vqi
    #undef vout
    #undef vk1
    #undef vk0
    #undef vone

    /* norm: t3 = s, t4 = x << s with x << s in [2^29, 2^30), for x in
     * [1, 2^23) (larger depths are clamped first). Clobbers t5. */
    .func norm
norm:
    lui t5, 0x80
    sltu t5, t4, t5
    bnez t5, 1f
    li t3, 0
    lui t4, 0x7F
    ori t4, 0xFFFF
1:  srl t5, t4, 14
    bnez t5, 2f
    nop
    sll t4, 15
    addiu t3, 15
2:  srl t5, t4, 22
    bnez t5, 3f
    nop
    sll t4, 8
    addiu t3, 8
3:  srl t5, t4, 26
    bnez t5, 4f
    nop
    sll t4, 4
    addiu t3, 4
4:  srl t5, t4, 28
    bnez t5, 5f
    nop
    sll t4, 2
    addiu t3, 2
5:  srl t5, t4, 29
    bnez t5, 6f
    nop
    sll t4, 1
    addiu t3, 1
6:  jr ra
    nop
    .endfunc

    /* sat_shl: t0 = t0 << t1 (t1 >= 0), held within the int32 range.
     * Clobbers t2, t5. */
    .func sat_shl
sat_shl:
    sllv t2, t0, t1
    srav t5, t2, t1
    beq t5, t0, 1f
    sra t5, t0, 31
    lui t2, 0x7FFF
    ori t2, 0xFFFF
    xor t2, t5
1:  jr ra
    move t0, t2
    .endfunc

/* libdragon's triangle setup (RDPQ_Triangle_Send_Async, _Send_End), from the SDK. */
#include <rsp_rdpq_tri.inc>
