#!/usr/bin/env bash
# 14_host_actions.sh -- operation counts of many host actions with random
# keys (2000 for CTIDH-511/512, 1000 for CTIDH-1024/2048), from the same C
# code and step tables as the RV32 builds.  Logs: data/raw/host-actions/.
# Summary: python3 scripts/host_actions.py data/raw/host-actions/*.log
source "$(dirname "$0")/common.sh"
OUT=$PAPER/data/raw/host-actions; mkdir -p "$OUT"
C=$REPO/crypto_nike/ctidh
for B in 511 512 1024 2048; do
  P=$([ $B = 1024 ] && echo p1024 || { [ $B = 2048 ] && echo p2048 || echo p512; })
  N=$([ $B -le 512 ] && echo 2000 || echo 1000)
  gcc -O2 -fwrapv -DBITS=$B -I"$C" -o "$WORK/host_actions$B" "$HERE/host_actions.c" \
      "$C/host/rng_host.c" "$C"/{uintbig,fp,steps,poly,mont,elligator,skgen,validate,csidh,random,int32_sort,ctidh_ct}.c \
      "$C/primes$B.c" "$C/steps_tunemults$B.c" "$C/fp_inv_$P.c" "$C/fp_sqrt_$P.c"
  "$WORK/host_actions$B" $N > "$OUT/ctidh-$B.log"
  echo "CTIDH-$B: $N actions -> $OUT/ctidh-$B.log"
done
