#ifndef API_H
#define API_H

/*
 * api.h — CTIDH-511 (Banegas, Bernstein, Campos, Chou, Lange, Meyer,
 * Smith, Sotáková; CHES 2021), CSIDH-512 prime, 2^220 keys.
 * Non-interactive key exchange (NIKE).
 */

#define CRYPTO_SECRETKEYBYTES   74
#define CRYPTO_PUBLICKEYBYTES   64
#define CRYPTO_BYTES            64

#define CRYPTO_ALGNAME "CTIDH-511"

int crypto_nike_keypair(unsigned char *pk, unsigned char *sk);
int crypto_nike(unsigned char *ss, const unsigned char *pk, const unsigned char *sk);

/* test_nike.c: a public key that must be rejected — A = 2, the singular
   curve (Montgomery form 2R mod p, little-endian) */
#define NIKE_TEST_REJECT_PK_NAME "A = 2"
#define NIKE_TEST_REJECT_PK_HEX \
    "99151efde5627776f6b6a0493a74c5334374c764030cfc68db563ff8241eaab9" \
    "fb0e52201f101439b442155bd9d61e7b8a82c828e98b4a11404fb2bb32377903"

/* iterations for test_nike.c / bench_nike.c (one group action takes
   seconds on the boards) */
#ifndef NTEST
#define NTEST  2
#endif
#ifndef NBENCH
#define NBENCH 10
#endif

#endif /* API_H */
