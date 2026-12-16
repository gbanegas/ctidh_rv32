/*
 * Portable constant-time int32 sorting network, from djbsort (public
 * domain, D. J. Bernstein).  Replaces high-ctidh's AVX2 version.
 * Data-oblivious: the sequence of compare-exchanges depends only on n.
 */

#include "int32_sort.h"
#define int32 int32_t

/* branch-free min/max: a = min(a,b), b = max(a,b) */
#define int32_MINMAX(a,b) \
do { \
  int32_t ab = (b) ^ (a); \
  int32_t c = (int32_t) ((int64_t) (b) - (int64_t) (a)); \
  c ^= ab & (c ^ (b)); \
  c >>= 31; \
  c &= ab; \
  (a) ^= c; \
  (b) ^= c; \
} while(0)

void int32_sort(int32 *x,long long n)
{
  long long top,p,q,r,i;

  if (n < 2) return;
  top = 1;
  while (top < n - top) top += top;

  for (p = top;p > 0;p >>= 1) {
    for (i = 0;i < n - p;++i)
      if (!(i & p))
        int32_MINMAX(x[i],x[i+p]);
    i = 0;
    for (q = top;q > p;q >>= 1) {
      for (;i < n - q;++i) {
        if (!(i & p)) {
          int32 a = x[i + p];
          for (r = q;r > p;r >>= 1)
            int32_MINMAX(a,x[i+r]);
          x[i + p] = a;
        }
      }
    }
  }
}
