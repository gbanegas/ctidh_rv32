#include <stdio.h>
#include <string.h>
#include <assert.h>

#include "steps.h"
#include "mont.h"
#include "uintbig.h"
#include "poly.h"
#include "int64mask.h"

#include "ctidh_barrier.h"   /* anonlib: CTIDH_VALUE_BARRIER */

/* anonlib: three-input products.  The ESP32-C3/C6 RSA accelerator computes
   x = y*z*w in one call (fp_mul4), at the cost of y*z, so on that back end
   the formulas below fold a squaring or a second factor into the next
   multiplication.  Every field value is the one upstream computes; only
   the number of accelerator calls changes.  The software back ends keep
   upstream's sequence (fp_mul4 would cost two multiplications there). */

/* x = v[0] * v[1] * ... * v[n-1] */
static void fp_prod(fp *x, const fp *v, long long n)
{
  long long i = 1;
  *x = v[0];
#ifdef CTIDH_HW_FPMUL
  for (;i + 1 < n;i += 2) fp_mul4(x, x, &v[i], &v[i+1]);
#endif
  for (;i < n;++i) fp_mul2(x, &v[i]);
}

#ifdef CTIDH_HW_FPMUL
/* Two steps of the Velu product loop of xISOG_matryoshka at once: kernel
   points M0 and M1, included iff w0 resp. w1 (0 or 1, secret).  Upstream
   multiplies and then keeps or drops the product with fp_cmov; here an
   excluded point contributes the factor 1 (fp_1), so both factors go into
   one fp_mul4, and the operation sequence still does not depend on w0, w1. */
static void __attribute__((noinline)) velu_pair(proj *Ab, proj *Qb,
    const fp *Psum, const fp *Pdif, long long Plen,
    const proj *M0, long long w0, const proj *M1, long long w1)
{
  fp d0, s0, d1, s1, a, b, t, x0, z0, x1, z1;
  fp_sub3(&d0, &M0->x, &M0->z);
  fp_add3(&s0, &M0->x, &M0->z);
  fp_sub3(&d1, &M1->x, &M1->z);
  fp_add3(&s1, &M1->x, &M1->z);
  x0 = fp_1; fp_cmov(&x0, &d0, w0);
  x1 = fp_1; fp_cmov(&x1, &d1, w1);
  fp_mul4(&Ab->x, &Ab->x, &x0, &x1);
  z0 = fp_1; fp_cmov(&z0, &s0, w0);
  z1 = fp_1; fp_cmov(&z1, &s1, w1);
  fp_mul4(&Ab->z, &Ab->z, &z0, &z1);
  for (long long h = 0;h < Plen;++h) {
    fp_mul3(&a, &d0, &Psum[h]);
    fp_mul3(&b, &s0, &Pdif[h]);
    x0 = fp_1; fp_add3(&t, &b, &a); fp_cmov(&x0, &t, w0);
    z0 = fp_1; fp_sub3(&t, &b, &a); fp_cmov(&z0, &t, w0);
    fp_mul3(&a, &d1, &Psum[h]);
    fp_mul3(&b, &s1, &Pdif[h]);
    x1 = fp_1; fp_add3(&t, &b, &a); fp_cmov(&x1, &t, w1);
    z1 = fp_1; fp_sub3(&t, &b, &a); fp_cmov(&z1, &t, w1);
    fp_mul4(&Qb[h].x, &Qb[h].x, &x0, &x1);
    fp_mul4(&Qb[h].z, &Qb[h].z, &z0, &z1);
  }
}
#endif

// precompute A24.x = A.x+2*A.z, A24.z = 4*A.z
void xA24(proj *A24,const proj *A)
{
  fp_double2(&A24->x, &A->z);
  fp_double2(&A24->z, &A24->x);
  fp_add2(&A24->x, &A->x);
}

void x2(proj *P2, proj const *P)
{
    fp_add3(&P2->x, &P->x, &P->z);
    fp_sq1(&P2->x);
    fp_sub3(&P2->z, &P->x, &P->z);
    fp_sq1(&P2->z);
}

void x2DBL(proj *Q, proj const *P2, const proj *A24, int Aaffine)
{
    fp a, b, c;
    fp_sub3(&c, &P2->x, &P2->z);
#ifdef CTIDH_HW_FPMUL
    if (!Aaffine) {
      /* Q.x = P2.x P2.z A24.z, Q.z = (A24.x c + A24.z P2.z) c */
      fp_mul4(&b, &P2->z, &A24->z, &c);
      fp_mul4(&a, &c, &c, &A24->x);
      fp_mul4(&Q->x, &P2->x, &P2->z, &A24->z);
      fp_add3(&Q->z, &a, &b);
      return;
    }
#endif
    if (Aaffine)
      fp_quadruple2(&b, &P2->z);
    else
      fp_mul3(&b, &A24->z, &P2->z);
    fp_mul3(&Q->x, &P2->x, &b);
    fp_mul3(&a, &c, &A24->x);
    fp_add2(&a, &b);
    fp_mul3(&Q->z, &a, &c);
}

void xDBLADD(proj *R, proj *S, proj const *P, proj const *Q, proj const *PQ, proj const *A24, int Aaffine)
{
    fp tmp0, tmp1, tmp2;

    fp_add3(&tmp0, &P->x, &P->z);
    fp_sub3(&tmp1, &P->x, &P->z);
    fp_sq2(&R->x, &tmp0);
    fp_sub3(&tmp2, &Q->x, &Q->z);
    fp_add3(&S->x, &Q->x, &Q->z);
    fp_mul2(&tmp0, &tmp2);
    fp_sq2(&R->z, &tmp1);
    fp_mul2(&tmp1, &S->x);
    fp_sub3(&tmp2, &R->x, &R->z);
    if (Aaffine)
      fp_quadruple1(&R->z);
    else
      fp_mul2(&R->z, &A24->z);
    fp_mul2(&R->x, &R->z);
    fp_mul3(&S->x, &A24->x, &tmp2);
    fp_sub3(&S->z, &tmp0, &tmp1);
    fp_add2(&R->z, &S->x);
    fp_add3(&S->x, &tmp0, &tmp1);
    fp_mul2(&R->z, &tmp2);
    fp_sq1(&S->z);
    fp_sq1(&S->x);
    fp_mul2(&S->z, &PQ->x);
    fp_mul2(&S->x, &PQ->z);
}

void xDBL(proj *Q, proj const *P, const proj *A24, int Aaffine)
{
    proj P2;
    x2(&P2, P);
    x2DBL(Q, &P2, A24, Aaffine);
}

void xADD(proj *S, proj const *P, proj const *Q, proj const *PQ)
{
    fp a, b, c, d;
    fp_add3(&a, &P->x, &P->z);
    fp_sub3(&b, &P->x, &P->z);
    fp_add3(&c, &Q->x, &Q->z);
    fp_sub3(&d, &Q->x, &Q->z);
    fp_mul2(&a, &d);
    fp_mul2(&b, &c);
    fp_add3(&c, &a, &b);
    fp_sub3(&d, &a, &b);
#ifdef CTIDH_HW_FPMUL
    fp_mul4(&S->x, &c, &c, &PQ->z);
    fp_mul4(&S->z, &d, &d, &PQ->x);
#else
    fp_sq1(&c);
    fp_sq1(&d);
    fp_mul3(&S->x, &PQ->z, &c);
    fp_mul3(&S->z, &PQ->x, &d);
#endif
}

// goal: Q = any point having same order as lP
// where prime l has chain dac,daclen with 0 <= daclen <= maxdaclen
// time depends on maxdaclen, but not dac or daclen
// this implementation does not necessarily return Q=lP
// can simply return P if it notices that P has order <l
// note that Q buffer can overlap P buffer
// XXX: skip copies in cases where dac and daclen are specified to be public
// XXX: skip copies by unrolling
void xMUL_dac(proj *Q, proj const *A24, int Aaffine, proj const *P, long long dac, long long daclen, long long maxdaclen)
{
  proj Pinput = *P; // keeping copy since Q can overlap P
  proj P1 = Pinput;
  proj P2; xDBL(&P2,&P1,A24,Aaffine);
  proj P3; xADD(&P3,&P2,&P1,&P1);
  long long collision = fp_iszero(&Pinput.z);

  for (;;) {
    long long want = 1+int64mask_negative(daclen);
    proj_cmov(Q,&P3,want);
    if (maxdaclen <= 0) break;

    // invariant: P1+P2 = P3
    // odd dac: want to replace P1,P2,P3 with P1,P3,P1+P3
    // even dac: want to replace P1,P2,P3 with P2,P3,P2+P3

    proj_cswap(&P1,&P2,1-(dac&1));
    // invariant: P1+P2 = P3
    // all cases: want to replace P1,P2,P3 with P1,P3,P1+P3

    collision |= want&fp_iszero(&P2.z);

    proj next;
    xADD(&next,&P3,&P1,&P2);
    P2 = P3;
    P3 = next;

    maxdaclen -= 1;
    daclen -= 1;
    CTIDH_VALUE_BARRIER(daclen);
    dac >>= 1;
  }

  proj_cmov(Q,&Pinput,collision);
  // in case of collision, input has the right order
}

/* Montgomery ladder. */
/* P must not be the unique point of order 2. */
/* k must have _at most_ kbits. */
void xMUL(proj *Q, proj const *A, int Aaffine, proj const *P, uintbig const *k, long long kbits)
{
    proj R = *P;
    proj A24;
    const proj Pcopy = *P; /* in case Q = P */

    Q->x = fp_1;
    Q->z = fp_0;

    xA24(&A24,A);

    long long prevbit = 0;
    while (kbits > 0) {
      --kbits;

      long long bit = uintbig_bit(k, kbits);
      long long bitxor = bit^prevbit;

      proj_cswap(Q, &R, bitxor);

      xDBLADD(Q, &R, Q, &R, &Pcopy, &A24, Aaffine);

      prevbit = bit;
    }
    proj_cswap(Q, &R, prevbit);
}

void xMUL_vartime(proj *Q, proj const *A, int Aaffine, proj const *P, uintbig const *k)
{
  long long kbits = BITS;
  while (kbits && !uintbig_bit(k,kbits-1)) --kbits;
  xMUL(Q,A,Aaffine,P,k,kbits);
}

/* replace x with x^k y^8 */
/* constant-time 2-bit window algorithm copied from qisog */
void powpow8mod(fp *x, const fp *y, uint64_t k, uint64_t kupper)
{
  long long bits = 5; /* XXX: also optimize smaller k */
  kupper >>= 5;
  while (kupper) { ++bits; kupper >>= 1; }

  fp x1 = *x;
  fp x2; fp_sq2(&x2,x);
  fp x3; fp_mul3(&x3,&x2,x);

  int xwritten = 0; /* otherwise *x is implicitly 1 */

  for (long long i = (bits - 1) & ~1;i >= 0;i -= 2) {
    if (xwritten) {
      fp_sq1(x);
      if (i == 2) fp_mul2(x,y);
      fp_sq1(x);
    }
    fp ram0 = fp_1;
    fp ram1 = x1;
    long long control1 = 1&(k>>(i+1));
    fp_cmov(&ram0,&x2,control1);
    fp_cmov(&ram1,&x3,control1);
    long long control0 = 1&(k>>i);
    fp_cmov(&ram0,&ram1,control0);

    if (xwritten)
      fp_mul2(x,&ram0);
    else
      *x = ram0;

    xwritten = 1;
  }
  assert(xwritten);
}

void biquad_precompute_point(fp *precomp,const proj *Q)
{
  /* XXX: can do S-M tradeoff */

  fp_sq2(&precomp[0],&Q->x);
  fp_sq2(&precomp[1],&Q->z);
  fp_mul3(&precomp[2],&Q->x,&Q->z);
  fp_add3(&precomp[3],&precomp[2],&precomp[2]);
  fp_sub3(&precomp[4],&precomp[0],&precomp[1]);
  fp_sub3(&precomp[5],&Q->x,&Q->z);
  fp_sq1(&precomp[5]);
}

void biquad_precompute_curve(fp *Aprecomp,const proj *P,const proj *A)
{
  fp Pplus; fp_add3(&Pplus,&P->x,&P->z);
  fp_sq1(&Pplus);
  fp PxPx; fp_sq2(&PxPx,&P->x);
  fp PzPz; fp_sq2(&PzPz,&P->z);
  fp PxPz2; fp_sub3(&PxPz2,&Pplus,&PxPx);
  fp_sub2(&PxPz2,&PzPz);

  fp_mul3(&Aprecomp[0],&A->z,&PxPx);
  fp_mul3(&Aprecomp[1],&A->z,&PzPz);
  fp_mul3(&Aprecomp[2],&A->z,&PxPz2);
  fp_mul3(&Aprecomp[3],&A->x,&PxPz2);

  fp t;
  fp_add3(&t,&Aprecomp[0],&Aprecomp[1]);
  fp_sub3(&Aprecomp[5],&t,&Aprecomp[2]);
  fp_add3(&Aprecomp[6],&t,&Aprecomp[2]);

  fp_add3(&Aprecomp[7],&Aprecomp[3],&Aprecomp[6]);
  fp_neg1(&Aprecomp[7]);

  fp_sub3(&Aprecomp[4],&Aprecomp[0],&Aprecomp[1]);
}

void biquad_postcompute_curve(fp *outplus,fp *outminus,const fp *Aprecomp)
{
  outplus[0] = Aprecomp[5];
  outplus[2] = Aprecomp[5];
  outminus[0] = Aprecomp[6];
  outminus[2] = Aprecomp[6];

  fp_add3(&outplus[1],&Aprecomp[7],&Aprecomp[7]);
  fp_add3(&outminus[1],&Aprecomp[5],&Aprecomp[3]);
  fp_double1(&outminus[1]);
}

void biquad_postcompute_point(fp *out,const fp *precomp,const fp *Aprecomp)
{
  fp v;

  fp_mul3(&out[1],&Aprecomp[7],&precomp[3]);
  fp_mul3(&v,&Aprecomp[2],&precomp[5]);
  fp_sub2(&out[1],&v);

  fp_mul3(&out[2],&Aprecomp[0],&precomp[1]);
  fp_mul3(&v,&Aprecomp[2],&precomp[2]);
  fp_sub2(&out[2],&v);
  fp_mul3(&v,&Aprecomp[1],&precomp[0]);
  fp_add2(&out[2],&v);

  fp_mul3(&out[0],&Aprecomp[4],&precomp[4]);
  fp_add2(&out[0],&out[2]);
}

/*
 * anonlib: biquad_postcompute_point on the 6 stored Aprecomp entries
 * A6 = {A[0],A[1],A[2],A[4],A[5],A[7]} (same operations).
 */
static void biquad_postcompute_point6(fp *out,const fp *precomp,const fp *A6)
{
  fp v;

  fp_mul3(&out[1],&A6[5],&precomp[3]);
  fp_mul3(&v,&A6[2],&precomp[5]);
  fp_sub2(&out[1],&v);

  fp_mul3(&out[2],&A6[0],&precomp[1]);
  fp_mul3(&v,&A6[2],&precomp[2]);
  fp_sub2(&out[2],&v);
  fp_mul3(&v,&A6[1],&precomp[0]);
  fp_add2(&out[2],&v);

  fp_mul3(&out[0],&A6[3],&precomp[4]);
  fp_add2(&out[0],&out[2]);
}

/*
 * anonlib: slot of point index s in xISOG_matryoshka's compact table.
 * sqrtvelu layout: [0,bs) odd baby steps s=2i+1 (i<bs); [bs,bs+E) even
 * points s=2i+2 (i<E); bs+E: s=2; bs+E+1: s=4bs; then the giant steps
 * s=2bs(2j+1) (j<gs); last: a scratch slot for 6bs when gs < 2 (upstream
 * computes that point unconditionally but then does not use it).  Lower
 * slots win where categories overlap, matching the order of upstream's
 * rules.  Plain Velu: slot = s.  All public data.
 */
static inline long long mslot(long long sqrtvelu,long long bs,long long gs,long long E,long long s)
{
  if (!sqrtvelu) return s;
  if (s & 1) { assert(s < 2*bs); return s/2; }
  if (s/2-1 < E) return bs+(s/2-1);
  if (s == 2) return bs+E;
  if (s == 4*bs) return bs+E+1;
  assert(s % (4*bs) == 2*bs);
  if (s/(4*bs) >= gs) { assert(s == 6*bs); return bs+E+2+gs; }   /* scratch */
  return bs+E+2+s/(4*bs);
}

/*
 * anonlib: fills xISOG_matryoshka's compact point table M (upstream code,
 * moved here unchanged so the caller can scope the table's lifetime).
 */
static void xISOG_points(proj *M,int *Minit,long long msn,long long sqrtvelu,
                         long long bs,long long gs,long long msE,
                         const proj *K,const proj *A24,long long kupper)
{
#define MI(s) mslot(sqrtvelu,bs,gs,msE,(s))
    for (long long s = 0;s < msn;++s) Minit[s] = 0;

    M[MI(1)] = *K; Minit[MI(1)] = 1;
    xDBL(&M[MI(2)],K,A24,0); Minit[MI(2)] = 1;

    if (sqrtvelu) {
      for (long long s = 3;s < kupper;++s) {
        if (s & 1) {
          long long i = s/2;
          assert(s == 2*i+1);
          if (i < bs) {
            if (s == 3) {
              assert(Minit[MI(1)]);
              assert(Minit[MI(2)]);
              xADD(&M[MI(s)],&M[MI(2)],&M[MI(1)],&M[MI(1)]);
              Minit[MI(s)] = 1;
              continue;
            }
            assert(Minit[MI(s-2)]);
            assert(Minit[MI(s-4)]);
            assert(Minit[MI(2)]);
            xADD(&M[MI(s)],&M[MI(s-2)],&M[MI(2)],&M[MI(s-4)]);
            Minit[MI(s)] = 1;
            continue;
          }
        } else {
          long long i = s/2-1;
          assert(s == 2*i+2);
          if (i < (kupper-1)/2-2*bs*gs) {
            if (s == 4) {
              assert(Minit[MI(2)]);
              xDBL(&M[MI(s)],&M[MI(2)],A24,0);
              Minit[MI(s)] = 1;
              continue;
            }
            assert(Minit[MI(s-2)]);
            assert(Minit[MI(s-4)]);
            assert(Minit[MI(2)]);
            xADD(&M[MI(s)],&M[MI(s-2)],&M[MI(2)],&M[MI(s-4)]);
            Minit[MI(s)] = 1;
            continue;
          }
        }
  
        if (bs > 0) {
          if (s == 2*bs) {
            assert(Minit[MI(bs-1)]);
            assert(Minit[MI(bs+1)]);
            assert(Minit[MI(2)]);
            xADD(&M[MI(s)],&M[MI(bs+1)],&M[MI(bs-1)],&M[MI(2)]);
            Minit[MI(s)] = 1;
            continue;
          } else if (s == 4*bs) {
            assert(Minit[MI(2*bs)]);
            xDBL(&M[MI(s)],&M[MI(2*bs)],A24,0);
            Minit[MI(s)] = 1;
            continue;
          } else if (s == 6*bs) {
            assert(Minit[MI(2*bs)]);
            assert(Minit[MI(4*bs)]);
            xADD(&M[MI(s)],&M[MI(4*bs)],&M[MI(2*bs)],&M[MI(2*bs)]);
            Minit[MI(s)] = 1;
            continue;
          } else if (s%(4*bs) == 2*bs) {
            long long j = s/(4*bs);
            assert(s == 2*bs*(2*j+1));
            if (j < gs) {
              assert(Minit[MI(s-4*bs)]);
              assert(Minit[MI(s-8*bs)]);
              assert(Minit[MI(4*bs)]);
              xADD(&M[MI(s)],&M[MI(s-4*bs)],&M[MI(4*bs)],&M[MI(s-8*bs)]);
              Minit[MI(s)] = 1;
              continue;
            }
          }
        }
      }
    } else {
      for (long long i = 3;i <= (kupper-1)/2;++i) {
	Minit[MI(i)] = 1;
        xADD(&M[MI(i)],&M[MI(i-1)],K,&M[MI(i-2)]);
      }
    }
#undef MI
}

/* computes the isogeny with kernel point K of order k */
/* returns the new curve coefficient A and the images of P[0],P[1],...,P[Plen-1] */
/* k is odd; klower <= k <= kupper */
/* goal here is for timing to not leak k */
void xISOG_matryoshka(proj *A, proj *P, long long Plen, proj const *K, long long k, long long klower, long long kupper)
{
    assert (3 <= klower);
    assert (klower&1);
    assert (kupper&1);

    long long sqrtvelu = 0;
    long long bs = 0;
    long long gs = 0;

    steps(&bs,&gs,klower);
    if (bs) {
      sqrtvelu = 1;
      assert(bs > 0);
      assert(gs > 0);
      assert(!(bs&1));
    }

    fp tmp0, tmp1, tmp2, tmp3, tmp4;

    proj A24;
    proj Aed; // twisted Edwards curve coefficients
    fp_double2(&Aed.z, &A->z);
    fp_add3(&Aed.x, &A->x, &Aed.z);
    A24.x = Aed.x;
    fp_double2(&A24.z,&Aed.z);
    fp_sub3(&Aed.z, &A->x, &Aed.z);
   
    /* anonlib: memory layout.  Upstream allocates proj M[kupper]
       (XXX: use less space); here
       - M is compact: MI() maps each index that is used to its own slot;
       - in the sqrtvelu case the baby/giant-step points live only until TI
         and Aprecomp are built; the E leftover even points are copied out;
       - T1 and Tminus1 share one buffer (computed one after the other), and
         TPinv is TP reversed in place; Aprecomp keeps 6 of its 8 entries.
       The field operations are exactly upstream's (some independent ones
       are reordered), so results and operation counts are unchanged. */
    long long msE = sqrtvelu ? (kupper-1)/2-2*bs*gs : 0;
    long long msn = sqrtvelu ? bs+msE+2+gs+1 : (kupper-1)/2+1;
#define MI(s) mslot(sqrtvelu,bs,gs,msE,(s))

    proj Abatch;
    Abatch.x = fp_1;
    Abatch.z = fp_1;
    proj Qbatch[Plen];
    for (long long h = 0;h < Plen;++h) {
      Qbatch[h].x = fp_1;
      Qbatch[h].z = fp_1;
    }
    fp Psum[Plen], Pdif[Plen];
    for (long long h = 0;h < Plen;++h) {
      fp_add3(&Psum[h], &P[h].x, &P[h].z);   //precomputations
      fp_sub3(&Pdif[h], &P[h].x, &P[h].z);
    }

    if (sqrtvelu) {
      long long TIlen = 2*bs+poly_tree1size(bs);
      fp TI[TIlen];
      /* Aprecomp entries 0,1,2,4,5,7 per giant step: entries 3 and 6 only
         feed Tminus1, which is built right away */
      fp Apre[gs][6];
      fp T[3*gs];                     /* Tminus1, then T1, then TP */
      proj Mrem[msE > 0 ? msE : 1];   /* M[2i+2], i < msE */

      {
        int Minit[msn];
        proj M[msn];
        xISOG_points(M,Minit,msn,sqrtvelu,bs,gs,msE,K,&A24,kupper);

        for (long long i = 0;i < bs;++i) {
          assert(Minit[MI(2*i+1)]);
          fp_neg2(&TI[2*i],&M[MI(2*i+1)].x);
          TI[2*i+1] = M[MI(2*i+1)].z;
        }
        for (long long j = 0;j < gs;++j) {
          assert(Minit[MI(2*bs*(2*j+1))]);
          fp Aprecomp[8];
          biquad_precompute_curve(Aprecomp,&M[MI(2*bs*(2*j+1))],A);
          Apre[j][0] = Aprecomp[0];
          Apre[j][1] = Aprecomp[1];
          Apre[j][2] = Aprecomp[2];
          Apre[j][3] = Aprecomp[4];
          Apre[j][4] = Aprecomp[5];
          Apre[j][5] = Aprecomp[7];
          /* Tminus1 part of biquad_postcompute_curve */
          T[3*j] = Aprecomp[6];
          T[3*j+2] = Aprecomp[6];
          fp_add3(&T[3*j+1],&Aprecomp[5],&Aprecomp[3]);
          fp_double1(&T[3*j+1]);
        }
        for (long long i = 0;i < msE;++i) {
          assert(Minit[MI(2*i+2)]);
          Mrem[i] = M[MI(2*i+2)];
        }
      }

      poly_tree1(TI+2*bs,TI,bs);

      long long precompsize = poly_multieval_precomputesize(bs,2*gs+1);
      fp precomp[precompsize];
      poly_multieval_precompute(precomp,bs,2*gs+1,TI,TI+2*bs);

      fp v[bs];

      /* Tminus1 (built above) -> Abatch.z */
      poly_multiprod2_selfreciprocal(T,gs);
      poly_multieval_postcompute(v,bs,T,2*gs+1,TI,TI+2*bs,precomp);
      fp_prod(&Abatch.z,v,bs);

      /* T1 part of biquad_postcompute_curve -> Abatch.x */
      for (long long j = 0;j < gs;++j) {
        T[3*j] = Apre[j][4];
        T[3*j+2] = Apre[j][4];
        fp_add3(&T[3*j+1],&Apre[j][5],&Apre[j][5]);
      }
      poly_multiprod2_selfreciprocal(T,gs);
      poly_multieval_postcompute(v,bs,T,2*gs+1,TI,TI+2*bs,precomp);
      fp_prod(&Abatch.x,v,bs);

      for (long long h = 0;h < Plen;++h) {
        fp Pprecomp[6];
        biquad_precompute_point(Pprecomp,&P[h]);

        fp *TP = T;
        for (long long j = 0;j < gs;++j)
          biquad_postcompute_point6(TP+3*j,Pprecomp,Apre[j]);
        poly_multiprod2(TP,gs);

        poly_multieval_postcompute(v,bs,TP,2*gs+1,TI,TI+2*bs,precomp);
        fp_prod(&Qbatch[h].z,v,bs);

        /* TPinv[j] = TP[2*gs-j], in place */
        for (long long j = 0;j < gs;++j) {
          fp t = TP[j];
          TP[j] = TP[2*gs-j];
          TP[2*gs-j] = t;
        }

        poly_multieval_postcompute(v,bs,TP,2*gs+1,TI,TI+2*bs,precomp);
        fp_prod(&Qbatch[h].x,v,bs);
      }

      long long ignore = (k-1)/2-2*bs*gs; /* skip i >= ignore */

      long long i0 = 0;
#ifdef CTIDH_HW_FPMUL
      for (;i0 + 1 < (kupper-1)/2-2*bs*gs;i0 += 2) {
        long long ib0 = i0, ib1 = i0 + 1;   /* barriers, as below */
        CTIDH_VALUE_BARRIER(ib0);
        CTIDH_VALUE_BARRIER(ib1);
        velu_pair(&Abatch,Qbatch,Psum,Pdif,Plen,
                  &Mrem[i0],-((ib0-ignore)>>61),&Mrem[i0+1],-((ib1-ignore)>>61));
      }
#endif
      for (long long i = i0;i < (kupper-1)/2-2*bs*gs;++i) {
        /* anonlib: barrier, else GCC turns i-ignore (ignore depends on the
           secret k) into the loop's induction variable and tests the public
           bound through it (flagged by TIMECOP) */
        long long ib = i;
        CTIDH_VALUE_BARRIER(ib);
        long long want = -((ib-ignore)>>61); /* 61 to reduce risk of compiler doing something silly */
        fp_sub3(&tmp4, &Mrem[i].x, &Mrem[i].z);
        fp_add3(&tmp3, &Mrem[i].x, &Mrem[i].z);
        fp_mul3(&tmp2,&Abatch.x,&tmp4);
        fp_cmov(&Abatch.x,&tmp2,want);
        fp_mul3(&tmp2,&Abatch.z,&tmp3);
        fp_cmov(&Abatch.z,&tmp2,want);
        for (long long h = 0;h < Plen;++h) {
          fp_mul3(&tmp1, &tmp4, &Psum[h]);
          fp_mul3(&tmp0, &tmp3, &Pdif[h]);
          fp_add3(&tmp2, &tmp0, &tmp1);
          fp_mul2(&tmp2,&Qbatch[h].x);
          fp_cmov(&Qbatch[h].x,&tmp2,want);
          fp_sub3(&tmp2, &tmp0, &tmp1);
          fp_mul2(&tmp2,&Qbatch[h].z);
          fp_cmov(&Qbatch[h].z,&tmp2,want);
        }
      }
    } else {
      int Minit[msn];
      proj M[msn];
      xISOG_points(M,Minit,msn,sqrtvelu,bs,gs,msE,K,&A24,kupper);
      long long ignore = (k+1)/2; /* skip i >= ignore */

      assert(Minit[MI(1)]);
      fp_sub3(&tmp4, &M[MI(1)].x, &M[MI(1)].z);
      fp_add3(&tmp3, &M[MI(1)].x, &M[MI(1)].z);
      Abatch.x = tmp4;
      Abatch.z = tmp3;
      for (long long h = 0;h < Plen;++h) {
        fp_mul3(&tmp1, &tmp4, &Psum[h]);
        fp_mul3(&tmp0, &tmp3, &Pdif[h]);
        fp_add3(&Qbatch[h].x, &tmp0, &tmp1);
        fp_sub3(&Qbatch[h].z, &tmp0, &tmp1);
      }

      long long i0 = 2;
#ifdef CTIDH_HW_FPMUL
      for (;i0 + 1 <= (kupper-1)/2;i0 += 2) {
        long long ib0 = i0, ib1 = i0 + 1;   /* barriers, as below */
        CTIDH_VALUE_BARRIER(ib0);
        CTIDH_VALUE_BARRIER(ib1);
        assert(Minit[MI(i0)]);
        assert(Minit[MI(i0+1)]);
        velu_pair(&Abatch,Qbatch,Psum,Pdif,Plen,
                  &M[MI(i0)],-((ib0-ignore)>>61),&M[MI(i0+1)],-((ib1-ignore)>>61));
      }
#endif
      for (long long i = i0;i <= (kupper-1)/2;++i) {
        long long ib = i;               /* anonlib: barrier, as above */
        CTIDH_VALUE_BARRIER(ib);
        long long want = -((ib-ignore)>>61);

        assert(Minit[MI(i)]);
        fp_sub3(&tmp4, &M[MI(i)].x, &M[MI(i)].z);
        fp_add3(&tmp3, &M[MI(i)].x, &M[MI(i)].z);
        fp_mul3(&tmp2,&Abatch.x,&tmp4);
        fp_cmov(&Abatch.x,&tmp2,want);
        fp_mul3(&tmp2,&Abatch.z,&tmp3);
        fp_cmov(&Abatch.z,&tmp2,want);
        for (long long h = 0;h < Plen;++h) {
          fp_mul3(&tmp1, &tmp4, &Psum[h]);
          fp_mul3(&tmp0, &tmp3, &Pdif[h]);
          fp_add3(&tmp2, &tmp0, &tmp1);
          fp_mul2(&tmp2,&Qbatch[h].x);
          fp_cmov(&Qbatch[h].x,&tmp2,want);
          fp_sub3(&tmp2, &tmp0, &tmp1);
          fp_mul2(&tmp2,&Qbatch[h].z);
          fp_cmov(&Qbatch[h].z,&tmp2,want);
        }
      }
    }


    for (long long h = 0;h < Plen;++h) {
      // point evaluation
#ifdef CTIDH_HW_FPMUL
      fp_mul4(&P[h].x, &Qbatch[h].x, &Qbatch[h].x, &P[h].x);
      fp_mul4(&P[h].z, &Qbatch[h].z, &Qbatch[h].z, &P[h].z);
#else
      fp_sq1(&Qbatch[h].x);
      fp_sq1(&Qbatch[h].z);
      fp_mul2(&P[h].x, &Qbatch[h].x);
      fp_mul2(&P[h].z, &Qbatch[h].z);
#endif
    }

    powpow8mod(&Aed.x,&Abatch.z,k,kupper);
    powpow8mod(&Aed.z,&Abatch.x,k,kupper);

    //compute Montgomery params
    fp_add3(&A->x, &Aed.x, &Aed.z);
    fp_sub3(&A->z, &Aed.x, &Aed.z);
    fp_double1(&A->x);
#undef MI
}

void xISOG(proj *A, proj *P, long long Plen, proj const *K, long long k)
{
  xISOG_matryoshka(A,P,Plen,K,k,k,k);
}

// replace x with x^k
void exp_by_squaring_(fp* x, uint64_t k)
{
        fp result1 = fp_1;

    while (k)
    {
        if (k & 1){
          fp_mul2(&result1, x);
        }
        fp_sq1(x);
        k >>= 1;
    }

    fp_cswap(&result1, x, 1);

}

void xISOG_old(proj *A, proj *P, proj const *K, long long k)
{
    assert (k >= 3);
    assert (k % 2 == 1);

    fp tmp0, tmp1, tmp2, Psum, Pdif;
    proj Q, Aed, prod;

    fp_add3(&Aed.z, &A->z, &A->z);  //compute twisted Edwards curve coefficients
    fp_add3(&Aed.x, &A->x, &Aed.z);
    fp_sub3(&Aed.z, &A->x, &Aed.z);
   
    fp_add3(&Psum, &P->x, &P->z);   //precomputations
    fp_sub3(&Pdif, &P->x, &P->z);

    fp_sub3(&prod.x, &K->x, &K->z);
    fp_add3(&prod.z, &K->x, &K->z);
    
    fp_mul3(&tmp1, &prod.x, &Psum);
    fp_mul3(&tmp0, &prod.z, &Pdif);
    fp_add3(&Q.x, &tmp0, &tmp1);
    fp_sub3(&Q.z, &tmp0, &tmp1);

    proj M[k];
    proj A24;
    xA24(&A24,A);

    M[0] = *K;
    xDBL(&M[1],K,&A24,0);
    for (long long i = 2; i < k / 2; ++i) {
        xADD(&M[i], &M[(i - 1)], K, &M[(i - 2)]);
    }

    for (long long i = 1; i < k / 2; ++i) {
        fp_sub3(&tmp1, &M[i].x, &M[i].z);
            fp_add3(&tmp0, &M[i].x, &M[i].z);
        fp_mul2(&prod.x, &tmp1);
        fp_mul2(&prod.z, &tmp0);
            fp_mul2(&tmp1, &Psum);
            fp_mul2(&tmp0, &Pdif);
            fp_add3(&tmp2, &tmp0, &tmp1);
        fp_mul2(&Q.x, &tmp2);
            fp_sub3(&tmp2, &tmp0, &tmp1);
        fp_mul2(&Q.z, &tmp2);

    }


    // point evaluation
    fp_sq1(&Q.x);
    fp_sq1(&Q.z);
    fp_mul2(&P->x, &Q.x);
    fp_mul2(&P->z, &Q.z);

    //compute Aed.x^k, Aed.z^k
    exp_by_squaring_(&Aed.x, k);
    exp_by_squaring_(&Aed.z, k);

    //compute prod.x^8, prod.z^8
    fp_sq1(&prod.x);
    fp_sq1(&prod.x);
    fp_sq1(&prod.x);
    fp_sq1(&prod.z);
    fp_sq1(&prod.z);
    fp_sq1(&prod.z);

    //compute image curve parameters
    fp_mul2(&Aed.z, &prod.x);
    fp_mul2(&Aed.x, &prod.z);

    //compute Montgomery params
    fp_add3(&A->x, &Aed.x, &Aed.z);
    fp_sub3(&A->z, &Aed.x, &Aed.z);
    fp_add2(&A->x, &A->x);
}
