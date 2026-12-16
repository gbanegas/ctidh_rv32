/*
 * test_rsa_phases.c — ESP32-C3 RSA accelerator: where the time of one
 * Montgomery product goes, and how much CPU work could overlap it.
 *
 * Build against the assembly back end (CTIDH_HWMUL=0): this program drives
 * the peripheral itself, with the register sequence of fp_esp32c3_rsa.c,
 * and checks every result against the software fp_mul3.
 *
 *   phases   per call: write X, Y, Z | clear + start | poll until done |
 *            clear + read Z, in cycles (min / mean / max)
 *   overlap  start, run k software fp_add3 (or an ALU loop), then poll:
 *            cycles from start to done against the length of the work
 *   window   start, wait d cycles, overwrite X (Y, Z) with another
 *            element, poll: does the result use the old or the new value?
 *   rb       which values the operand memories hold after such an
 *            overwrite (on the C3: the old ones; writes are dropped while
 *            the peripheral is busy)
 *   var      cycles per call for the driver's sequence and with R mod p
 *            kept in Y between calls (only X and Z written)
 *
 * Output lines are prefixed "ph", "ov", "win", "rb", "var"; it ends with
 * "RESULT: PASS" if every product that was not disturbed on purpose
 * matched the software.
 */

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#include "hal.h"
#include "fp.h"
#include "fp_const.h"

#if !defined(ESP32C3)
#error "test_rsa_phases is for PLATFORM=esp32c3"
#endif

#define N UINTBIG_LIMBS
#define REG32(a) (*(volatile uint32_t *)(a))
#define RSA_BASE              0x6003C000UL
#define RSA_MEM_M             (RSA_BASE + 0x000)
#define RSA_MEM_Z             (RSA_BASE + 0x200)
#define RSA_MEM_Y             (RSA_BASE + 0x400)
#define RSA_MEM_X             (RSA_BASE + 0x600)
#define RSA_M_DASH            (RSA_BASE + 0x800)
#define RSA_LENGTH            (RSA_BASE + 0x804)
#define RSA_QUERY_CLEAN       (RSA_BASE + 0x808)
#define RSA_MOD_MULT_START    (RSA_BASE + 0x810)
#define RSA_QUERY_INTERRUPT   (RSA_BASE + 0x818)
#define RSA_CLEAR_INTERRUPT   (RSA_BASE + 0x81C)
#define RSA_CONSTANT_TIME     (RSA_BASE + 0x820)
#define RSA_SEARCH_ENABLE     (RSA_BASE + 0x824)
#define RSA_INTERRUPT_ENA     (RSA_BASE + 0x82C)
#define SYSTEM_PERIP_CLK_EN1  0x600C0014UL
#define SYSTEM_PERIP_RST_EN1  0x600C001CUL
#define SYSTEM_RSA_PD_CTRL    0x600C0038UL

#define NOW() ({ uint32_t _c; __asm__ volatile ("csrr %0, 0x7E2" : "=r"(_c) :: "memory"); _c; })

static char buf[200];
static void pf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    hal_send_str(buf);
}

static const uint32_t pl[N] = CTIDH_P;

static void rsa_init(void)
{
    REG32(SYSTEM_PERIP_CLK_EN1) |= (1u << 3);
    REG32(SYSTEM_PERIP_RST_EN1) |= (1u << 3);
    REG32(SYSTEM_PERIP_RST_EN1) &= ~((1u << 3) | (1u << 4));
    REG32(SYSTEM_RSA_PD_CTRL) &= ~1u;
    while (REG32(RSA_QUERY_CLEAN) == 0) { }
    REG32(RSA_INTERRUPT_ENA) = 0;
    REG32(RSA_CONSTANT_TIME) = 1;
    REG32(RSA_SEARCH_ENABLE) = 0;
    REG32(RSA_LENGTH) = N - 1;
    REG32(RSA_M_DASH) = CTIDH_INV_MIN_P_MOD_2_32;
    for (int i = 0; i < N; i++)
        REG32(RSA_MEM_M + 4u * (uint32_t)i) = pl[i];
}

/* ---- random field elements (not secret; xorshift) ------------------- */
static uint32_t rs = 0x12345678u;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static void rnd_fp(fp *a)
{
    for (int i = 0; i < N; i++) a->x.c[i] = rnd();
    a->x.c[N - 1] %= pl[N - 1];          /* < p: top word below p's */
}

/* reference: the peripheral computes X*Y*Z*R^-2 */
static void ref(fp *out, const fp *x, const fp *y, const fp *z)
{
    fp t;
    fp_mul3(&t, x, y);
    fp_mul3(out, &t, z);
}

static void write_block(uint32_t base, const fp *v)
{
    for (int i = 0; i < N; i++) REG32(base + 4u * (uint32_t)i) = v->x.c[i];
}

static int eq(const uint32_t *a, const fp *b) { return memcmp(a, b->x.c, 4 * N) == 0; }

/* ---- statistics ------------------------------------------------------ */
typedef struct { uint32_t n, min, max; uint64_t sum; } st_t;
static void st_add(st_t *s, uint32_t v)
{
    if (s->n == 0 || v < s->min) s->min = v;
    if (v > s->max) s->max = v;
    s->sum += v; s->n++;
}
static void st_pr(const char *pre, const char *name, const st_t *s)
{
    uint32_t m100 = (uint32_t)((s->sum * 100 + s->n / 2) / s->n);
    pf("%s %-6s min %lu mean %lu.%02lu max %lu", pre, name, (unsigned long)s->min,
       (unsigned long)(m100 / 100), (unsigned long)(m100 % 100), (unsigned long)s->max);
}

static int fails;

/* ---- 1. phases ------------------------------------------------------- */
#define PH_SAMPLES 2000
static void phases(void)
{
    st_t w = {0}, s = {0}, p = {0}, r = {0}, t = {0}, it = {0}, ovh = {0};
    fp a, b, want;
    uint32_t out[N];
    for (int k = 0; k < PH_SAMPLES; k++) {
        uint32_t o0 = NOW(), o1 = NOW();
        st_add(&ovh, o1 - o0);
        rnd_fp(&a); rnd_fp(&b);
        uint32_t c0 = NOW();
        for (int i = 0; i < N; i++) {      /* as in hw_mont */
            REG32(RSA_MEM_X + 4u * (uint32_t)i) = a.x.c[i];
            REG32(RSA_MEM_Y + 4u * (uint32_t)i) = b.x.c[i];
            REG32(RSA_MEM_Z + 4u * (uint32_t)i) = fp_1.x.c[i];
        }
        uint32_t c1 = NOW();
        REG32(RSA_CLEAR_INTERRUPT) = 1;
        REG32(RSA_MOD_MULT_START) = 1;
        uint32_t c2 = NOW();
        uint32_t polls = 0;
        while (REG32(RSA_QUERY_INTERRUPT) == 0) polls++;
        uint32_t c3 = NOW();
        REG32(RSA_CLEAR_INTERRUPT) = 1;
        for (int i = 0; i < N; i++) out[i] = REG32(RSA_MEM_Z + 4u * (uint32_t)i);
        uint32_t c4 = NOW();
        st_add(&w, c1 - c0); st_add(&s, c2 - c1); st_add(&p, c3 - c2);
        st_add(&r, c4 - c3); st_add(&t, c4 - c0); st_add(&it, polls);
        ref(&want, &a, &b, &fp_1);
        if (!eq(out, &want)) fails++;
    }
    pf("ph samples %d limbs %d", PH_SAMPLES, N);
    st_pr("ph", "csr", &ovh);
    st_pr("ph", "write", &w); st_pr("ph", "start", &s); st_pr("ph", "wait", &p);
    st_pr("ph", "read", &r); st_pr("ph", "total", &t); st_pr("ph", "polls", &it);
}

/* ---- 2. overlap ------------------------------------------------------ */
static fp addbuf[4];
static void __attribute__((noinline)) work_add(int k)
{
    for (int i = 0; i < k; i++) fp_add3(&addbuf[i & 3], &addbuf[(i + 1) & 3], &addbuf[(i + 2) & 3]);
}
static void __attribute__((noinline)) work_alu(int k)
{
    uint32_t x = 1;
    for (int i = 0; i < k; i++) { x = x * 1664525u + 1013904223u; __asm__ volatile ("" : "+r"(x)); }
    addbuf[0].x.c[0] ^= x & 0;   /* keep x live */
}

static void overlap(const char *name, void (*work)(int), int kmax, int kstep)
{
    fp a, b, want;
    uint32_t out[N];
    for (int k = 0; k <= kmax; k += kstep) {
        st_t alone = {0}, busy = {0}, done = {0};
        for (int rep = 0; rep < 20; rep++) {
            uint32_t c0 = NOW();
            work(k);                                   /* work without the peripheral */
            st_add(&alone, NOW() - c0);
            rnd_fp(&a); rnd_fp(&b);
            write_block(RSA_MEM_X, &a); write_block(RSA_MEM_Y, &b); write_block(RSA_MEM_Z, &fp_1);
            REG32(RSA_CLEAR_INTERRUPT) = 1;
            REG32(RSA_MOD_MULT_START) = 1;
            uint32_t s0 = NOW();
            work(k);                                   /* the same work while it runs */
            uint32_t s1 = NOW();
            while (REG32(RSA_QUERY_INTERRUPT) == 0) { }
            uint32_t s2 = NOW();
            REG32(RSA_CLEAR_INTERRUPT) = 1;
            for (int i = 0; i < N; i++) out[i] = REG32(RSA_MEM_Z + 4u * (uint32_t)i);
            st_add(&busy, s1 - s0); st_add(&done, s2 - s0);
            ref(&want, &a, &b, &fp_1);
            if (!eq(out, &want)) fails++;
        }
        pf("ov %s k %d alone %lu during %lu start_to_done %lu", name, k,
           (unsigned long)(alone.sum / alone.n), (unsigned long)(busy.sum / busy.n),
           (unsigned long)(done.sum / done.n));
    }
}

/* ---- 3. operand-read window ----------------------------------------- */
static void window(const char *name, uint32_t base, uint32_t lat, uint32_t step)
{
    fp a, b, z, a2, want_old, want_new;
    uint32_t out[N];
    for (uint32_t d = 0; d <= lat + step; d += step) {
        int n_old = 0, n_new = 0, n_other = 0;
        st_t wend = {0};
        for (int rep = 0; rep < 16; rep++) {
            rnd_fp(&a); rnd_fp(&b); rnd_fp(&z); rnd_fp(&a2);
            write_block(RSA_MEM_X, &a); write_block(RSA_MEM_Y, &b); write_block(RSA_MEM_Z, &z);
            REG32(RSA_CLEAR_INTERRUPT) = 1;
            REG32(RSA_MOD_MULT_START) = 1;
            uint32_t s0 = NOW();
            while (NOW() - s0 < d) { }
            write_block(base, &a2);                    /* overwrite one operand */
            st_add(&wend, NOW() - s0);
            while (REG32(RSA_QUERY_INTERRUPT) == 0) { }
            REG32(RSA_CLEAR_INTERRUPT) = 1;
            for (int i = 0; i < N; i++) out[i] = REG32(RSA_MEM_Z + 4u * (uint32_t)i);
            ref(&want_old, &a, &b, &z);
            if (base == RSA_MEM_X)      ref(&want_new, &a2, &b, &z);
            else if (base == RSA_MEM_Y) ref(&want_new, &a, &a2, &z);
            else                        ref(&want_new, &a, &b, &a2);
            if (eq(out, &want_old)) n_old++;
            else if (eq(out, &want_new)) n_new++;
            else n_other++;
        }
        pf("win %s d %lu write_end %lu old %d new %d other %d", name, (unsigned long)d,
           (unsigned long)(wend.sum / wend.n), n_old, n_new, n_other);
    }
}


/* ---- 4. operand memory after an overwrite during the computation ------ */
static void readback(void)
{
    fp a, b, a2, b2, want;
    uint32_t out[N], xm[N], ym[N];
    int kept_new = 0, kept_old = 0, res_old = 0;
    for (int rep = 0; rep < 64; rep++) {
        rnd_fp(&a); rnd_fp(&b); rnd_fp(&a2); rnd_fp(&b2);
        write_block(RSA_MEM_X, &a); write_block(RSA_MEM_Y, &b); write_block(RSA_MEM_Z, &fp_1);
        REG32(RSA_CLEAR_INTERRUPT) = 1;
        REG32(RSA_MOD_MULT_START) = 1;
        write_block(RSA_MEM_X, &a2); write_block(RSA_MEM_Y, &b2);   /* right after the start */
        while (REG32(RSA_QUERY_INTERRUPT) == 0) { }
        REG32(RSA_CLEAR_INTERRUPT) = 1;
        for (int i = 0; i < N; i++) {
            out[i] = REG32(RSA_MEM_Z + 4u * (uint32_t)i);
            xm[i] = REG32(RSA_MEM_X + 4u * (uint32_t)i);
            ym[i] = REG32(RSA_MEM_Y + 4u * (uint32_t)i);
        }
        ref(&want, &a, &b, &fp_1);
        if (eq(out, &want)) res_old++;
        if (eq(xm, &a2) && eq(ym, &b2)) kept_new++;
        else if (eq(xm, &a) && eq(ym, &b)) kept_old++;
    }
    pf("rb runs 64 result_from_old %d memory_holds_new %d memory_holds_old %d",
       res_old, kept_new, kept_old);
}

/* one call as the driver does it: write X, Y, Z = R mod p */
static void call_std(uint32_t *out, const fp *a, const fp *b)
{
    for (int i = 0; i < N; i++) {
        REG32(RSA_MEM_X + 4u * (uint32_t)i) = a->x.c[i];
        REG32(RSA_MEM_Y + 4u * (uint32_t)i) = b->x.c[i];
        REG32(RSA_MEM_Z + 4u * (uint32_t)i) = fp_1.x.c[i];
    }
    REG32(RSA_CLEAR_INTERRUPT) = 1;
    REG32(RSA_MOD_MULT_START) = 1;
    while (REG32(RSA_QUERY_INTERRUPT) == 0) { }
    REG32(RSA_CLEAR_INTERRUPT) = 1;
    for (int i = 0; i < N; i++) out[i] = REG32(RSA_MEM_Z + 4u * (uint32_t)i);
}

/* Y holds R mod p between calls: a*b = X*Y*Z*R^-2 with X = a, Z = b */
static void call_resident(uint32_t *out, const fp *a, const fp *b)
{
    for (int i = 0; i < N; i++) {
        REG32(RSA_MEM_X + 4u * (uint32_t)i) = a->x.c[i];
        REG32(RSA_MEM_Z + 4u * (uint32_t)i) = b->x.c[i];
    }
    REG32(RSA_CLEAR_INTERRUPT) = 1;
    REG32(RSA_MOD_MULT_START) = 1;
    while (REG32(RSA_QUERY_INTERRUPT) == 0) { }
    REG32(RSA_CLEAR_INTERRUPT) = 1;
    for (int i = 0; i < N; i++) out[i] = REG32(RSA_MEM_Z + 4u * (uint32_t)i);
}

/* ---- 5. variants of the call sequence -------------------------------- */
#define SEQ 64
static fp sa[SEQ], sb[SEQ];
static uint32_t so[SEQ][N];
static void variants(void)
{
    fp want;
    for (int k = 0; k < SEQ; k++) { rnd_fp(&sa[k]); rnd_fp(&sb[k]); }

    uint32_t c0 = NOW();
    for (int k = 0; k < SEQ; k++) call_std(so[k], &sa[k], &sb[k]);
    uint32_t t_std = NOW() - c0;
    for (int k = 0; k < SEQ; k++) { ref(&want, &sa[k], &sb[k], &fp_1); if (!eq(so[k], &want)) fails++; }

    write_block(RSA_MEM_Y, &fp_1);                 /* once */
    c0 = NOW();
    for (int k = 0; k < SEQ; k++) call_resident(so[k], &sa[k], &sb[k]);
    uint32_t t_res = NOW() - c0;
    for (int k = 0; k < SEQ; k++) { ref(&want, &sa[k], &sb[k], &fp_1); if (!eq(so[k], &want)) fails++; }

    pf("var per_call std %lu resident_y %lu",
       (unsigned long)(t_std / SEQ), (unsigned long)(t_res / SEQ));
}

int main(void)
{
    hal_setup(CLOCK_BENCHMARK);
    pf("============================");
    pf("RSA accelerator phases: BITS=%d, %d limbs", BITS, N);
    rsa_init();
    for (int i = 0; i < 4; i++) rnd_fp(&addbuf[i]);

    phases();

    /* compute latency, to scale the other two experiments */
    fp a, b;
    rnd_fp(&a); rnd_fp(&b);
    write_block(RSA_MEM_X, &a); write_block(RSA_MEM_Y, &b); write_block(RSA_MEM_Z, &fp_1);
    REG32(RSA_CLEAR_INTERRUPT) = 1;
    REG32(RSA_MOD_MULT_START) = 1;
    uint32_t s0 = NOW();
    while (REG32(RSA_QUERY_INTERRUPT) == 0) { }
    uint32_t lat = NOW() - s0;
    REG32(RSA_CLEAR_INTERRUPT) = 1;
    pf("lat %lu", (unsigned long)lat);

    /* fp_add3 costs about 500 / 1100 / 2200 cycles for 16 / 32 / 64 limbs */
    int addc = N == 16 ? 500 : N == 32 ? 1100 : 2200;
    int kmax_add = (int)(lat * 3 / 2) / addc + 1;
    overlap("add", work_add, kmax_add, 1);
    int alu_step = (int)lat / 40 + 1;
    overlap("alu", work_alu, (int)lat * 3 / 8, alu_step);   /* ~4 cycles per iteration */

    uint32_t step = lat / 32 + 1;
    window("X", RSA_MEM_X, lat, step);
    window("Y", RSA_MEM_Y, lat, step);
    window("Z", RSA_MEM_Z, lat, step);

    readback();
    variants();

    pf("checked products wrong: %d", fails);
    pf("RESULT: %s", fails ? "FAIL" : "PASS");
    for (;;) { }
}
