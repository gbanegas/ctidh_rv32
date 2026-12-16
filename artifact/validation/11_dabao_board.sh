#!/usr/bin/env bash
# 11_dabao_board.sh [uart] — Baochip-1x Dabao measurements (VexRiscv, 350 MHz):
#   test_ctidh_fp (per-op cycles, timing classes, one action), the CTIDH test
#   (KAT) and the CTIDH benchmark, all with the RV32 assembly field arithmetic.
#
# Wiring: USB-UART adapter RX on PB14 (default /dev/ttyUSB0); the Dabao's own
# USB in boot1 mode (BAOCHIP drive + console on /dev/ttyACM0).
#
# Per job: build; wait for the BAOCHIP drive; start the UART capture
# (dabao_capture.py, live, timestamped); copy the .uf2; unmount the drive;
# send `boot` on boot1's console. The image resets into boot1 when it ends,
# so the drive comes back for the next job. If it does not, press RESET.
#
# Note: the Dabao stays listed on USB while our image runs, so lsusb is not a
# sign that boot1 is still there; the UART output is.
#
# Logs: data/raw/dabao/<job>.log (DABAO_OUT overrides).
# JOBS="fp-511 bench-2048 ..." selects jobs (default: all CTIDH jobs below;
# ML-KEM jobs kemtest-768 / kembench-768 run only when named).
# Rough times: fp 0.5-3 min, test 1.5-10 min, bench 2.5-10 min per size.
source "$(dirname "$0")/common.sh"
UART=${1:-/dev/ttyUSB0}
CONSOLE=${DABAO_CONSOLE:-/dev/ttyACM0}
OUT=${DABAO_OUT:-$PAPER/data/raw/dabao}; mkdir -p "$OUT"
ALL="fp-511 fp-1024 fp-2048 test-511 test-1024 test-2048 bench-511 bench-1024 bench-2048"
JOBS=${JOBS:-$ALL}
bd=$WORK/dabao
cd "$REPO"

mount_drive() {   # prints the mount point; waits up to 15 min for the drive
  local m t=0
  while :; do
    m=$(findmnt -rn -S LABEL=BAOCHIP -o TARGET 2>/dev/null | head -n1 | sed 's/\\x20/ /g')
    if [ -z "$m" ] && [ -e /dev/disk/by-label/BAOCHIP ]; then
      udisksctl mount -b /dev/disk/by-label/BAOCHIP >/dev/null 2>&1 || true
      m=$(findmnt -rn -S LABEL=BAOCHIP -o TARGET 2>/dev/null | head -n1 | sed 's/\\x20/ /g')
    fi
    [ -n "$m" ] && { echo "$m"; return 0; }
    [ $t -eq 10 ] && echo "  waiting for the BAOCHIP drive: press RESET on the Dabao" >&2
    [ $t -ge 900 ] && return 1
    sleep 2; t=$((t + 2))
  done
}

send_boot() {
  python3 - "$CONSOLE" <<'EOF'
import sys, time, serial
c = serial.Serial(sys.argv[1], 115200, timeout=0.3)
c.write(b"\r"); c.flush(); time.sleep(1.0); c.read(512)
c.write(b"boot\r"); c.flush(); time.sleep(0.5)
try:
    c.close()
except Exception:
    pass
EOF
}

for job in $JOBS; do
  IFS=- read -r kind B <<< "$job"
  case $kind in
    fp)    target=$bd/ctidh-$B/test_ctidh_fp.bin; extra=(CTIDH_FP_SCHEME=ctidh-$B); to=1800 ;;
    bench) target=$bd/ctidh-$B/bench.bin;         extra=(SCHEME=ctidh-$B);          to=3600 ;;
    test)  target=$bd/ctidh-$B/test.bin;          extra=(SCHEME=ctidh-$B);          to=2400 ;;
    # ML-KEM for comparison (not in ALL): kemtest-768, kembench-768, ...
    kemtest)  target=$bd/ml-kem-$B/test.bin;   extra=(SCHEME=ml-kem-$B); to=600 ;;
    kembench) target=$bd/ml-kem-$B/bench.bin;  extra=(SCHEME=ml-kem-$B); to=600 ;;
    *) echo "unknown job $job"; continue ;;
  esac
  echo "=== $(date +%H:%M:%S) $job: build"
  make -s BUILD=$bd PLATFORM=dabao "${extra[@]}" "$target" >/dev/null 2>&1 \
    || { echo "$job: BUILD FAILED"; continue; }
  mnt=$(mount_drive) || { echo "$job: no BAOCHIP drive"; continue; }
  python3 "$HERE/dabao_capture.py" "$UART" "$OUT/$job.log" $to &
  cap=$!
  sleep 1
  echo "=== $(date +%H:%M:%S) $job: copy to $mnt and boot"
  cp "${target%.bin}.uf2" "$mnt/" && sync
  sleep 2
  udisksctl unmount -b /dev/disk/by-label/BAOCHIP >/dev/null 2>&1 || true
  sleep 1
  send_boot || echo "  could not send boot on $CONSOLE: press PROG on the Dabao"
  t0=$(date +%s)
  if wait $cap; then st=PASS; else st="FAIL/TIMEOUT"; fi
  echo "=== $(date +%H:%M:%S) $job: $st in $(( $(date +%s) - t0 )) s -> $OUT/$job.log"
  sleep 5   # let the image reset into boot1
done
