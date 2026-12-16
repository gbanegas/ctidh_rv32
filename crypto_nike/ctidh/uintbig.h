#ifndef uintbig_h
#define uintbig_h

/*
 * anonlib port: 32-bit limbs (the x86-64 original uses 64-bit limbs).
 * The in-memory layout is identical on a little-endian machine, so the
 * byte encoding of fp / public keys matches high-ctidh.
 */

#include "uintbig_namespace.h"

#include <stdbool.h>
#include <stdint.h>

#define UINTBIG_LIMBS ((BITS+31)/32)

typedef struct uintbig {
    uint32_t c[UINTBIG_LIMBS];
} uintbig;

extern const uintbig uintbig_p;
extern const uintbig uintbig_1;
extern const uintbig uintbig_four_sqrt_p;

void uintbig_set(uintbig *x, uint64_t y);

long long uintbig_bit(uintbig const *x, uint64_t k);

long long uintbig_add3(uintbig *x, uintbig const *y, uintbig const *z); /* returns carry */
long long uintbig_sub3(uintbig *x, uintbig const *y, uintbig const *z); /* returns borrow */

void uintbig_mul3_64(uintbig *x, uintbig const *y, uint64_t z);

static inline long long uintbig_bits_vartime(const uintbig *x)
{
  long long result = BITS;
  while (result > 0 && !uintbig_bit(x,result-1)) --result;
  return result;
}

/* 1 if t == 0, else 0; branch-free */
static inline long long uintbig_uint32_iszero(uint32_t t)
{
  return 1-(long long) ((t|(0U-t))>>31);
}

static inline long long uintbig_iszero(const uintbig *x)
{
  uint32_t t = 0;
  for (long long i = 0;i < UINTBIG_LIMBS;++i)
    t |= x->c[i];
  return uintbig_uint32_iszero(t);
}

static inline long long uintbig_isequal(const uintbig *x,const uintbig *y)
{
  uint32_t t = 0;
  for (long long i = 0;i < UINTBIG_LIMBS;++i)
    t |= (x->c[i])^(y->c[i]);
  return uintbig_uint32_iszero(t);
}

#endif
