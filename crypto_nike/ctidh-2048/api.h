#ifndef API_H
#define API_H

/*
 * api.h — CTIDH-2048 (Banegas, Bernstein, Campos, Chou, Lange, Meyer,
 * Smith, Sotáková; CHES 2021), CSIDH-2048 prime, 2^220 keys.
 * Non-interactive key exchange (NIKE).
 */

#define CRYPTO_SECRETKEYBYTES   231
#define CRYPTO_PUBLICKEYBYTES   256
#define CRYPTO_BYTES            256

#define CRYPTO_ALGNAME "CTIDH-2048"

int crypto_nike_keypair(unsigned char *pk, unsigned char *sk);
int crypto_nike(unsigned char *ss, const unsigned char *pk, const unsigned char *sk);

/* test_nike.c: a public key that must be rejected — A = 2, the singular
   curve (Montgomery form 2R mod p, little-endian) */
#define NIKE_TEST_REJECT_PK_NAME "A = 2"
#define NIKE_TEST_REJECT_PK_HEX \
    "2bffe89966250abb54109e12a646eef8418b7587807e5de85587f1d4402a84d8" \
    "779fc7a5913cb64084b4334ef284c8694ed85a355cda1a2220078cd546ddc523" \
    "6c9346febddc2ce6efdd8775d8efa39131771364b151e3da867c065a4a2bb9b7" \
    "ac16f5cd4c13e7994863bd311c049242dfa4c2de82b695a08b8a34bebbb71dd6" \
    "5a8f391c485089c993cb0e06ed685d9140294dcf0b7e3baaaad25c555a8384be" \
    "1558c658d464adf4b6bf7c99affd7d92ef3704019e8c983a5009315becef25df" \
    "e5c5d4ae1852c0f5acf28228c9ba6496e1d43d9bdf27d995b8efbe97171b42fd" \
    "7b46bb3764f500eeb4b9d414a3ad45e10ef84da7091807d83fe9fa8e52171727"

/* iterations for test_nike.c / bench_nike.c (one group action takes
   minutes on the boards) */
#ifndef NTEST
#define NTEST  1
#endif
#ifndef NBENCH
#define NBENCH 2
#endif

#endif /* API_H */
