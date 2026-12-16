#!/usr/bin/env bash
# 01_kat.sh [sizes...] — RV32 (QEMU) known-answer tests against the x86-64
# high-ctidh reference: full-length pk_a and shared secret, both back ends.
source "$(dirname "$0")/common.sh"
need_reference
SIZES=${*:-$SIZES_ALL}
cd "$REPO"
fail=0
for B in $SIZES; do
  for backend in asm c; do
    if [ $backend = asm ]; then bd=$QB; flags=(); else bd=$QB-c; flags=(CTIDH_ASM=0); fi
    make -s BUILD=$bd "${flags[@]}" SCHEME=ctidh-$B test >/dev/null 2>&1
    log=$WORK/nike-$backend-$B.log
    qemu_run $bd/ctidh-$B/test.elf > "$log"
    grep -E '^  (pk_a|ss:)|^        [0-9a-f]' "$log" > "$log.kat"
    res=$(grep -o 'RESULT: [A-Z]*' "$log" || echo 'RESULT: NONE')
    if diff -q "$log.kat" "$WORK/kat$B.host" >/dev/null; then kat="KAT MATCH ($(wc -l < "$log.kat") lines)"
    else kat="KAT DIFF"; fail=1; fi
    [ "$res" = "RESULT: PASS" ] || fail=1
    echo "CTIDH-$B $backend: $res, $kat"
  done
done
exit $fail
