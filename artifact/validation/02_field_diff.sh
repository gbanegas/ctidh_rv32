#!/usr/bin/env bash
# 02_field_diff.sh [sizes...] — host: the portable C port vs high-ctidh's
# x86-64 assembly, same xorshift RNG: 20000 rounds of mul/sq/add/sub/cswap
# (plus inv/sqrt samples), 3 key exchanges and an invalid-key rejection.
# Outputs must be byte-identical.
source "$(dirname "$0")/common.sh"
need_reference
SIZES=${*:-$SIZES_ALL}
C=$REPO/crypto_nike/ctidh
fail=0
for B in $SIZES; do
  P=$(prime_of $B)
  clang -O2 -fwrapv -DORIG -DBITS=$B "-DNAMESPACEBITS(x)=highctidh_${B}_##x" '-DNAMESPACEGENERIC(x)=highctidh_##x' \
        -I"$HB" -o "$WORK/diff-orig$B" "$HERE/host_diff.c" \
        "$HB/libhighctidh_$B.a" "$HB/libhighctidh_base.a" "$HB/steps_tunemults$B.c" \
        "$HB/int32_sort.o" "$HB/crypto_classify.o" "$HB/crypto_declassify.o" 2>/dev/null
  gcc -O2 -fwrapv -DBITS=$B -I"$C" -o "$WORK/diff-port$B" "$HERE/host_diff.c" \
      $(for f in uintbig fp fp_inv_$P fp_sqrt_$P primes$B steps steps_tunemults$B poly mont \
                 elligator skgen validate csidh random int32_sort ctidh_ct; do echo "$C/$f.c"; done)
  "$WORK/diff-orig$B" 3 > "$WORK/diff-orig$B.out"
  "$WORK/diff-port$B" 3 > "$WORK/diff-port$B.out"
  if cmp -s "$WORK/diff-orig$B.out" "$WORK/diff-port$B.out"; then
    echo "CTIDH-$B: C port == x86 original ($(wc -l < "$WORK/diff-port$B.out") lines)"
  else echo "CTIDH-$B: DIFFERENT"; fail=1; fi
done
exit $fail
