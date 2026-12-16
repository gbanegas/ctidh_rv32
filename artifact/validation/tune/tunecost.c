/* tunecost.c — choose the sqrt-Velu step sizes (bs, gs) per prime by a
 * weighted operation-cost model instead of the multiplication count alone.
 *
 *   tunecost <w_mul> <w_sq> <w_addsub>
 *
 * Adapted from high-ctidh's tunemults.c (public domain): same candidate
 * set and setup, but the cost of one isogeny is
 *     w_mul * (mulsq - sq) + w_sq * sq + w_addsub * addsub
 * from the port's operation counters (exact and data-independent for a
 * given prime and (bs, gs), so one run per candidate suffices).  Output is
 * tunemults' format, "l bs gs cost baseline", for high-ctidh's tune2c.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mont.h"
#include "steps.h"
#include "primes.h"

static double w_mul, w_sq, w_as;

static double cost_since(long long m0, long long s0, long long a0)
{
  long long m = fp_mulsq_count - m0, s = fp_sq_count - s0, a = fp_addsub_count - a0;
  return w_mul * (double) (m - s) + w_sq * (double) s + w_as * (double) a;
}

static void isog_setup(proj *A,proj *P,proj *K,long long k)
{
  A->x = fp_0;
  A->z = fp_1;

  for (;;) {
    fp_random(&P->x);
    fp_random(&P->z);

    uintbig cof = uintbig_1;
    uintbig_mul3_64(&cof, &cof, 4);
    for (long long i = 0;i < primes_num;++i)
      if (primes[i] != k)
        uintbig_mul3_64(&cof, &cof, primes[i]);

    xMUL_vartime(K,A,0,P,&cof);

    if (memcmp(&K->z, &fp_0, sizeof(fp))) break;
  }

  uintbig cof = uintbig_1;
  uintbig_mul3_64(&cof, &cof, k);
  xMUL_vartime(P,A,0,K,&cof);
  if (memcmp(&P->z, &fp_0, sizeof(fp))) abort();

  fp_random(&P->x);
  fp_random(&P->z);
}

int main(int argc, char **argv)
{
  proj A, P, K;
  if (argc != 4) { fprintf(stderr, "usage: tunecost w_mul w_sq w_addsub\n"); return 2; }
  w_mul = atof(argv[1]); w_sq = atof(argv[2]); w_as = atof(argv[3]);

  for (long long lpos = 0;lpos < primes_num;++lpos) {
    long long l = primes[lpos];
    long long m0, s0, a0;

    isog_setup(&A,&P,&K,l);
    m0 = fp_mulsq_count; s0 = fp_sq_count; a0 = fp_addsub_count;
    xISOG_old(&A,&P,&K,l);
    double baseline = cost_since(m0, s0, a0);

    long long bestbs = 0, bestgs = 0;
    double best = -1;

    for (long long bs = 0;bs <= 32;bs += 2) {
      for (long long gs = 0;;++gs) {
        if (!gs) if (bs) continue;
        if (!bs) if (gs) break;
        if (2*bs*gs > (l-1)/2) break;
        if (gs > 2*bs) continue;
        if (bs > 3*gs) continue;

        steps_override(bs,gs);
        isog_setup(&A,&P,&K,l);
        m0 = fp_mulsq_count; s0 = fp_sq_count; a0 = fp_addsub_count;
        xISOG(&A,&P,1,&K,l);
        double c = cost_since(m0, s0, a0);

        if (best < 0 || c < best) { bestbs = bs; bestgs = gs; best = c; }
      }
    }
    printf("%lld %lld %lld %lld %lld\n", l, bestbs, bestgs, (long long) best, (long long) baseline);
    fflush(stdout);
  }
  return 0;
}
