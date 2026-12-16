#ifndef CTIDH_BARRIER_H
#define CTIDH_BARRIER_H

/*
 * anonlib: value barrier.  The empty asm makes x opaque to the optimiser,
 * which then cannot
 *   - recognise a 0/-1 mask as a boolean and turn masked selection back
 *     into a branch, cmov or secret-indexed load (clang does this to
 *     fp_cswap / fp_cmov and to the comparison in random_coin), or
 *   - merge a secret value into the induction variable of a loop with a
 *     public bound (GCC does this in xMUL_dac and xISOG_matryoshka).
 * All of these were found with TIMECOP (crypto_nike/ctidh/host).
 */
#if defined(__GNUC__)
#define CTIDH_VALUE_BARRIER(x) __asm__("" : "+r"(x))
#else
#define CTIDH_VALUE_BARRIER(x) ((void) 0)
#endif

#endif
