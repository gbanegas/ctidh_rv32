/*
 * test/test_nike.c — Functional test harness for a non-interactive key
 * exchange (NIKE), e.g. CTIDH.
 *
 * Compile-time requirements (from api.h):
 *   CRYPTO_ALGNAME, CRYPTO_PUBLICKEYBYTES, CRYPTO_SECRETKEYBYTES,
 *   CRYPTO_BYTES, crypto_nike_keypair(), crypto_nike()
 *
 * What this test does:
 *   1. NTEST times: two key pairs (Alice, Bob); both sides derive the
 *      shared secret from the other's public key; the secrets must match.
 *   2. Public-key validation: crypto_nike() must reject
 *        - an encoding >= p,
 *        - A = 2 (singular curve),
 *        - a random A (an ordinary curve, overwhelmingly likely),
 *      and must still accept the honest public key afterwards.
 *
 * Output:
 *   ============================
 *   SCHEME:  CTIDH-511
 *   PK bytes:  64
 *   SK bytes:  74
 *   SS bytes:  64
 *   ---
 *   iter 0: keygen OK  shared OK  match OK
 *   ...
 *   VALIDATE: OK
 *   ---
 *   RESULT: PASS
 *   ============================
 */

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#include "hal.h"
#include "api.h"

#ifndef NTEST
#define NTEST  2
#endif

static char _print_buf[256];

static void pf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(_print_buf, sizeof(_print_buf), fmt, ap);
    va_end(ap);
    hal_send_str(_print_buf);
}

/* Full 64-bit decimal without %llu (not in every libc used here). */
static const char *u64str(uint64_t v)
{
    static char s[21];
    char *p = s + sizeof(s) - 1;
    *p = '\0';
    do { *--p = (char)('0' + (v % 10)); v /= 10; } while (v);
    return p;
}

static void hexline(const char *label, const uint8_t *x, size_t n)
{
    /* 64 bytes per line; continuation lines are indented to the same column */
    static const char hx[] = "0123456789abcdef";
    char line[16 + 2 * 64 + 1];
    size_t lab = 0, off, i, k;
    while (label[lab] && lab < 15) lab++;
    for (off = 0; off < n; off += 64) {
        for (k = 0; k < lab; k++) line[k] = off ? ' ' : label[k];
        line[k++] = ' ';
        for (i = off; i < n && i < off + 64; i++) {
            line[k++] = hx[x[i] >> 4];
            line[k++] = hx[x[i] & 15];
        }
        line[k] = '\0';
        hal_send_str(line);
    }
}

int main(void)
{
    static uint8_t pk_a[CRYPTO_PUBLICKEYBYTES], sk_a[CRYPTO_SECRETKEYBYTES];
    static uint8_t pk_b[CRYPTO_PUBLICKEYBYTES], sk_b[CRYPTO_SECRETKEYBYTES];
    static uint8_t ss_a[CRYPTO_BYTES], ss_b[CRYPTO_BYTES];
    static uint8_t bad[CRYPTO_PUBLICKEYBYTES];
    uint64_t t0, t1;
    int ok = 1;
    int i;

    hal_setup(CLOCK_BENCHMARK);

    hal_send_str("============================");
    pf("SCHEME:  %s", CRYPTO_ALGNAME);
    pf("PK bytes:  %d", CRYPTO_PUBLICKEYBYTES);
    pf("SK bytes:  %d", CRYPTO_SECRETKEYBYTES);
    pf("SS bytes:  %d", CRYPTO_BYTES);
    hal_send_str("---");

    for (i = 0; i < NTEST; i++) {
        int kg_ok, sh_ok, match;
        uint64_t cyc_kg, cyc_sh;

        t0 = hal_get_time();
        kg_ok  = crypto_nike_keypair(pk_a, sk_a) == 0;
        t1 = hal_get_time();
        cyc_kg = t1 - t0;
        kg_ok &= crypto_nike_keypair(pk_b, sk_b) == 0;

        t0 = hal_get_time();
        sh_ok  = crypto_nike(ss_a, pk_b, sk_a) == 0;
        t1 = hal_get_time();
        cyc_sh = t1 - t0;
        sh_ok &= crypto_nike(ss_b, pk_a, sk_b) == 0;

        match = memcmp(ss_a, ss_b, CRYPTO_BYTES) == 0;

        pf("iter %d: keygen %s  shared %s  match %s", i,
           kg_ok ? "OK" : "FAIL", sh_ok ? "OK" : "FAIL", match ? "OK" : "FAIL");
        pf("  keygen cycles: %s", u64str(cyc_kg));
        pf("  shared cycles: %s", u64str(cyc_sh));
        if (i == 0) {
            hexline("  pk_a:", pk_a, CRYPTO_PUBLICKEYBYTES);
            hexline("  ss:  ", ss_a, CRYPTO_BYTES);
        }
        if (!(kg_ok && sh_ok && match)) ok = 0;
    }

    /* --- public-key validation --- */
    {
        int v_ok = 1;

        memset(bad, 0xff, sizeof bad);                 /* >= p */
        if (crypto_nike(ss_a, bad, sk_a) != -1) { hal_send_str("VALIDATE: accepted A >= p"); v_ok = 0; }

#ifdef NIKE_TEST_REJECT_PK_HEX
        /* scheme-specific public key that must be rejected (api.h);
           for CTIDH: A = 2, the singular curve */
        {
            static const char hx[] = NIKE_TEST_REJECT_PK_HEX;
            for (i = 0; i < CRYPTO_PUBLICKEYBYTES; i++) {
                char h = hx[2 * i], l = hx[2 * i + 1];
                bad[i] = (uint8_t)(((h <= '9' ? h - '0' : h - 'a' + 10) << 4) |
                                    (l <= '9' ? l - '0' : l - 'a' + 10));
            }
            if (crypto_nike(ss_a, bad, sk_a) != -1) { hal_send_str("VALIDATE: accepted " NIKE_TEST_REJECT_PK_NAME); v_ok = 0; }
        }
#endif

        /* A = 0: the base curve E_0 is supersingular, but the shared
           secret would be the recipient's own public key */
        memset(bad, 0, sizeof bad);
        if (crypto_nike(ss_a, bad, sk_a) != -1) { hal_send_str("VALIDATE: accepted A = 0"); v_ok = 0; }

        /* a curve that is (overwhelmingly likely) ordinary: small A < p */
        memset(bad, 0, sizeof bad);
        bad[0] = 5; bad[13] = 0x42;
        if (crypto_nike(ss_a, bad, sk_a) != -1) { hal_send_str("VALIDATE: accepted ordinary curve"); v_ok = 0; }

        /* the honest key must still be accepted */
        if (crypto_nike(ss_a, pk_b, sk_a) != 0) { hal_send_str("VALIDATE: rejected valid key"); v_ok = 0; }
        if (memcmp(ss_a, ss_b, CRYPTO_BYTES) != 0) { hal_send_str("VALIDATE: shared secret changed"); v_ok = 0; }

        pf("VALIDATE: %s", v_ok ? "OK" : "FAIL");
        if (!v_ok) ok = 0;
    }

    hal_send_str("---");
    pf("stack_remaining: %u", (unsigned)hal_get_stack_size());
    pf("RESULT: %s", ok ? "PASS" : "FAIL");
    hal_send_str("============================");
    return ok ? 0 : 1;
}
