/*
 * fp_esp32c3_rsa.c — fp_mul3 / fp_sq2 on the ESP32-C3 / ESP32-C6 RSA
 * accelerator (default for PLATFORM=esp32c3 and esp32c6; CTIDH_HWMUL=0
 * selects the assembly).  The two chips have the same RSA register layout
 * at different bases; clock, reset and memory power differ (C3: SYSTEM
 * registers, C6: PCR).
 *
 * The accelerator's "modular multiplication" computes
 *     Z = X * Y * Rinv * R^-2 mod M,     R = 2^(32N),
 * with Rinv preloaded into the Z block (mbedTLS uses Rinv = R^2 mod M to
 * get X*Y mod M).  Preloading Z with R mod p (= fp_1) instead gives
 *     Z = X * Y * R^-1 mod p,
 * i.e. exactly the Montgomery product fp_mul3 computes in software, with
 * the same R for all three CTIDH primes.  M (= p), M' (= -p^-1 mod 2^32)
 * and the length are loaded once.
 *
 * Registers (esp-idf v6.x): soc/esp32c3/include/soc/hwcrypto_reg.h,
 * soc/esp32c3/register/soc/system_reg.h, soc/esp32c6/register/soc/
 * {rsa,pcr}_reg.h; sequence from esp_hal_security/esp32c{3,6} mpi_ll.h
 * and mbedtls/port/bignum/bignum_alt.c.  0x818 is QUERY_INTERRUPT on the
 * C3 and QUERY_IDLE on the C6; both read 1 when the operation is done.
 *
 * Y holds R mod p between calls.  The peripheral ignores writes to its
 * memories while it computes, keeps X and Y afterwards and writes the
 * result only into Z, so a two-input product a*b is X = a, Z = b with the
 * resident Y = R mod p: X*Y*Z*R^-2 = a*R*b*R^-2 = a*b*R^-1.  That saves N
 * stores per call.  The three-input product overwrites Y, and the next
 * two-input product restores it; whether Y holds R mod p depends only on
 * the public sequence of calls.
 *
 * Constant time: the operation is started and polled the same way for
 * every input; whether the hardware's running time is data-independent
 * is checked empirically (test_ctidh_fp, fixed vs random operands).
 */

#include "fp.h"
#include "fp_const.h"

#ifndef CTIDH_HW_FPMUL
#error "build with -DCTIDH_HW_FPMUL (CTIDH_HWMUL=1)"
#endif
#if !defined(ESP32C3) && !defined(ESP32C6)
#error "the RSA-accelerator back end is for the ESP32-C3/C6 (PLATFORM=esp32c3/esp32c6); use CTIDH_HWMUL=0"
#endif

#define N UINTBIG_LIMBS
#define REG32(a) (*(volatile uint32_t *)(a))

#if defined(ESP32C3)
#define RSA_BASE              0x6003C000UL
#else
#define RSA_BASE              0x6008A000UL
#endif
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

#if defined(ESP32C3)
#define SYSTEM_PERIP_CLK_EN1  0x600C0014UL   /* bit 3: CRYPTO_RSA_CLK_EN */
#define SYSTEM_PERIP_RST_EN1  0x600C001CUL   /* bit 3: RSA_RST, bit 4: DS_RST */
#define SYSTEM_RSA_PD_CTRL    0x600C0038UL   /* bit 0: RSA_MEM_PD */
#else
#define PCR_RSA_CONF          0x600960D0UL   /* bit 0: CLK_EN, bit 1: RST_EN */
#define PCR_RSA_PD_CTRL       0x600960D4UL   /* bit 0: MEM_PD, 1: FORCE_PU, 2: FORCE_PD */
#define PCR_DS_CONF           0x600960E0UL   /* bit 1: DS_RST_EN (holds RSA in reset) */
#endif

static const uint32_t pl[N] = CTIDH_P;
static int rsa_ready;
static int y_is_one;                 /* Y memory holds R mod p (public state) */

static void rsa_init(void)
{
#if defined(ESP32C3)
    REG32(SYSTEM_PERIP_CLK_EN1) |= (1u << 3);
    REG32(SYSTEM_PERIP_RST_EN1) |= (1u << 3);
    REG32(SYSTEM_PERIP_RST_EN1) &= ~((1u << 3) | (1u << 4));
    REG32(SYSTEM_RSA_PD_CTRL) &= ~1u;
#else
    REG32(PCR_RSA_CONF) |= 1u;                   /* mpi_ll_enable_bus_clock */
    REG32(PCR_RSA_CONF) |= 2u;                   /* mpi_ll_reset_register */
    REG32(PCR_RSA_CONF) &= ~2u;
    REG32(PCR_DS_CONF) &= ~2u;
    REG32(PCR_RSA_PD_CTRL) &= ~((1u << 0) | (1u << 2));   /* mpi_ll_power_up */
#endif
    while (REG32(RSA_QUERY_CLEAN) == 0) { }      /* memory initialised */
    REG32(RSA_INTERRUPT_ENA) = 0;                /* we poll */
    REG32(RSA_CONSTANT_TIME) = 1;
    REG32(RSA_SEARCH_ENABLE) = 0;
    REG32(RSA_LENGTH) = N - 1;
    REG32(RSA_M_DASH) = CTIDH_INV_MIN_P_MOD_2_32;
    for (int i = 0; i < N; i++)
        REG32(RSA_MEM_M + 4u * (uint32_t)i) = pl[i];
    y_is_one = 0;
    rsa_ready = 1;
}

/*
 * The peripheral computes Z := X * Y * Z * R^-2 mod M.  With one of the
 * three equal to R mod p (fp_1; here the resident Y) that is the
 * Montgomery product of the other two; with three Montgomery
 * representatives aR, bR, cR it is the Montgomery representative of
 * a*b*c: a three-input product for the price of one (fp_mul4).
 * hw_run starts the operation, polls and reads Z.
 */
static inline __attribute__((always_inline))
void hw_run(uint32_t *out)
{
    REG32(RSA_CLEAR_INTERRUPT) = 1;
    REG32(RSA_MOD_MULT_START) = 1;
    while (REG32(RSA_QUERY_INTERRUPT) == 0) { }
    REG32(RSA_CLEAR_INTERRUPT) = 1;
    for (int i = 0; i < N; i++)
        out[i] = REG32(RSA_MEM_Z + 4u * (uint32_t)i);
}

/* out := a * b * R^-1, with Y = R mod p resident */
static inline __attribute__((always_inline))
void hw_mul2(uint32_t *out, const uint32_t *a, const uint32_t *b)
{
    if (!rsa_ready)
        rsa_init();                  /* public, once */
    if (!y_is_one) {                 /* public: after init or fp_mul4 */
        for (int i = 0; i < N; i++)
            REG32(RSA_MEM_Y + 4u * (uint32_t)i) = fp_1.x.c[i];
        y_is_one = 1;
    }
    for (int i = 0; i < N; i++) {
        REG32(RSA_MEM_X + 4u * (uint32_t)i) = a[i];
        REG32(RSA_MEM_Z + 4u * (uint32_t)i) = b[i];
    }
    hw_run(out);
}

/* out := a * b * c * R^-2 (all three memories) */
static inline __attribute__((always_inline))
void hw_mul3(uint32_t *out, const uint32_t *a, const uint32_t *b, const uint32_t *c)
{
    if (!rsa_ready)
        rsa_init();                  /* public, once */
    for (int i = 0; i < N; i++) {
        REG32(RSA_MEM_X + 4u * (uint32_t)i) = a[i];
        REG32(RSA_MEM_Y + 4u * (uint32_t)i) = b[i];
        REG32(RSA_MEM_Z + 4u * (uint32_t)i) = c[i];
    }
    y_is_one = 0;
    hw_run(out);
}

/*
 * fp_hw_release — clear the operand and result blocks and power the
 * peripheral memory down (as ESP-IDF's mpi_ll_power_down after mbedTLS
 * releases the accelerator).  X, Y and Z hold the last field elements of
 * the computation, which depend on the secret key; M is public.  The next
 * fp_mul3/fp_sq2 powers the memory up and reloads M.  The NIKE API calls
 * this after each key generation and shared-secret computation.
 */
void fp_hw_release(void)
{
    if (!rsa_ready)
        return;                      /* public */
    for (int i = 0; i < N; i++) {
        REG32(RSA_MEM_X + 4u * (uint32_t)i) = 0;
        REG32(RSA_MEM_Y + 4u * (uint32_t)i) = 0;
        REG32(RSA_MEM_Z + 4u * (uint32_t)i) = 0;
    }
#if defined(ESP32C3)
    REG32(SYSTEM_RSA_PD_CTRL) |= 1u;             /* RSA_MEM_PD */
#else
    REG32(PCR_RSA_PD_CTRL) &= ~(1u << 1);        /* clear FORCE_PU */
    REG32(PCR_RSA_PD_CTRL) |= 1u;                /* MEM_PD */
#endif
    rsa_ready = 0;
}

void fp_mul3(fp *x, fp const *y, fp const *z)
{
    ++fp_mulsq_count;
    hw_mul2(x->x.c, y->x.c, z->x.c);
}

/* x := a * b * c in one accelerator call (counted as one multiplication) */
void fp_mul4(fp *x, fp const *a, fp const *b, fp const *c)
{
    ++fp_mulsq_count;
    hw_mul3(x->x.c, a->x.c, b->x.c, c->x.c);
}

void fp_sq2(fp *x, fp const *y)
{
    ++fp_sq_count;
    ++fp_mulsq_count;
    hw_mul2(x->x.c, y->x.c, y->x.c);
}
