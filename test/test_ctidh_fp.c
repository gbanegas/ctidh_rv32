/*
 * test/test_ctidh_fp.c — CTIDH field arithmetic: correctness + micro-benchmark
 *
 * 1. Checks fp_mul3 / fp_sq2 / fp_add3 / fp_sub3 / fp_cswap / fp_cmov (C or
 *    RV32 assembly, whichever libscheme.a was built with) against a simple,
 *    independent reference in this file, on random and edge-case inputs,
 *    including aliased operands.
 * 2. Times each operation, fp_inv, fp_sqrt, and one group action, and
 *    prints the operation counts of the action.
 *
 * Build/run:  make run-test-ctidh-fp           (QEMU)
 * On QEMU, add QEMU_EXTRA="-icount shift=0" to get 1 tick = 100 instructions.
 */

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#include "hal.h"
#include "fp.h"
#include "fp_const.h"
#include "csidh.h"

#define N UINTBIG_LIMBS

static char _buf[256];
static void pf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(_buf, sizeof(_buf), fmt, ap);
    va_end(ap);
    hal_send_str(_buf);
}

static const char *u64str(uint64_t v)
{
    static char s[21];
    char *p = s + sizeof(s) - 1;
    *p = '\0';
    do { *--p = (char)('0' + (v % 10)); v /= 10; } while (v);
    return p;
}

/* ---------------------------------------------------------------------
 * Reference: schoolbook product, then word-by-word Montgomery reduction
 * (separated operand scanning), then a final subtraction.  Deliberately
 * structured differently from fp.c and the assembly.
 * --------------------------------------------------------------------- */
static const uint32_t P[N] = CTIDH_P;

static int geq_p(const uint32_t *x, uint32_t hi)
{
    if (hi) return 1;
    for (int i = N - 1; i >= 0; i--) {
        if (x[i] > P[i]) return 1;
        if (x[i] < P[i]) return 0;
    }
    return 1;
}

static void sub_p(uint32_t *x)
{
    uint32_t b = 0;
    for (int i = 0; i < N; i++) {
        uint64_t d = (uint64_t)x[i] - P[i] - b;
        x[i] = (uint32_t)d;
        b = (uint32_t)(d >> 63);
    }
}

static void ref_mul(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
    uint32_t t[2 * N + 1];
    memset(t, 0, sizeof t);
    for (int i = 0; i < N; i++) {
        uint64_t c = 0;
        for (int j = 0; j < N; j++) {
            c += (uint64_t)a[i] * b[j] + t[i + j];
            t[i + j] = (uint32_t)c;
            c >>= 32;
        }
        t[i + N] = (uint32_t)c;
    }
    for (int i = 0; i < N; i++) {
        uint32_t m = t[i] * CTIDH_INV_MIN_P_MOD_2_32;
        uint64_t c = 0;
        for (int j = 0; j < N; j++) {
            c += (uint64_t)m * P[j] + t[i + j];
            t[i + j] = (uint32_t)c;
            c >>= 32;
        }
        for (int k = i + N; c && k < 2 * N + 1; k++) {
            c += t[k];
            t[k] = (uint32_t)c;
            c >>= 32;
        }
    }
    if (geq_p(t + N, t[2 * N])) sub_p(t + N);
    memcpy(r, t + N, 4 * N);
}

static void ref_add(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
    uint64_t c = 0;
    uint32_t t[N];
    for (int i = 0; i < N; i++) { c += (uint64_t)a[i] + b[i]; t[i] = (uint32_t)c; c >>= 32; }
    if (geq_p(t, (uint32_t)c)) sub_p(t);
    memcpy(r, t, 4 * N);
}

static void ref_sub(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
    uint32_t t[N], bb = 0;
    for (int i = 0; i < N; i++) {
        uint64_t d = (uint64_t)a[i] - b[i] - bb;
        t[i] = (uint32_t)d;
        bb = (uint32_t)(d >> 63);
    }
    if (bb) {
        uint64_t c = 0;
        for (int i = 0; i < N; i++) { c += (uint64_t)t[i] + P[i]; t[i] = (uint32_t)c; c >>= 32; }
    }
    memcpy(r, t, 4 * N);
}

static int eq(const fp *x, const uint32_t *y) { return memcmp(x->x.c, y, 4 * N) == 0; }

static int check(const char *what, int i, int ok)
{
    if (!ok) pf("MISMATCH %s at %d", what, i);
    return ok;
}

#define NRAND (2000 * 16 / N)   /* 2000 for 16 limbs, fewer for larger primes */
#define NTIME 200
#ifndef CT_SAMPLES
#define CT_SAMPLES 7000         /* timing samples per operation, ~1000 per class */
#endif
#define NCLS 7

/* Fast generator for the per-sample operands of the timing test.
 * fp_random costs ~27000 cycles per element on the ESP32-C3 (it goes through
 * ctidh_randombytes), i.e. ~110000 cycles of set-up per sample; xorshift32
 * costs a few cycles per word, so 10^6 samples per class are affordable.
 * Values are reduced below p by masking the top word below p's top bit. */
static uint32_t xs_state = 1;
static uint32_t xs32(void)
{
    uint32_t x = xs_state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return xs_state = x;
}
static void fast_random(fp *a)
{
    /* uniform in [0, p): draw bitlen(p) bits and reject values >= p
       (acceptance probability p / 2^bitlen(p) > 1/2).  This runs before
       the timed call, so the variable number of draws is not timed. */
    uint32_t top = P[N - 1], mask = 0;
    while (mask < top) mask = (mask << 1) | 1;          /* 2^bitlen(top) - 1 */
    do {
        for (int i = 0; i < N; i++) a->x.c[i] = xs32();
        a->x.c[N - 1] &= mask;
    } while (geq_p(a->x.c, 0));
}

static void ct_classes(int op)
{
    /* timing classes (constant-time check).
     * op 0: fp_mul3, op 1: fp_sq2, op 2: fp_mul4 with all three operands
     * from the class (1 and 2 run after the action, so the action's
     * key is the same as without it).  Each call is timed on its own; the
     * operand class is drawn at random per measurement (so no class runs phase-locked to anything), and
     * min/max/mean are kept per class.  A data-independent implementation
     * gives the same figures for every class.  Classes 5 and 6 have leading
     * zero words: the integer 1 (not R mod p), and random values with the
     * top 8 words zero (< 2^(32N-256)).  sumsq gives the variance for a
     * Welch t-test between classes.  On ESP the raw 32-bit cycle
     * counter is read directly: hal_get_time's SYSTIMER read would add
     * 0..16 cycles of clock-domain synchronisation to each sample. */
    {
#if defined(ESP32C3) || defined(ESP32C6)
#define CT_NOW() ({ uint32_t _c; __asm__ volatile ("csrr %0, 0x7E2" : "=r"(_c)); (uint64_t)_c; })
#elif defined(NRF52840)
#define CT_NOW() ((uint64_t)*(volatile uint32_t *)0xE0001004UL)   /* DWT->CYCCNT */
#else
#define CT_NOW() hal_get_time()
#endif
        static fp ops[NCLS][3];
        static const char *names[NCLS] = {"zero", "one", "p-1", "fixed", "random", "small", "low"};
        static uint64_t mn[NCLS], mx[NCLS], sum[NCLS], sumsq[NCLS];
        static uint32_t cnt[NCLS];
        fp r;
        uint8_t pick[1];
        ops[0][0] = fp_0;  ops[0][1] = fp_0;  ops[0][2] = fp_0;
        ops[1][0] = fp_1;  ops[1][1] = fp_1;  ops[1][2] = fp_1;
        for (int i = 0; i < N; i++) { ops[2][0].x.c[i] = P[i]; }
        ops[2][0].x.c[0] -= 1; ops[2][1] = ops[2][0]; ops[2][2] = ops[2][0];
        fp_random(&ops[3][0]); fp_random(&ops[3][1]); fp_random(&ops[3][2]);
        memset(&ops[5], 0, sizeof ops[5]);
        ops[5][0].x.c[0] = 1; ops[5][1].x.c[0] = 1; ops[5][2].x.c[0] = 1;
        static const char *opname[3] = {"fp_mul3", "fp_sq2", "fp_mul4"};
        for (int c = 0; c < NCLS; c++) { mn[c] = UINT64_MAX; mx[c] = 0; sum[c] = 0; sumsq[c] = 0; cnt[c] = 0; }
        ctidh_randombytes(&xs_state, sizeof xs_state);
        xs_state |= 1;                                       /* nonzero */
        uint64_t ct_start = hal_get_time();
        for (int k = 0; k < CT_SAMPLES; k++) {
            do pick[0] = (uint8_t)(xs32() >> 24); while (pick[0] >= 252);   /* 252 = 36 * 7: uniform */
            int cls = pick[0] % NCLS;
            /* same work before every sample: fresh randoms for classes 4 and
               6, used only by those classes */
            fast_random(&ops[4][0]); fast_random(&ops[4][1]); fast_random(&ops[4][2]);
            fast_random(&ops[6][0]); fast_random(&ops[6][1]); fast_random(&ops[6][2]);
            for (int i = N - 8; i < N; i++) { ops[6][0].x.c[i] = 0; ops[6][1].x.c[i] = 0; ops[6][2].x.c[i] = 0; }
            uint64_t t0, t1;
            if (op == 0) {
                t0 = CT_NOW();
                fp_mul3(&r, &ops[cls][0], &ops[cls][1]);
                t1 = CT_NOW();
            } else if (op == 1) {
                t0 = CT_NOW();
                fp_sq2(&r, &ops[cls][0]);
                t1 = CT_NOW();
            } else {
                t0 = CT_NOW();
                fp_mul4(&r, &ops[cls][0], &ops[cls][1], &ops[cls][2]);
                t1 = CT_NOW();
            }
            uint64_t d = (uint32_t)(t1 - t0);
            if (d < mn[cls]) mn[cls] = d;
            if (d > mx[cls]) mx[cls] = d;
            sum[cls] += d; sumsq[cls] += d * d; cnt[cls]++;
        }
        pf("ct %s samples %d elapsed %s", opname[op], CT_SAMPLES, u64str(hal_get_time() - ct_start));
        for (int c = 0; c < NCLS; c++) {
            pf("ct %s %-6s n=%u min %s", opname[op], names[c], (unsigned)cnt[c], u64str(mn[c]));
            pf("ct %s %-6s max %s", opname[op], names[c], u64str(mx[c]));
            pf("ct %s %-6s mean x100 %s", opname[op], names[c], u64str(sum[c] * 100 / (cnt[c] ? cnt[c] : 1)));
            pf("ct %s %-6s sum %s", opname[op], names[c], u64str(sum[c]));
            pf("ct %s %-6s sumsq %s", opname[op], names[c], u64str(sumsq[c]));
        }
    }

}

#ifdef CT_ACTIONS
/* Whole-action timing classes: 2*CT_ACTIONS group actions, alternating a
 * fresh random private key (class R) and one fixed key (class F), each
 * with fresh randomness for the points.  One line per action: class,
 * cycles, multiplication calls.  A key-independent action gives the same
 * distribution in both classes (validation script: Welch t on the lines). */
static void ct_actions(void)
{
    static private_key fixed, k;
    static public_key out;
    csidh_private(&fixed);
    for (int i = 0; i < 2 * CT_ACTIONS; i++) {
        int cls = i & 1;
        if (cls) k = fixed; else csidh_private(&k);
        long long m0 = fp_mulsq_count;
        uint64_t t0 = hal_get_time();
        action(&out, &base, &k);
        uint64_t t1 = hal_get_time();
        char cyc[24];   /* u64str returns a static buffer: copy before the second call */
        strcpy(cyc, u64str(t1 - t0));
        pf("actct %c %s %s", cls ? 'F' : 'R', cyc, u64str((uint64_t)(fp_mulsq_count - m0)));
    }
}
#endif

int main(void)
{
    int ok = 1;
    hal_setup(CLOCK_BENCHMARK);

    hal_send_str("============================");
    pf("CTIDH fp test: BITS=%d, %d limbs", BITS, N);
#if defined(CTIDH_HW_FPMUL)
    hal_send_str("fp backend: RSA accelerator (mul/sq), RV32 assembly (rest)");
#elif defined(CTIDH_ASM_FP)
    hal_send_str("fp backend: RV32 assembly");
#else
    hal_send_str("fp backend: portable C");
#endif

    /* -------------------- correctness -------------------- */
    {
        fp pm1, pm2;
        fp_sub3(&pm1, &fp_0, &fp_1);         /* p - R mod p: some large value */
        memcpy(pm2.x.c, P, sizeof P);
        pm2.x.c[0] -= 1;                      /* p - 1 */

        for (int i = 0; i < NRAND && ok; i++) {
            fp a, b, r, s, t;
            uint32_t e[N];

            fp_random(&a);
            fp_random(&b);
            if (i == 0) a = fp_0;
            if (i == 1) b = fp_0;
            if (i == 2) { a = pm2; b = pm2; }
            if (i == 3) { a = pm2; b = fp_1; }
            if (i == 4) { a = pm1; b = pm2; }
            if (i == 5) { a = fp_1; b = fp_1; }

            fp_mul3(&r, &a, &b); ref_mul(e, a.x.c, b.x.c); ok &= check("mul3", i, eq(&r, e));

            /* three-input product a*b*c, including c = 0, 1, p-1 and aliasing */
            {
                fp c;
                fp_random(&c);
                if (i == 6) c = fp_0;
                if (i == 7) c = fp_1;
                if (i == 8) c = pm2;
                if (i == 9) { a = pm2; b = pm2; c = pm2; }
                ref_mul(e, a.x.c, b.x.c); ref_mul(e, e, c.x.c);
                fp_mul4(&r, &a, &b, &c); ok &= check("mul4", i, eq(&r, e));
                r = c; fp_mul4(&r, &a, &b, &r); ok &= check("mul4 x=w", i, eq(&r, e));
                r = a; fp_mul4(&r, &r, &b, &c); ok &= check("mul4 x=y", i, eq(&r, e));
                ref_mul(e, a.x.c, a.x.c); ref_mul(e, e, c.x.c);
                fp_mul4(&r, &a, &a, &c); ok &= check("mul4 y=z", i, eq(&r, e));
                ref_mul(e, a.x.c, a.x.c); ref_mul(e, e, a.x.c);
                r = a; fp_mul4(&r, &r, &r, &r); ok &= check("mul4 x=y=z=w", i, eq(&r, e));
            }
            fp_sq2(&r, &a);      ref_mul(e, a.x.c, a.x.c); ok &= check("sq2", i, eq(&r, e));
            fp_add3(&r, &a, &b); ref_add(e, a.x.c, b.x.c); ok &= check("add3", i, eq(&r, e));
            fp_sub3(&r, &a, &b); ref_sub(e, a.x.c, b.x.c); ok &= check("sub3", i, eq(&r, e));

            /* aliasing: x == y, x == z, x == y == z */
            r = a; fp_mul2(&r, &b); ref_mul(e, a.x.c, b.x.c); ok &= check("mul2", i, eq(&r, e));
            r = b; fp_mul3(&r, &a, &r); ok &= check("mul3 x=z", i, eq(&r, e));
            r = a; fp_sq1(&r); ref_mul(e, a.x.c, a.x.c); ok &= check("sq1", i, eq(&r, e));
            r = a; fp_mul3(&r, &r, &r); ok &= check("mul3 x=y=z", i, eq(&r, e));
            r = a; fp_add2(&r, &b); ref_add(e, a.x.c, b.x.c); ok &= check("add2", i, eq(&r, e));
            r = b; fp_add3(&r, &a, &r); ok &= check("add3 x=z", i, eq(&r, e));
            r = a; fp_sub2(&r, &b); ref_sub(e, a.x.c, b.x.c); ok &= check("sub2", i, eq(&r, e));
            r = b; fp_sub3(&r, &a, &r); ok &= check("sub3 x=z", i, eq(&r, e));
            r = a; fp_sub3(&r, &r, &r); ok &= check("sub3 x=y=z", i, fp_iszero(&r));

            /* cswap / cmov */
            s = a; t = b; fp_cswap(&s, &t, 0); ok &= check("cswap0", i, !memcmp(&s, &a, sizeof s) && !memcmp(&t, &b, sizeof t));
            s = a; t = b; fp_cswap(&s, &t, 1); ok &= check("cswap1", i, !memcmp(&s, &b, sizeof s) && !memcmp(&t, &a, sizeof t));
            s = a; fp_cmov(&s, &b, 0); ok &= check("cmov0", i, !memcmp(&s, &a, sizeof s));
            s = a; fp_cmov(&s, &b, 1); ok &= check("cmov1", i, !memcmp(&s, &b, sizeof s));
        }
        /* inverse and square root (built on mul/sq) */
        for (int i = 0; i < 4 && ok; i++) {
            fp a, r, s;
            fp_random(&a);
            r = a; fp_inv(&r); fp_mul3(&s, &r, &a);
            ok &= check("inv", i, !memcmp(&s, &fp_1, sizeof s));
            fp_sq2(&r, &a); s = r;
            ok &= check("sqrt(square)", i, fp_sqrt(&s) == 1);
            fp_sq1(&s);
            ok &= check("sqrt^2", i, !memcmp(&s, &r, sizeof s));
        }
        pf("fp correctness (%d random + edge cases): %s", NRAND, ok ? "OK" : "FAIL");
    }

    /* -------------------- timing -------------------- */
    {
        fp a, b, r;
        uint64_t t0, t1;
        fp_random(&a); fp_random(&b); r = a;

#define TIME(label, n, stmt) do { \
        t0 = hal_get_time(); \
        for (int _i = 0; _i < (n); _i++) { stmt; } \
        t1 = hal_get_time(); \
        pf("%-10s %s ticks / %d", label, u64str(t1 - t0), (n)); \
    } while (0)

        TIME("fp_mul3", NTIME, fp_mul3(&r, &r, &b));
        TIME("fp_mul4", NTIME, fp_mul4(&r, &r, &b, &a));
        TIME("fp_sq1", NTIME, fp_sq1(&r));
        TIME("fp_add3", NTIME, fp_add3(&r, &r, &b));
        TIME("fp_sub3", NTIME, fp_sub3(&r, &r, &b));
        TIME("fp_cswap", NTIME, fp_cswap(&r, &b, _i & 1));
        TIME("fp_inv", 4, fp_inv(&r));
        TIME("fp_sqrt", 4, (void)fp_sqrt(&r));
        (void)a;
    }

    ct_classes(0);

    /* -------------------- one group action -------------------- */
    {
        static private_key priv;
        static public_key pub;
        uint64_t t0, t1;
        csidh_private(&priv);
        long long m0 = fp_mulsq_count, s0 = fp_sq_count, a0 = fp_addsub_count;

        /* stack high-water mark: paint the free stack below the current sp
           (RISC-V has no red zone; 64 words of margin for this loop) */
        size_t avail = hal_get_stack_size();
        size_t paint = avail > (1024u << 10) ? (1024u << 10) : avail - 1024;
        uintptr_t spv;
        #if defined(__arm__)
        __asm__ volatile ("mov %0, sp" : "=r"(spv));
#else
        __asm__ volatile ("mv %0, sp" : "=r"(spv));
#endif
        volatile uint32_t *top = (volatile uint32_t *)spv - 64;
        volatile uint32_t *lo = top - paint / 4;
        for (volatile uint32_t *q = lo; q < top; q++) *q = 0xa5a5a5a5u;

        t0 = hal_get_time();
        action(&pub, &base, &priv);
        t1 = hal_get_time();

        volatile uint32_t *q = lo;
        while (q < top && *q == 0xa5a5a5a5u) q++;
        pf("action stack: %u bytes%s (painted %u)",
           (unsigned)((top - q) * 4), q == lo ? " or more" : "", (unsigned)paint);
        pf("action     %s ticks", u64str(t1 - t0));
        pf("action ops: mulsq %s", u64str((uint64_t)(fp_mulsq_count - m0)));
        pf("            sq    %s", u64str((uint64_t)(fp_sq_count - s0)));
        pf("            addsub %s", u64str((uint64_t)(fp_addsub_count - a0)));
    }

    ct_classes(1);
    ct_classes(2);
#ifdef CT_ACTIONS
    ct_actions();
#endif

    pf("RESULT: %s", ok ? "PASS" : "FAIL");
    hal_send_str("============================");
    return ok ? 0 : 1;
}
