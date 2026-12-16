#!/usr/bin/env bash
# 03_timecop.sh [sizes...] — source-level constant-time check: high-ctidh's
# checkct under valgrind (secret keys + all RNG output marked undefined),
# GCC and clang, -O2 and -Os.  Any report is a failure.
# 2048 takes several minutes per configuration.
source "$(dirname "$0")/common.sh"
SIZES=${*:-$SIZES_ALL}
H=$REPO/crypto_nike/ctidh/host
fail=0
for cc in gcc clang; do
  for opt in -O2 -Os; do
    out=$(make -s -C "$H" HOSTCC=$cc OPT=$opt clean timecop SIZES="$SIZES" 2>&1) || fail=1
    echo "$out" | grep -E 'TIMECOP' | sed "s/^/$cc $opt: /"
    if echo "$out" | grep -qE '==[0-9]+== (Conditional|Use of)'; then
      echo "$cc $opt: REPORTS:"; echo "$out" | grep -E '==[0-9]+== (Conditional|Use of)' | sort | uniq -c
      fail=1
    fi
  done
done
make -s -C "$H" clean
exit $fail
