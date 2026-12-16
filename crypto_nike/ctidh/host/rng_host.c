/* Host-only RNG for the TIMECOP check (Linux getrandom). */
#include <stdint.h>
#include <stddef.h>
#include <sys/random.h>
int PQCLEAN_randombytes(uint8_t *x, size_t l){ size_t i=0; while(i<l){ ssize_t n=getrandom(x+i,l-i,0); if(n<=0) return -1; i+=n;} return 0; }
