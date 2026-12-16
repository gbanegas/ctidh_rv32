/* kat_orig.c — replays test/test_nike.c's call sequence through the original
   high-ctidh x86-64 build, with the framework PRNG (common/randombytes.c).
   Prints pk_a and ss in the same format as test_nike.c. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "csidh.h"
int PQCLEAN_randombytes(uint8_t *x, size_t n);
void randombytes(void *x, size_t l) { PQCLEAN_randombytes(x, l); }
static void hex(const char *t, const void *x){ const uint8_t *p=x; int n=(int)sizeof(fp); for(int o=0;o<n;o+=64){ printf("%s ", o ? "       " : t); for(int i=o;i<o+64&&i<n;i++) printf("%02x",p[i]); printf("\n"); } }
int main(void){
  private_key a,b; public_key pa,pb,sa,sb;
  csidh_private(&a); action(&pa,&base,&a);
  csidh_private(&b); action(&pb,&base,&b);
  csidh(&sa,&pb,&a);
  hex("  pk_a:",&pa); hex("  ss:  ",&sa);
  return 0;
}
