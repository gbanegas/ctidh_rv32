/* address_audit_selftest.c -- 15_rv32_address_audit.sh checks that the audit
   flags the two secret-indexed accesses (lookup, pick) and not the masked
   selection or the pointer loop. */
#include <stdint.h>
static const uint8_t sbox[16] = {3,1,4,1,5,9,2,6,5,3,5,8,9,7,9,3};
uint32_t lookup(uint32_t secret) { return sbox[secret & 15]; }
uint32_t pick(const uint32_t *a, const uint32_t *b, uint32_t bit)
{ const uint32_t *t[2] = {a, b}; return t[bit & 1][0]; }
uint32_t masked(const uint32_t *a, const uint32_t *b, uint32_t bit)
{ uint32_t m = -(bit & 1); return (a[0] & ~m) | (b[0] & m); }
uint32_t loop(const uint32_t *a, int n) { uint32_t s = 0; for (int i = 0; i < n; i++) s += a[i]; return s; }
