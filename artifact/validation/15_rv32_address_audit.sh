#!/usr/bin/env bash
# 15_rv32_address_audit.sh [sizes...] -- address audit of the linked RV32
# images: the QEMU images (GCC 14.2.0) and the ESP32-C3 benchmark images with
# the assembly and the accelerator backend (C3_PREFIX, GCC 15.2.0).
# scripts/rv32_mem_audit.py flags every load and store in CTIDH code whose
# base register may hold a computed value (not a pointer argument, the stack
# pointer, a global or a loaded pointer, plus constant offsets).  Each flagged
# source line must appear in data/rv32_address_audit.tsv, where it is
# classified by hand; the script exits with status 1 on any other line.
source "$(dirname "$0")/common.sh"
SIZES=${*:-$SIZES_ALL}
C3P=${C3_PREFIX:-riscv32-esp-elf}
LIST=$PAPER/data/rv32_address_audit.tsv
cd "$REPO"
FAIL=0
# self-test: compile the known cases into a source tree of the same shape
T=$WORK/audit_selftest/crypto_nike/ctidh; mkdir -p "$T"; cp "$HERE/address_audit_selftest.c" "$T/t.c"
riscv64-unknown-elf-gcc -march=rv32imac -mabi=ilp32 -O2 -g -c "$T/t.c" -o "$T/t.o"
got=$(python3 "$PAPER/scripts/rv32_mem_audit.py" riscv64-unknown-elf-objdump "$T/t.o" "$WORK/audit_selftest" 2>/dev/null | cut -f3 | tr '\n' ' ')
[[ $got == "lookup pick " ]] && echo "self-test: flags lookup and pick only" || { echo "self-test FAILED: $got"; exit 1; }
check() {   # check <objdump> <elf> <label>
  local out=$WORK/address_audit_$3.tsv
  python3 "$PAPER/scripts/rv32_mem_audit.py" "$1" "$2" "$REPO" "$out" 2>&1 | sed "s/^#/  $3:/"
  local new; new=$(comm -23 <(cut -f1 "$out" | sort -u) <(grep -v '^#' "$LIST" | cut -f1 | sort -u))
  if [[ -n $new ]]; then echo "  $3: UNCLASSIFIED: $(echo $new)"; FAIL=1; fi
}
for B in $SIZES; do
  make -s BUILD="$QB" SCHEME=ctidh-$B test >/dev/null 2>&1 || { echo "QEMU build failed: $B"; exit 1; }
  check riscv64-unknown-elf-objdump "$QB/ctidh-$B/test.elf" qemu-$B
  [[ $B == 512 ]] && continue     # same prime and field code as 511 on the C3
  for hw in 0 1; do
    D=$WORK/c3audit/hw$hw
    make -s BUILD="$D" PLATFORM=esp32c3 PREFIX="$C3P" CTIDH_HWMUL=$hw SCHEME=ctidh-$B \
         "$D/ctidh-$B/bench.elf" >/dev/null 2>&1 || { echo "C3 build failed: hw$hw $B"; exit 1; }
    check "$C3P-objdump" "$D/ctidh-$B/bench.elf" c3-hw$hw-$B
  done
done
echo "address audit: $([ $FAIL = 0 ] && echo 'every flagged line is classified' || echo FAIL)"
exit $FAIL
