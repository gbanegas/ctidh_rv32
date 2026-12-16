#!/usr/bin/env bash
# measure_variant.sh <ctidh-src-dir> <size> <asm 0|1> <tag>
# Builds test/test_ctidh_fp.c against the given CTIDH source tree for QEMU and
# runs it under -icount shift=0 (1 timer tick = 100 instructions).  STEPS=<model>
# picks steps_<model><size>.c (default tunemults).  Output
# lines are prefixed "<tag> <size>: ".  Used for both the final tree and the
# upstream-layout tree, so the two are measured identically.
source "$(dirname "$0")/common.sh"
SRC=$1; B=$2; ASM=$3; TAG=$4
P=$(prime_of $B)
cd "$REPO"
make -s BUILD=$QB SCHEME=ctidh-$B test >/dev/null 2>&1      # libcommon.a + startup object
Q=$QB/ctidh-$B
CF=(-Os -Wall -ffunction-sections -fdata-sections -march=rv32imac_zicsr_zifencei -mabi=ilp32
    --specs=picolibc.specs -Icommon -Icommon/riscv -DRISCV_VIRT
    -I"$SRC" -Icrypto_nike/ctidh-$B -DBITS=$B -fwrapv)
[ "$ASM" = 1 ] && CF+=(-DCTIDH_ASM_FP)
O=$WORK/mv-$TAG-$B; rm -rf "$O"; mkdir -p "$O"
for f in uintbig fp fp_inv_$P fp_sqrt_$P primes$B steps steps_${STEPS:-tunemults}$B poly mont \
         elligator skgen validate csidh random int32_sort ctidh_ct ctidh_assert; do
  riscv64-unknown-elf-gcc "${CF[@]}" -c "$SRC/$f.c" -o "$O/$f.o"
done
[ "$ASM" = 1 ] && riscv64-unknown-elf-gcc "${CF[@]}" -c "$SRC/fp_rv32_$P.S" -o "$O/fp_rv32.o"
riscv64-unknown-elf-gcc "${CF[@]}" -c test/test_ctidh_fp.c -o "$O/test.o"
riscv64-unknown-elf-gcc "${CF[@]}" -Wl,--gc-sections -fuse-ld=bfd -nostartfiles -Wl,--wrap=_sbrk \
  -Wl,--no-warn-rwx-segments -ffreestanding -Tcommon/riscv/virt.ld -o "$O/t.elf" \
  "$Q/obj/startup_riscv.S.o" "$O"/*.o -Wl,--start-group "$Q/libcommon.a" -Wl,--end-group 2>/dev/null
qemu_run "$O/t.elf" -icount shift=0 | grep -vE '^\s*$|====' | sed "s/^/$TAG $B: /"
