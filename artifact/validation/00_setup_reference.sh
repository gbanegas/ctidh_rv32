#!/usr/bin/env bash
# 00_setup_reference.sh — download high-ctidh, build the x86-64 reference,
# generate the reference KATs, and prepare the "upstream layout" source tree.
#
# Needs: curl, clang, valgrind headers (high-ctidh's Makefile builds with
# -DTIMECOP), an x86-64 CPU with adx/bmi2.  Takes ~20 min (mostly the
# 2048-bit tuning run, which we only do to cross-check the shipped table).
source "$(dirname "$0")/common.sh"

cd "$WORK"
if [ ! -d "$HC" ]; then
  curl -sSfLO "$HC_URL"
  echo "sha256: $(sha256sum high-ctidh-$HC_VERSION.tar.gz)"
  tar xzf high-ctidh-$HC_VERSION.tar.gz
fi

# --- upstream x86-64 build (its own Makefile, unchanged) ---------------------
rm -rf "$HB"; cp -r "$HC" "$HB"
make -C "$HB" libhighctidh_511.a libhighctidh_512.a libhighctidh_1024.a libhighctidh_2048.a \
     libhighctidh_base.a libtest.a >/dev/null
# multiplication-tuned step tables (machine independent); compare with ours
make -C "$HB" steps_tunemults511.c steps_tunemults512.c steps_tunemults1024.c steps_tunemults2048.c >/dev/null
for B in $SIZES_ALL; do
  cmp -s "$HB/steps_tunemults$B.c" "$REPO/crypto_nike/ctidh/steps_tunemults$B.c" \
    && echo "steps_tunemults$B.c: identical to the shipped table" \
    || echo "steps_tunemults$B.c: DIFFERS from the shipped table"
done

# --- reference KATs: test_nike's call sequence through the x86 build ----------
for B in $SIZES_ALL; do
  clang -O2 -fwrapv -DBITS=$B "-DNAMESPACEBITS(x)=highctidh_${B}_##x" '-DNAMESPACEGENERIC(x)=highctidh_##x' \
        -I"$HB" -I"$REPO/common" -o "$WORK/kat$B" "$HERE/kat_orig.c" "$REPO/common/randombytes.c" \
        "$HB/libhighctidh_$B.a" "$HB/libhighctidh_base.a" "$HB/steps_tunemults$B.c" \
        "$HB/int32_sort.o" "$HB/crypto_classify.o" "$HB/crypto_declassify.o" 2>/dev/null
  "$WORK/kat$B" > "$WORK/kat$B.host"
  echo "reference KAT CTIDH-$B: $(head -c 40 "$WORK/kat$B.host" | tr -d '\n')..."
done

# --- "upstream layout" tree: our port with upstream's mont.c and poly.c ------
# (same arithmetic; used to measure the stack before the restructuring.
#  The daclen value barrier is added so TIMECOP-equivalent code is compared.)
U=$WORK/src-upstream-layout
rm -rf "$U"; cp -r "$REPO/crypto_nike/ctidh" "$U"
cp "$HC/mont.c" "$HC/poly.c" "$U/"
python3 -I - "$U/mont.c" <<'EOF'
import sys
f = sys.argv[1]; s = open(f).read()
old = "    maxdaclen -= 1;\n    daclen -= 1;\n    dac >>= 1;"
assert old in s
s = s.replace(old, '    maxdaclen -= 1;\n    daclen -= 1;\n    __asm__("" : "+r"(daclen));\n    dac >>= 1;')
open(f, 'w').write(s)
EOF
echo "upstream-layout tree: $U"
