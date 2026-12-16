#!/usr/bin/env bash
# 04_rv32_static.sh [sizes...] — binary-level checks on the RV32 objects:
#   - hardware div/rem instructions (must be 0),
#   - libgcc 64-bit division calls, with the source line (must be public),
#   - conditional branches and indirect jumps in the field assembly, per
#     function (must be the public loops only: fp_mul3 1; fp_sq2 1 for
#     N = 16, 3 plus one jr into the step sequence for N > 16),
#   - every conditional branch in the CTIDH C objects, listed with its
#     source line in $WORK/rv32_branches_<size>.txt for manual triage.
# RV32_OBJECT_BUILD can point to an existing build of the measured images.
# Exits with status 1 if a div/rem appears or the field assembly has any
# branch or indirect jump beyond the expected loop structure.
source "$(dirname "$0")/common.sh"
SIZES=${*:-$SIZES_ALL}
cd "$REPO"
OD=riscv64-unknown-elf-objdump
BR='[[:space:]](beq|bne|blt|bge|bltu|bgeu|beqz|bnez|bltz|bgez|blez|bgtz|bgt|ble|bgtu|bleu)[[:space:]]'
CFILES="uintbig fp poly mont elligator skgen validate csidh random int32_sort steps api"
FAIL=0
for B in $SIZES; do
  P=$(prime_of $B)
  if [[ -z ${RV32_OBJECT_BUILD:-} ]]; then
    make -s BUILD="$QB" SCHEME=ctidh-$B test >/dev/null 2>&1
  fi
  D=${RV32_OBJECT_BUILD:-$QB}/ctidh-$B/obj
  files="$CFILES fp_inv_$P fp_sqrt_$P"
  for obj in "$D"/ctidh_{assert,ct}.c.o "$D"/primes*.c.o "$D"/steps_*.c.o; do
    [[ -f $obj ]] || continue
    file=${obj##*/}
    files+=" ${file%.c.o}"
  done
  [[ ! -f $D/fp_esp32c3_rsa.c.o ]] || files+=" fp_esp32c3_rsa"
  n=0
  for f in $files; do n=$((n + $($OD -d $D/$f.c.o | grep -cE '\s(div|divu|rem|remu)\s' || true))); done
  n=$((n + $($OD -d $D/fp_rv32_$P.S.o | grep -cE '\s(div|divu|rem|remu)\s' || true)))
  echo "CTIDH-$B: hardware div/rem: $n"
  [ "$n" -eq 0 ] || { echo "  FAIL: hardware div/rem present"; FAIL=1; }
  for f in $files; do
    $OD -dlr --no-show-raw-insn $D/$f.c.o | sed 's|.*/crypto_nike/ctidh/||' \
      | awk '/^[a-z_0-9]+\.[ch]:[0-9]+/{loc=$1} /R_RISCV_CALL.*__(u?div|u?mod)di3/{print loc}' \
      | sort -u | while read -r loc; do
          file=${loc%%:*}; line=${loc##*:}
          printf '  libgcc division  %-14s %s\n' "$loc" "$(sed -n "${line}p" crypto_nike/ctidh/$file | sed 's/^ *//')"
        done
  done
  got=$($OD -d $D/fp_rv32_$P.S.o | BR="$BR" awk '
      /^[0-9a-f]+ <[^.][^>]*>:/{fn=$2; gsub(/[<>:]/,"",fn); sub(/^highctidh_[0-9]+_/,"",fn)}
      $0 ~ ENVIRON["BR"] {b[fn]++}
      /[[:space:]](jr|jalr)[[:space:]]/ && !/[[:space:]]ra$/ {j[fn]++}
      END{for (f in b) print f, b[f], j[f]+0; for (f in j) if (!(f in b)) print f, 0, j[f]}' | sort)
  if [[ -f $D/fp_esp32c3_rsa.c.o ]]; then
    want=""
  else
    if [ "$P" = p512 ]; then sqx="fp_sq2 1 0"; else sqx="fp_sq2 3 1"; fi
    want=$(printf '%s\n%s\n' "fp_mul3 1 0" "$sqx" | sort)
  fi
  echo "  branches/jumps in fp_rv32_$P.S: $(echo "$got" | tr '\n' ';')"
  [ "$got" = "$want" ] || { echo "  FAIL: expected $(echo "$want" | tr '\n' ';')"; FAIL=1; }
  rep=$WORK/rv32_branches_$B.txt; : > "$rep"
  for f in $files; do
    $OD -dl --no-show-raw-insn $D/$f.c.o | BR="$BR" awk '/^\/.*:[0-9]+/{split($0,a,"/crypto_nike/ctidh/"); loc=a[2]} $0 ~ ENVIRON["BR"] && loc != "" {print loc}' \
      | sed 's/ (discriminator [0-9]*)//' | sort -t: -k1,1 -k2,2n -u | while read -r loc; do
          file=${loc%%:*}; line=${loc##*:}
          printf '%-16s %s\n' "$loc" "$(sed -n "${line}p" crypto_nike/ctidh/$file 2>/dev/null | sed 's/^ *//')"
        done >> "$rep"
  done
  echo "  $(wc -l < "$rep") branch source lines for triage: $rep"
  # every listed line must be classified in data/rv32_branch_classification.tsv
  new=$(comm -23 <(awk '{print $1}' "$rep" | sort -u) <(grep -v '^#' "$PAPER/data/rv32_branch_classification.tsv" | cut -f1 | sort -u))
  if [[ -n $new ]]; then echo "  FAIL: unclassified branch lines: $(echo $new)"; FAIL=1; fi
done
exit $FAIL
