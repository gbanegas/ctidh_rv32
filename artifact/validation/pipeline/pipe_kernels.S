/* pipe_kernels.S — RV32IM pipeline micro-kernels for the ESP32-C3/C6.
 *
 * Each kernel: uint32_t kern(uint32_t *buf, uint32_t iters)
 * runs <iters> iterations of a body of 16 instructions (plus 2 for the
 * loop) and returns the cycles taken, read from the ESP cycle counter
 * (CSR 0x7E2).  buf must hold 64 words.  Caller-saved registers only.
 */

    .text

.macro KSTART name
    .global \name
    .type \name, @function
    .p2align 2
\name:
    mv    a6, a0                 /* buf */
    li    t0, 3
    li    t1, 5
    li    t2, 7
    li    t3, 11
    li    t4, 13
    li    t5, 17
    li    t6, 19
    li    a2, 23
    li    a3, 29
    li    a4, 31
    li    a5, 37
    csrr  a7, 0x7E2
1:
.endm

.macro KEND name
    addi  a1, a1, -1
    bnez  a1, 1b
    csrr  a0, 0x7E2
    sub   a0, a0, a7
    ret
    .size \name, .-\name
.endm

/* 16 independent adds (no register reused within 4 instructions) */
KSTART k_add_indep
    .rept 4
    add t0, t0, a2
    add t1, t1, a2
    add t2, t2, a2
    add t3, t3, a2
    .endr
KEND k_add_indep

/* 16 dependent adds (each uses the previous result) */
KSTART k_add_dep
    .rept 16
    add t0, t0, a2
    .endr
KEND k_add_dep

/* 16 independent mul */
KSTART k_mul_indep
    .rept 4
    mul t0, a2, a3
    mul t1, a2, a3
    mul t2, a2, a3
    mul t3, a2, a3
    .endr
KEND k_mul_indep

/* 16 independent mulhu */
KSTART k_mulhu_indep
    .rept 4
    mulhu t0, a2, a3
    mulhu t1, a2, a3
    mulhu t2, a2, a3
    mulhu t3, a2, a3
    .endr
KEND k_mulhu_indep

/* 16 dependent mul (chain) */
KSTART k_mul_dep
    .rept 16
    mul t0, t0, a3
    .endr
KEND k_mul_dep

/* 8 x (mul; add using it immediately) */
KSTART k_mul_use0
    .rept 8
    mul t0, a2, a3
    add t1, t1, t0
    .endr
KEND k_mul_use0

/* 8 x (mul, mulhu pair) — as in the limb product */
KSTART k_mul_mulhu
    .rept 8
    mul   t0, a2, a3
    mulhu t1, a2, a3
    .endr
KEND k_mul_mulhu

/* 16 independent loads (different words) */
KSTART k_lw_indep
    .set k, 0
    .rept 16
    lw t0, (4*k)(a6)
    .set k, k+1
    .endr
KEND k_lw_indep

/* 8 x (lw; use immediately) */
KSTART k_lw_use0
    .set k, 0
    .rept 8
    lw  t0, (4*k)(a6)
    add t1, t1, t0
    .set k, k+1
    .endr
KEND k_lw_use0

/* 4 x (lw; independent; independent; use) — load-use distance 3 */
KSTART k_lw_use2
    .set k, 0
    .rept 4
    lw  t0, (4*k)(a6)
    add t2, t2, a2
    add t3, t3, a2
    add t1, t1, t0
    .set k, k+1
    .endr
KEND k_lw_use2

/* 16 stores */
KSTART k_sw
    .set k, 0
    .rept 16
    sw t0, (4*k)(a6)
    .set k, k+1
    .endr
KEND k_sw

/* 16 x sltu (carry idiom) on independent registers */
KSTART k_sltu
    .rept 4
    sltu t0, a2, a3
    sltu t1, a2, a3
    sltu t2, a2, a3
    sltu t3, a2, a3
    .endr
KEND k_sltu

/* the CIOS limb-product step as generated (9 insns), x1 + 7 pad adds */
KSTART k_limb_step
    lw    t1, 0(a6)
    mul   t5, t1, a2
    mulhu t6, t1, a2
    add   t2, t2, t5
    sltu  t1, t2, t5
    add   t6, t6, t1
    add   t2, t2, t0
    sltu  t1, t2, t0
    add   t0, t6, t1
    .rept 7
    add   a4, a4, a5
    .endr
KEND k_limb_step

/* same 9 operations, scheduled: load early, mul/mulhu apart, carries interleaved
   (2 limb products interleaved = 18 insns; we report per 16 so compare x18/16) */
KSTART k_limb_step2
    lw    t1, 0(a6)
    lw    t3, 4(a6)
    mul   t5, t1, a2
    mul   a4, t3, a2
    mulhu t6, t1, a2
    mulhu a5, t3, a2
    add   t2, t2, t5
    add   a3, a3, a4
    sltu  t1, t2, t5
    sltu  t3, a3, a4
    add   t6, t6, t1
    add   a5, a5, t3
    add   t2, t2, t0
    add   a3, a3, t6
    sltu  t1, t2, t0
    sltu  t3, a3, t6
    add   t0, t6, t1
    add   t4, a5, t3
KEND k_limb_step2
