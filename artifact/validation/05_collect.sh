#!/usr/bin/env bash
# 05_collect.sh — collect the paper's QEMU data set on the current tree and
# regenerate data/*.csv and the LaTeX tables.  ~15 min.
#   data/raw/raw_fp.txt           field ops + one action, C and asm back ends
#   data/raw/raw_nike.txt         test_nike (keygen / shared) under -icount
#   data/raw/raw_size.txt         code size (field asm, whole library)
#   data/raw/raw_stack_upstream.txt  same action with upstream mont.c/poly.c
#   data/raw/raw_fit.txt          free stack after the image, per board
source "$(dirname "$0")/common.sh"
need_reference
R=$PAPER/data/raw; mkdir -p "$R"
: > "$R/raw_fp.txt"; : > "$R/raw_nike.txt"; : > "$R/raw_size.txt"; : > "$R/raw_stack_upstream.txt"; : > "$R/raw_fit.txt"
for B in $SIZES_ALL; do
  P=$(prime_of $B)
  for ASM in 0 1; do
    tag=$([ $ASM = 1 ] && echo asm || echo c)
    bash "$HERE/measure_variant.sh" "$REPO/crypto_nike/ctidh" $B $ASM $tag >> "$R/raw_fp.txt"
  done
  bash "$HERE/measure_variant.sh" "$WORK/src-upstream-layout" $B 1 upstream | grep -E 'stack|mulsq|RESULT' >> "$R/raw_stack_upstream.txt"
  ( cd "$REPO"
    make -s BUILD=$QB SCHEME=ctidh-$B test >/dev/null 2>&1
    qemu_run $QB/ctidh-$B/test.elf -icount shift=0 | grep -E 'cycles|RESULT' | sed "s/^/nike $B: /" >> "$R/raw_nike.txt"
    riscv64-unknown-elf-size $QB/ctidh-$B/libscheme.a | awk -v b=$B 'NR>1{t+=$1;d+=$2;s+=$3} END{print "lib", b, t, d, s}' >> "$R/raw_size.txt"
    riscv64-unknown-elf-size $QB/ctidh-$B/obj/fp_rv32_$P.S.o | awk -v b=$B 'NR==2{print "asm", b, $1}' >> "$R/raw_size.txt" )
done
# free stack after the image, per board (link only; nothing is flashed)
# (the ESP32-C3 port needs newlib-nano: C3_PREFIX, default riscv32-esp-elf, GCC 15.2.0)
( cd "$REPO"
  for PL in esp32c3 dabao; do
    pre=(); [ $PL = esp32c3 ] && pre=(PREFIX=${C3_PREFIX:-riscv32-esp-elf})
    for B in $SIZES_ALL; do
      make -s BUILD=$WORK/xfit-$PL PLATFORM=$PL "${pre[@]}" SCHEME=ctidh-$B test >/dev/null 2>&1
      E=$WORK/xfit-$PL/ctidh-$B/test.elf
      end=$(riscv64-unknown-elf-nm $E | awk '$3=="end"{print $1}')
      top=$(riscv64-unknown-elf-nm $E | awk '$3=="__stack_top"{print $1}')
      echo "fit $PL $B $(( 0x$top - 0x$end ))" >> "$R/raw_fit.txt"
    done
    rm -rf "$WORK/xfit-$PL"
  done )
python3 "$PAPER/scripts/raw_to_csv.py" "$R" "$PAPER/data"
# tables and figures: into paper/ when this folder holds the paper, else here
DEST=$PAPER; [[ -d $PAPER/paper ]] && DEST=$PAPER/paper
python3 "$PAPER/scripts/mktables.py" "$PAPER/data" "${TABLES:-$DEST/tables}"
python3 "$PAPER/scripts/mkfigures.py" "$PAPER/data" "${FIGURES:-$DEST/figures}"
