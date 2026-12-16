#ifndef API_H
#define API_H

/*
 * api.h — CTIDH-1024 (Banegas, Bernstein, Campos, Chou, Lange, Meyer,
 * Smith, Sotáková; CHES 2021), CSIDH-1024 prime, 2^256 keys.
 * Non-interactive key exchange (NIKE).
 */

#define CRYPTO_SECRETKEYBYTES   130
#define CRYPTO_PUBLICKEYBYTES   128
#define CRYPTO_BYTES            128

#define CRYPTO_ALGNAME "CTIDH-1024"

int crypto_nike_keypair(unsigned char *pk, unsigned char *sk);
int crypto_nike(unsigned char *ss, const unsigned char *pk, const unsigned char *sk);

/* test_nike.c: a public key that must be rejected — A = 2, the singular
   curve (Montgomery form 2R mod p, little-endian) */
#define NIKE_TEST_REJECT_PK_NAME "A = 2"
#define NIKE_TEST_REJECT_PK_HEX \
    "faaccc21cbdccfcba80ddfffb0e44b81e4c53a730fccf333dbe4f1e9a1be1321" \
    "b4b07605ba2151b272d9d372d17c6dc38767be7220787c5d373ea62c47caf2bd" \
    "fe36f4d66efba6517e94968ef413a10de5ff498f19249cb75981e6268ef26711" \
    "caf966e3f87c7e22ef8ad813f662a38f6dadf2defe95063b71851d2d7d969808"

/* iterations for test_nike.c / bench_nike.c (one group action takes
   tens of seconds on the boards) */
#ifndef NTEST
#define NTEST  1
#endif
#ifndef NBENCH
#define NBENCH 4
#endif

#endif /* API_H */
