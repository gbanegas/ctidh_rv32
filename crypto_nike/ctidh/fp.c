/*
 * fp.c — arithmetic in GF(p), p the CTIDH prime selected by BITS (fp_const.h),
 * R = 2^(32N), N = UINTBIG_LIMBS 32-bit limbs (16, 32 or 64).
 *
 * Portable C replacement for high-ctidh's fp<BITS>.S (x86-64, mulx/adx).
 * It is the reference the RV32 assembly is tested against.  Results are
 * always fully reduced into [0, p), exactly like the x86 code, so field
 * elements compare bytewise.
 *
 * Constant time: all loops have public bounds, no secret-dependent
 * branches, no secret-dependent memory indices, and no division.
 * Conditional subtraction/addition of p is done with masks.
 *
 * Build with -DCTIDH_ASM_FP to take fp_mul3/fp_sq2 (and the
 * add/sub/cswap/cmov kernels) from the RV32 assembly instead.
 */

#include "fp.h"
#include "fp_const.h"
#include "ctidh_barrier.h"

#define N UINTBIG_LIMBS

const fp fp_0 = {{{0}}};
const fp fp_1 = {{CTIDH_FP_1}};
const fp fp_2 = {{CTIDH_FP_2}};

long long fp_mulsq_count = 0;
long long fp_sq_count = 0;
long long fp_addsub_count = 0;

#ifndef CTIDH_ASM_FP

static const uint32_t pl[N] = CTIDH_P;

/* x = (hi*2^512 + x) mod p, given hi*2^512 + x < 2p.  Branch-free. */
static void reduce_once(uint32_t x[N], uint32_t hi)
{
  uint32_t t[N];
  uint32_t borrow = 0;
  for (long long i = 0;i < N;++i) {
    uint64_t d = (uint64_t) x[i] - pl[i] - borrow;
    t[i] = (uint32_t) d;
    borrow = (uint32_t) (d >> 63);
  }
  /* keep t iff hi:x >= p, i.e. hi = 1 or no borrow */
  uint32_t keep = 0U - ((hi | (borrow ^ 1)) & 1);
  CTIDH_VALUE_BARRIER(keep);   /* else clang -Os selects with a load */
  for (long long i = 0;i < N;++i)
    x[i] ^= keep & (x[i] ^ t[i]);
}

void fp_cswap(fp *x, fp *y, long long c)
{
  uint32_t m = 0U - (uint32_t) (c & 1);
  CTIDH_VALUE_BARRIER(m);   /* else clang branches on c */
  for (long long i = 0;i < N;++i) {
    uint32_t t = m & (x->x.c[i] ^ y->x.c[i]);
    x->x.c[i] ^= t;
    y->x.c[i] ^= t;
  }
}

void fp_cmov(fp *x, const fp *y, long long c)
{
  uint32_t m = 0U - (uint32_t) (c & 1);
  CTIDH_VALUE_BARRIER(m);   /* else clang selects with a secret-indexed load */
  for (long long i = 0;i < N;++i)
    x->x.c[i] ^= m & (x->x.c[i] ^ y->x.c[i]);
}

void fp_add3(fp *x, fp const *y, fp const *z)
{
  ++fp_addsub_count;
  uint32_t r[N];
  uint64_t t = 0;
  for (long long i = 0;i < N;++i) {
    t += (uint64_t) y->x.c[i] + z->x.c[i];
    r[i] = (uint32_t) t;
    t >>= 32;
  }
  reduce_once(r, (uint32_t) t);
  for (long long i = 0;i < N;++i) x->x.c[i] = r[i];
}

void fp_sub3(fp *x, fp const *y, fp const *z)
{
  ++fp_addsub_count;
  uint32_t r[N];
  uint32_t borrow = 0;
  for (long long i = 0;i < N;++i) {
    uint64_t d = (uint64_t) y->x.c[i] - z->x.c[i] - borrow;
    r[i] = (uint32_t) d;
    borrow = (uint32_t) (d >> 63);
  }
  /* add p back iff it borrowed */
  uint32_t m = 0U - borrow;
  CTIDH_VALUE_BARRIER(m);
  uint64_t t = 0;
  for (long long i = 0;i < N;++i) {
    t += (uint64_t) r[i] + (pl[i] & m);
    x->x.c[i] = (uint32_t) t;
    t >>= 32;
  }
}

/*
 * Montgomery multiplication, CIOS (Koc, Acar, Kaliski 1996):
 * x = y * z * R^-1 mod p.  Inputs in [0, p) give an intermediate < 2p,
 * which one masked subtraction brings into [0, p).
 * x may alias y and/or z.
 */
static void mont_mul(uint32_t out[N], const uint32_t a[N], const uint32_t b[N])
{
  uint32_t t[N + 2];
  for (long long i = 0;i < N + 2;++i) t[i] = 0;

  for (long long i = 0;i < N;++i) {
    uint64_t c = 0;
    uint32_t bi = b[i];
    for (long long j = 0;j < N;++j) {
      c += (uint64_t) a[j] * bi + t[j];
      t[j] = (uint32_t) c;
      c >>= 32;
    }
    c += t[N];
    t[N] = (uint32_t) c;
    t[N + 1] = (uint32_t) (c >> 32);

    uint32_t m = t[0] * CTIDH_INV_MIN_P_MOD_2_32;
    c = (uint64_t) m * pl[0] + t[0];
    c >>= 32;
    for (long long j = 1;j < N;++j) {
      c += (uint64_t) m * pl[j] + t[j];
      t[j - 1] = (uint32_t) c;
      c >>= 32;
    }
    c += t[N];
    t[N - 1] = (uint32_t) c;
    t[N] = t[N + 1] + (uint32_t) (c >> 32);
  }

  reduce_once(t, t[N]);
  for (long long i = 0;i < N;++i) out[i] = t[i];
}

void fp_mul3(fp *x, fp const *y, fp const *z)
{
  ++fp_mulsq_count;
  mont_mul(x->x.c, y->x.c, z->x.c);
}

void fp_sq2(fp *x, fp const *y)
{
  ++fp_sq_count;
  ++fp_mulsq_count;
  mont_mul(x->x.c, y->x.c, y->x.c);
}

#endif /* !CTIDH_ASM_FP */

void fp_add2(fp *x, fp const *y) { fp_add3(x, x, y); }
void fp_sub2(fp *x, fp const *y) { fp_sub3(x, x, y); }
void fp_mul2(fp *x, fp const *y) { fp_mul3(x, x, y); }
void fp_sq1(fp *x) { fp_sq2(x, x); }
