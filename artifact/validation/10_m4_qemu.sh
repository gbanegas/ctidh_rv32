#!/usr/bin/env bash
# 10_m4_qemu.sh [sizes...] — nRF52840 build (Cortex-M4, portable C back end)
# run on QEMU mps2-an386 (NRF_QEMU=1): KATs against x86-64 high-ctidh, and
# test_ctidh_fp (field correctness, action op counts, peak stack).
# No timing (QEMU); the hardware runs use the plain nrf52840 images.
source "$(dirname "$0")/common.sh"
need_reference
SIZES=${*:-$SIZES_ALL}
cd "$REPO"
B=$WORK/build-m4q; fail=0
# run <elf>: QEMU until the program prints RESULT: (it then idles forever)
run() {
  local log; log=$(mktemp)
  qemu-system-arm -M mps2-an386 -nographic -monitor none -serial stdio -kernel "$1" > "$log" 2>/dev/null &
  local pid=$! t=0
  while ! grep -q 'RESULT:' "$log" && kill -0 $pid 2>/dev/null && [ $t -lt 7200 ]; do sleep 2; t=$((t + 2)); done
  sleep 1; kill $pid 2>/dev/null; wait $pid 2>/dev/null
  cat "$log"; rm -f "$log"
}
for S in $SIZES; do
  make -s BUILD=$B PLATFORM=nrf52840 NRF_QEMU=1 SCHEME=ctidh-$S $B/ctidh-$S/test.elf >/dev/null 2>&1 || { echo "CTIDH-$S: BUILD FAILED"; fail=1; continue; }
  make -s BUILD=$B PLATFORM=nrf52840 NRF_QEMU=1 CTIDH_FP_SCHEME=ctidh-$S $B/ctidh-$S/test_ctidh_fp.elf >/dev/null 2>&1
  log=$WORK/m4q-nike-$S.log; run $B/ctidh-$S/test.elf > "$log"
  grep -E '^  (pk_a|ss:)|^        [0-9a-f]' "$log" | tr -d '\r' > "$log.kat"
  if diff -q "$log.kat" "$WORK/kat$S.host" >/dev/null; then kat="KAT MATCH"; else kat="KAT DIFF"; fail=1; fi
  echo "CTIDH-$S m4: $(grep -ao 'RESULT: [A-Z]*' "$log" || echo 'RESULT: NONE'), $kat"
  run $B/ctidh-$S/test_ctidh_fp.elf | tr -d '\r' | grep -E 'correct|action stack|mulsq|RESULT' | sed "s/^/  fp $S: /"
done
exit $fail
