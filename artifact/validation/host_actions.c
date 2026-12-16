/* host_actions.c -- per-action operation counts of the CTIDH group action
   on the host, with a fresh random private key for every action.
   Prints one line per action: "act <i> mulsq <n> sq <n> addsub <n>". */
#include <stdio.h>
#include <stdlib.h>
#include "csidh.h"
#include "fp.h"
int main(int argc, char **argv)
{
  int n = argc > 1 ? atoi(argv[1]) : 1000;
  private_key priv; public_key out;
  for (int i = 0; i < n; i++) {
    csidh_private(&priv);
    fp_mulsq_count = fp_sq_count = fp_addsub_count = 0;
    action(&out, &base, &priv);
    printf("act %d mulsq %lld sq %lld addsub %lld\n", i,
           fp_mulsq_count, fp_sq_count, fp_addsub_count);
  }
  return 0;
}
