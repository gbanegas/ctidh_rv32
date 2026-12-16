/*
 * crypto_classify / crypto_declassify.
 *
 * On the target these are no-ops.  On a host build with -DTIMECOP and
 * valgrind they mark data as secret (undefined) / public (defined), so
 * valgrind's memcheck flags any branch or memory index that depends on a
 * secret, exactly like high-ctidh's "make timecop".
 */

#ifdef TIMECOP
#include <valgrind/memcheck.h>
#endif

#include "crypto_classify.h"
#include "crypto_declassify.h"

void crypto_classify(void *x,unsigned long long xlen)
{
#ifdef TIMECOP
  VALGRIND_MAKE_MEM_UNDEFINED(x,xlen);
#else
  (void) x; (void) xlen;
#endif
}

void crypto_declassify(void *x,unsigned long long xlen)
{
#ifdef TIMECOP
  VALGRIND_MAKE_MEM_DEFINED(x,xlen);
#else
  (void) x; (void) xlen;
#endif
}
