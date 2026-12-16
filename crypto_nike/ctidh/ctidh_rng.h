#ifndef CTIDH_RNG_H
#define CTIDH_RNG_H

/*
 * anonlib port: high-ctidh calls randombytes(void *, size_t) and marks the
 * output secret with crypto_classify().  Route it to the framework RNG
 * (common/randombytes.c, PQCLEAN_randombytes) without pulling in
 * common/randombytes.h, whose #define would clash with this signature.
 */

#include <stddef.h>
#include <stdint.h>
#include "crypto_classify.h"

int PQCLEAN_randombytes(uint8_t *output, size_t n);

static inline void ctidh_randombytes(void *x, size_t l)
{
  PQCLEAN_randombytes((uint8_t *) x, l);
  crypto_classify(x, l);
}

#endif
