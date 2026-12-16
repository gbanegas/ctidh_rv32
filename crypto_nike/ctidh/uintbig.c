/*
 * uintbig.c — portable 32-bit-limb replacement for high-ctidh's
 * uintbig<BITS>.S (x86-64, adx).  Constant time: no secret-dependent
 * branches or memory indices (uintbig_bit takes a public index).
 */

#include "uintbig.h"
#include "fp_const.h"

const uintbig uintbig_p = {CTIDH_P};
const uintbig uintbig_1 = {{1}};
const uintbig uintbig_four_sqrt_p = {CTIDH_FOUR_SQRT_P};

void uintbig_set(uintbig *x, uint64_t y)
{
  x->c[0] = (uint32_t) y;
  x->c[1] = (uint32_t) (y >> 32);
  for (long long i = 2;i < UINTBIG_LIMBS;++i)
    x->c[i] = 0;
}

long long uintbig_bit(uintbig const *x, uint64_t k)
{
  return (x->c[k / 32] >> (k % 32)) & 1;
}

#ifndef CTIDH_ASM_UINTBIG

long long uintbig_add3(uintbig *x, uintbig const *y, uintbig const *z)
{
  uint64_t t = 0;
  for (long long i = 0;i < UINTBIG_LIMBS;++i) {
    t += (uint64_t) y->c[i] + z->c[i];
    x->c[i] = (uint32_t) t;
    t >>= 32;
  }
  return (long long) t;
}

long long uintbig_sub3(uintbig *x, uintbig const *y, uintbig const *z)
{
  uint32_t borrow = 0;
  for (long long i = 0;i < UINTBIG_LIMBS;++i) {
    uint64_t t = (uint64_t) y->c[i] - z->c[i] - borrow;
    x->c[i] = (uint32_t) t;
    borrow = (uint32_t) (t >> 63);
  }
  return borrow;
}

#endif

/* x = y * z mod 2^(32*UINTBIG_LIMBS); only used on public data (validate) */
void uintbig_mul3_64(uintbig *x, uintbig const *y, uint64_t z)
{
  uint32_t z0 = (uint32_t) z, z1 = (uint32_t) (z >> 32);
  uint32_t r[UINTBIG_LIMBS];
  uint64_t c = 0;

  for (long long i = 0;i < UINTBIG_LIMBS;++i) {
    c += (uint64_t) y->c[i] * z0;
    r[i] = (uint32_t) c;
    c >>= 32;
  }
  c = 0;
  for (long long i = 1;i < UINTBIG_LIMBS;++i) {
    c += (uint64_t) y->c[i-1] * z1 + r[i];
    r[i] = (uint32_t) c;
    c >>= 32;
  }
  for (long long i = 0;i < UINTBIG_LIMBS;++i)
    x->c[i] = r[i];
}
