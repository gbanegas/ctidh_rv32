#!/usr/bin/env bash
# 06_stack_profile.sh <size> [ctidh-src-dir] — call chain at the deepest
# stack point of one group action (QEMU).  The CTIDH sources are compiled
# with -finstrument-functions; stackprof.c keeps a shadow call stack and
# records it at the minimum stack pointer.  Each row: frame index, stack
# depth below main at that function's entry (after its prologue), the
# difference to the previous row (= that function's caller's VLAs + its
# own frame), and the function.
source "$(dirname "$0")/common.sh"
B=$1; SRC=${2:-$REPO/crypto_nike/ctidh}
P=$(prime_of $B)
cd "$REPO"
make -s BUILD=$QB SCHEME=ctidh-$B test >/dev/null 2>&1
Q=$QB/ctidh-$B
CF=(-Os -march=rv32imac_zicsr_zifencei -mabi=ilp32 --specs=picolibc.specs -Icommon -Icommon/riscv
    -DRISCV_VIRT -I"$SRC" -Icrypto_nike/ctidh-$B -DBITS=$B -fwrapv -DCTIDH_ASM_FP)
O=$WORK/prof-$B; rm -rf "$O"; mkdir -p "$O"
for f in uintbig fp fp_inv_$P fp_sqrt_$P primes$B steps steps_tunemults$B poly mont \
         elligator skgen validate csidh random int32_sort ctidh_ct ctidh_assert; do
  riscv64-unknown-elf-gcc "${CF[@]}" -finstrument-functions -c "$SRC/$f.c" -o "$O/$f.o"
done
riscv64-unknown-elf-gcc "${CF[@]}" -c "$SRC/fp_rv32_$P.S" -o "$O/fp_rv32.o"
riscv64-unknown-elf-gcc "${CF[@]}" -c "$HERE/stackprof.c" -o "$O/stackprof.o"
riscv64-unknown-elf-gcc "${CF[@]}" -fuse-ld=bfd -nostartfiles -Wl,--wrap=_sbrk -Wl,--no-warn-rwx-segments \
  -ffreestanding -Tcommon/riscv/virt.ld -o "$O/prof.elf" "$Q/obj/startup_riscv.S.o" "$O"/*.o \
  -Wl,--start-group "$Q/libcommon.a" -Wl,--end-group 2>/dev/null
qemu_run "$O/prof.elf" > "$O/prof.txt"
grep PEAK "$O/prof.txt"
prev=0
grep FRAME "$O/prof.txt" | while read -r _ i fnx spx; do
  fn=${fnx#fn=}; sp=${spx#*=}
  name=$(riscv64-unknown-elf-addr2line -f -e "$O/prof.elf" 0x$fn | head -1)
  printf '%3d %8d  +%-7d %s\n' "$i" "$sp" "$((sp - prev))" "$name"; prev=$sp
done
