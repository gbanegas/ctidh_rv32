/* host_diff.c — differential test: links against either high-ctidh (x86 asm, -DORIG) or this port (portable C); same xorshift RNG; prints hex.  See 02_field_diff.sh. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "csidh.h"

static uint64_t s = 0x0123456789abcdefULL;
static uint8_t nextbyte(void){ s ^= s<<13; s ^= s>>7; s ^= s<<17; return (uint8_t)(s>>24); }
static void fill(void *x, size_t l){ uint8_t *p=x; for(size_t i=0;i<l;i++) p[i]=nextbyte(); }
#ifdef ORIG
void randombytes(void *x, size_t l){ fill(x,l); }
#else
int PQCLEAN_randombytes(uint8_t *x, size_t l){ fill(x,l); return 0; }
#endif
static void hex(const char *t, const void *x, size_t l){ const uint8_t *p=x; printf("%s ",t); for(size_t i=0;i<l;i++) printf("%02x",p[i]); printf("\n"); }

int main(int argc, char **argv){
  int nfield = 20000, nkex = argc>1 ? atoi(argv[1]) : 2;
  /* field ops on random reduced elements, plus edge cases */
  for (int i=0;i<nfield;i++){
    fp a,b,r;
    fp_random(&a); fp_random(&b);
    if (i==0){ a=fp_0; } if (i==1){ b=fp_0; } if (i==2){ fp_sub3(&a,&fp_0,&fp_1); b=a; }
    if (i==3){ fp_sub3(&a,&fp_0,&fp_1); fp_sub3(&b,&fp_0,&fp_2); }
    fp_mul3(&r,&a,&b); hex("mul",&r,sizeof r);
    fp_sq2(&r,&a); hex("sq",&r,sizeof r);
    fp_add3(&r,&a,&b); hex("add",&r,sizeof r);
    fp_sub3(&r,&a,&b); hex("sub",&r,sizeof r);
    r=a; fp_cswap(&r,&b,i&1); hex("csw",&r,sizeof r);
    if (i%500==0){ r=a; fp_inv(&r); hex("inv",&r,sizeof r); r=a; long long q=fp_sqrt(&r); printf("sqrt %lld\n",q); hex("sqr",&r,sizeof r);}
  }
  for (int i=0;i<nkex;i++){
    private_key ska, skb; public_key pka, pkb, ssa, ssb;
    csidh_private(&ska); csidh_private(&skb);
    action(&pka,&base,&ska); action(&pkb,&base,&skb);
    int va = csidh(&ssa,&pkb,&ska), vb = csidh(&ssb,&pka,&skb);
    hex("ska",ska.e,sizeof ska.e); hex("pka",&pka,sizeof pka); hex("ssa",&ssa,sizeof ssa);
    printf("valid %d %d match %d\n", va, vb, !memcmp(&ssa,&ssb,sizeof ssa));
  }
  /* invalid key must be rejected */
  public_key bad; memset(&bad,0,sizeof bad); bad.A.x.c[0]=5; private_key sk; csidh_private(&sk); public_key o;
  printf("bad valid %d\n", (int)csidh(&o,&bad,&sk));
  return 0;
}
