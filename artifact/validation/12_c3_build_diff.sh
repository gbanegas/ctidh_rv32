#!/usr/bin/env bash
# 12_c3_build_diff.sh [sizes...] — compare the two ESP32-C3 builds of CTIDH:
# the assembly back end (CTIDH_HWMUL=0) and the RSA-accelerator back end
# (CTIDH_HWMUL=1), same compiler and flags.  Reports
#   - every object whose instructions differ (objdump, comments stripped),
#   - the functions of the field assembly in each build, and whether the
#     shared ones differ in more than alignment padding,
#   - the conditional branches (with source line) that exist in only one
#     of the two builds of mont.c, and all branches of the accelerator
#     driver fp_esp32c3_rsa.c,
# Set C3_OBJECT_ASM and C3_OBJECT_HW to use existing build directories.
# C3_HW_SOURCE can identify the source tree for the accelerator objects.
# The report is used so the classification of the assembly build's branches
# (04_rv32_static.sh) carries over to the accelerator build except for
# the lines listed here.  Output: $WORK/c3_build_diff_<size>.txt
source "$(dirname "$0")/common.sh"
SIZES=${*:-511 1024 2048}
OD=${C3_PREFIX:-riscv32-esp-elf}-objdump
NM=${C3_PREFIX:-riscv32-esp-elf}-nm
BR='[[:space:]](beq|bne|blt|bge|bltu|bgeu|beqz|bnez|bltz|bgez|blez|bgtz|bgt|ble|bgtu|bleu)[[:space:]]'
cd "$REPO"
dis() { $OD -dr --no-show-raw-insn "$1" | tail -n +4 | sed 's/^ *[0-9a-f]*://; s/#.*//; s/[[:space:]]*$//'; }
# one function, up to and including its first ret (objdump may run on past it)
fn()  { $OD -d --no-show-raw-insn --disassemble="$2" "$1" | grep -P '^\s+[0-9a-f]+:' \
          | sed 's/^ *[0-9a-f]*://; s/#.*//; s/[[:space:]]*$//' | awk '{print} /^[[:space:]]*ret$/{exit}'; }
br()  { $OD -dl --no-show-raw-insn "$1" | BR="$BR" awk '/^\/.*:[0-9]+/{split($0,a,"/crypto_nike/ctidh/"); loc=a[2]} $0 ~ ENVIRON["BR"] {print loc}' \
          | sed 's/ (discriminator [0-9]*)//' | sort -u; }
src() { local tree=$1; while read -r loc; do printf '  %-26s %s\n' "$loc" "$(sed -n "${loc##*:}p" "$tree"/crypto_nike/ctidh/${loc%%:*} | sed 's/^ *//')"; done; }
set +o pipefail
for B in $SIZES; do
  P=$(prime_of $B); D=$WORK/c3diff; out=$WORK/c3_build_diff_$B.txt
  if [[ -z ${C3_OBJECT_ASM:-} && -z ${C3_OBJECT_HW:-} ]]; then
    for hw in 0 1; do
      make -s BUILD="$D/hw$hw" PLATFORM=esp32c3 PREFIX="${C3_PREFIX:-riscv32-esp-elf}" CTIDH_HWMUL=$hw \
           SCHEME=ctidh-$B "$D/hw$hw/ctidh-$B/test.elf" >/dev/null 2>&1 || { echo "build failed"; exit 1; }
    done
  fi
  O0=${C3_OBJECT_ASM:-$D/hw0}/ctidh-$B/obj
  O1=${C3_OBJECT_HW:-$D/hw1}/ctidh-$B/obj
  [[ -d $O0 && -d $O1 ]] || { echo "missing object directory for CTIDH-$B" >&2; exit 1; }
  hwsource=${C3_HW_SOURCE:-$REPO}
  {
    echo "CTIDH-$B: assembly build vs accelerator build (ESP32-C3, same compiler and flags)"
    echo "objects only in the accelerator build: $(comm -13 <(cd $O0 && ls *.o) <(cd $O1 && ls *.o) | tr '\n' ' ')"
    echo "objects whose instructions differ:"
    for f in $(cd $O0 && ls *.o); do
      [ -f $O1/$f ] && [ "$(dis $O0/$f | md5sum)" != "$(dis $O1/$f | md5sum)" ] && echo "  $f"
    done
    for hw in 0 1; do
      obj=$O0; [[ $hw == 0 ]] || obj=$O1
      echo "field assembly, build $hw: $($NM "$obj/fp_rv32_$P.S.o" | awk '$2=="T"{sub(/highctidh_[0-9]+_/,"",$3); print $3}' | sort | tr '\n' ' ')"
    done
    for f in fp_add3 fp_sub3 fp_cmov fp_cswap; do
      s=highctidh_${B}_$f
      d=$(diff <(fn $O0/fp_rv32_$P.S.o $s | grep -v -x -E '[[:space:]]+nop') \
               <(fn $O1/fp_rv32_$P.S.o $s | grep -v -x -E '[[:space:]]+nop') | grep -c '^[<>]' || true)
      echo "  $f: $([ "$d" = 0 ] && echo 'identical up to alignment nops' || echo "DIFFERS ($d lines)")"
    done
    calls() { dis "$1" | grep 'R_RISCV_CALL_PLT' | awk '{print $NF}' | sed 's/highctidh_[0-9]*_//' | sort | uniq -c; }
    echo "api.c calls only in the accelerator build: $(comm -13 <(calls $O0/api.c.o) <(calls $O1/api.c.o) | tr -s ' ' | tr '\n' ';')"
    if cmp -s "$REPO/crypto_nike/ctidh/mont.c" "$hwsource/crypto_nike/ctidh/mont.c"; then
      echo "mont.c: conditional-branch source lines only in the accelerator build:"
      comm -13 <(br "$O0/mont.c.o") <(br "$O1/mont.c.o") | src "$hwsource"
      echo "mont.c: conditional-branch source lines only in the assembly build:"
      comm -23 <(br "$O0/mont.c.o") <(br "$O1/mont.c.o") | src "$REPO"
    else
      echo "mont.c: accelerator branches (source snapshot differs):"
      br "$O1/mont.c.o" | src "$hwsource"
      echo "mont.c: assembly branches (source snapshot differs):"
      br "$O0/mont.c.o" | src "$REPO"
    fi
    echo "fp_esp32c3_rsa.c: all conditional-branch source lines:"
    br $O1/fp_esp32c3_rsa.c.o | src "$hwsource"
  } > "$out"
  cat "$out"
done
