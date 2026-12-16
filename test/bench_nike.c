/*
 * test/bench_nike.c — NIKE benchmark harness (e.g. CTIDH)
 *
 * NBENCH iterations of
 *   keygen  crypto_nike_keypair()             (one group action)
 *   shared  crypto_nike() on a peer's key     (validation + group action)
 *
 * CTIDH draws random points, so its running time varies from run to run
 * (independently of the secret key); min/max/avg show that spread.
 *
 * Output (parsed by scripts/bench_to_csv.py):
 *   BENCH: CTIDH-511
 *   iterations: 10
 *   keygen_min: ...   keygen_max: ...   keygen_avg: ...
 *   shared_min: ...   shared_max: ...   shared_avg: ...
 *   BENCH_DONE
 */

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#include "hal.h"
#include "api.h"

#ifndef NBENCH
#define NBENCH  10
#endif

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

static uint64_t min_u64(uint64_t a, uint64_t b) { return a < b ? a : b; }
static uint64_t max_u64(uint64_t a, uint64_t b) { return a > b ? a : b; }

int main(void)
{
    static uint8_t pk[CRYPTO_PUBLICKEYBYTES], sk[CRYPTO_SECRETKEYBYTES];
    static uint8_t pk_peer[CRYPTO_PUBLICKEYBYTES], sk_peer[CRYPTO_SECRETKEYBYTES];
    static uint8_t ss[CRYPTO_BYTES];

    uint64_t t_kg_min = UINT64_MAX, t_kg_max = 0, t_kg_sum = 0;
    uint64_t t_sh_min = UINT64_MAX, t_sh_max = 0, t_sh_sum = 0;
    uint64_t t0, t1, dt;
    int i, fails = 0;

    hal_setup(CLOCK_BENCHMARK);

    pf("BENCH: %s", CRYPTO_ALGNAME);
    pf("iterations: %d", NBENCH);

#if defined(ESP32C3) && defined(NIKE_BENCH_STACK_PAINT)
    /* As in test_ctidh_fp, keep margins below SP and above the heap.
       Paint once to cover peer setup and all benchmark iterations. */
    const uint32_t pattern = UINT32_C(0xa5a5a5a5);
    size_t available = hal_get_stack_size();
    if (available <= 1024) {
        hal_send_str("stack_paint_error: insufficient stack");
        return 1;
    }
    size_t words = (available - 1024) / sizeof(uint32_t);
    uintptr_t sp;
    __asm__ volatile ("mv %0, sp" : "=r"(sp) :: "memory");
    volatile uint32_t *top = (volatile uint32_t *)sp - 64;
    volatile uint32_t *bottom = top - words;
    for (volatile uint32_t *word = bottom; word < top; word++)
        *word = pattern;
#endif

    crypto_nike_keypair(pk_peer, sk_peer);

    for (i = 0; i < NBENCH; i++) {
        t0 = hal_get_time();
        crypto_nike_keypair(pk, sk);
        t1 = hal_get_time();
        dt = t1 - t0;
        t_kg_min  = min_u64(t_kg_min, dt);
        t_kg_max  = max_u64(t_kg_max, dt);
        t_kg_sum += dt;

        t0 = hal_get_time();
        fails += crypto_nike(ss, pk_peer, sk) != 0;
        t1 = hal_get_time();
        dt = t1 - t0;
        t_sh_min  = min_u64(t_sh_min, dt);
        t_sh_max  = max_u64(t_sh_max, dt);
        t_sh_sum += dt;
    }

#if defined(ESP32C3) && defined(NIKE_BENCH_STACK_PAINT)
    volatile uint32_t *first_changed = bottom;
    while (first_changed < top && *first_changed == pattern)
        first_changed++;
    pf("stack_sp_guard_bytes: %u", (unsigned)(64 * sizeof(uint32_t)));
    pf("stack_painted_bytes: %u", (unsigned)(words * sizeof(uint32_t)));
    pf("stack_used_in_paint_bytes: %u",
       (unsigned)((top - first_changed) * sizeof(uint32_t)));
    pf("stack_untouched_bytes: %u",
       (unsigned)((first_changed - bottom) * sizeof(uint32_t)));
    pf("stack_paint_saturated: %u", first_changed == bottom ? 1u : 0u);
#endif

    pf("keygen_min: %s", u64str(t_kg_min));
    pf("keygen_max: %s", u64str(t_kg_max));
    pf("keygen_avg: %s", u64str(t_kg_sum / NBENCH));

    pf("shared_min: %s", u64str(t_sh_min));
    pf("shared_max: %s", u64str(t_sh_max));
    pf("shared_avg: %s", u64str(t_sh_sum / NBENCH));

    if (fails) pf("shared_failures: %d", fails);
    pf("stack_remaining: %u", (unsigned)hal_get_stack_size());

    hal_send_str("BENCH_DONE");
    return 0;
}
