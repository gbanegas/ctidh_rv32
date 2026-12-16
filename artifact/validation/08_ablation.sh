#!/usr/bin/env bash
# 08_ablation.sh [sizes...] — one group action (QEMU, same key) per variant:
#   sq=shared    fp_sq2 = fp_mul3 (the code before dedicated squaring)
#   sq=dedicated the default
#   kern-fios    N > 16: one row of z per sweep in fp_mul3 and two reduction
#                rows per sweep in fp_sq2 (the kernels before operand caching)
#   steps=<model> the sqrt-Velu table: tunemults (default), costrv32,
#                costc3hw (tables from tune/tune.sh)
# Updates data/raw/raw_ablation.txt (lines "<variant> <size>: ...") for the
# given sizes, keeping the other sizes' lines.
# The steps tables must exist (crypto_nike/ctidh/steps_cost*<size>.c).
source "$(dirname "$0")/common.sh"
SIZES=${*:-$SIZES_ALL}
R=$PAPER/data/raw; mkdir -p "$R"; OUT=$R/raw_ablation.txt; touch "$OUT"
for B in $SIZES; do sed -i "/^[a-z0-9-]* $B: /d" "$OUT"; done   # re-measured sizes are replaced
C=$REPO/crypto_nike/ctidh
SH=$WORK/src-sqshared; rm -rf "$SH"; mkdir -p "$SH"
cp "$C"/*.c "$C"/*.h "$SH"/
for P in p512 p1024 p2048; do python3 -I "$C/gen_fp_rv32.py" $P asm --sq=shared > "$SH/fp_rv32_$P.S"; done
FI=$WORK/src-fios; rm -rf "$FI"; mkdir -p "$FI"
cp "$C"/*.c "$C"/*.h "$FI"/
for P in p512 p1024 p2048; do python3 -I "$C/gen_fp_rv32.py" $P asm --mul=fios --sqred=pairs > "$FI/fp_rv32_$P.S"; done
for B in $SIZES; do
  bash "$HERE/measure_variant.sh" "$SH" $B 1 sq-shared >> "$OUT"
  bash "$HERE/measure_variant.sh" "$FI" $B 1 kern-fios >> "$OUT"
  for S in tunemults costrv32 costc3hw; do
    [ -f "$C/steps_$S$B.c" ] || { echo "missing steps_$S$B.c" >&2; continue; }
    STEPS=$S bash "$HERE/measure_variant.sh" "$C" $B 1 steps-$S >> "$OUT"
  done
done
grep -E 'action  |RESULT' "$OUT"
